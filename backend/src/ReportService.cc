#include "moneymate/ReportService.h"

#include "moneymate/Database.h"
#include "moneymate/BudgetPeriod.h"
#include "moneymate/Errors.h"
#include "moneymate/UserPreferences.h"

#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace moneymate {
namespace {

std::int64_t checkedAdd(std::int64_t left, std::int64_t right) {
    std::int64_t result = 0;
    if (__builtin_add_overflow(left, right, &result)) {
        throw std::overflow_error("report total exceeds the supported range");
    }
    return result;
}

std::int64_t checkedDifference(std::int64_t planned, std::int64_t actual) {
    std::int64_t result = 0;
    if (__builtin_sub_overflow(planned, actual, &result)) {
        throw std::overflow_error("report difference exceeds the supported range");
    }
    return result;
}

Json::Value build(std::int64_t user_id, std::int64_t budget_id,
                  const std::string& frequency, const std::string& period) {
    const auto client = Database::instance().client();
    const auto budget = client->execSqlSync(
        "SELECT id, name, frequency FROM budgets WHERE id = ? AND user_id = ?", budget_id, user_id);
    if (budget.empty()) {
        throw DomainError(drogon::k404NotFound, "budget_not_found", "Budget not found");
    }
    if (budget[0]["frequency"].as<std::string>() != frequency) {
        throw DomainError(drogon::k400BadRequest, "budget_period_mismatch",
                          "The selected budget has a different frequency");
    }
    const auto sql = std::string(
        "SELECT c.category, c.planned_amount_cents, "
        "COALESCE(SUM(e.amount_cents), 0) AS actual_amount_cents "
        "FROM budget_categories c "
        "LEFT JOIN user_expenses e ON (e.budget_id = c.budget_id OR "
        "e.source_group_expense_id IS NOT NULL OR "
        "e.source_recurring_expense_id IS NOT NULL) AND e.category = c.category "
        "AND e.user_id = ? AND e.type = 'expense' ") +
        "AND substr(e.date, 1, 10) >= ? AND substr(e.date, 1, 10) < ? "
        "WHERE c.budget_id = ? GROUP BY c.category, c.planned_amount_cents ORDER BY c.category";
    // A monthly period is the budget month named `period`, which starts on the user's
    // "Budget month starts on" day (the 1st unless they changed it).
    const auto range = frequency == "weekly"
        ? weekForDate(period)
        : budgetMonth(std::stoi(period.substr(0, 4)), std::stoi(period.substr(5, 2)),
                      monthStartDay(client, user_id));
    const auto rows = client->execSqlSync(sql, user_id, range.start, range.next_start, budget_id);

    Json::Value report(Json::objectValue);
    report["period"] = period;
    if (frequency == "weekly") {
        report["week_start"] = period;
        report["week_end"] = range.end;
    } else {
        report["period_start"] = range.start;
        report["period_end"] = range.end;
    }
    report["budget_id"] = Json::Int64(budget_id);
    report["budget_name"] = budget[0]["name"].as<std::string>();
    report["categories"] = Json::Value(Json::arrayValue);
    std::int64_t planned_total = 0;
    std::int64_t actual_total = 0;
    for (const auto& row : rows) {
        const auto planned = row["planned_amount_cents"].as<std::int64_t>();
        const auto actual = row["actual_amount_cents"].as<std::int64_t>();
        Json::Value category(Json::objectValue);
        category["category"] = row["category"].as<std::string>();
        category["planned_amount_cents"] = Json::Int64(planned);
        category["actual_amount_cents"] = Json::Int64(actual);
        category["difference_cents"] = Json::Int64(checkedDifference(planned, actual));
        report["categories"].append(category);
        planned_total = checkedAdd(planned_total, planned);
        actual_total = checkedAdd(actual_total, actual);
    }
    Json::Value totals(Json::objectValue);
    totals["planned_amount_cents"] = Json::Int64(planned_total);
    totals["actual_amount_cents"] = Json::Int64(actual_total);
    totals["difference_cents"] = Json::Int64(checkedDifference(planned_total, actual_total));
    report["totals"] = totals;
    return report;
}

std::string csvEscape(const std::string& value) {
    if (value.find_first_of(",\"\r\n") == std::string::npos) return value;
    std::string escaped = "\"";
    for (const char character : value) {
        if (character == '"') escaped += '"';
        escaped += character;
    }
    return escaped + "\"";
}

}  // namespace

std::string reportPeriod(int year, int month) {
    if (year < 1900 || year > 9999 || month < 1 || month > 12) {
        throw DomainError(drogon::k400BadRequest, "invalid_report_period",
                          "year and month must identify a valid reporting month");
    }
    std::ostringstream value;
    value << std::setw(4) << std::setfill('0') << year << '-' << std::setw(2) << month;
    return value.str();
}

std::string validateWeekStart(const std::string& week_start) {
    try {
        if (weekForDate(week_start).start == week_start) return week_start;
    } catch (const DomainError&) {
    }
    throw DomainError(drogon::k400BadRequest, "invalid_week_start",
                      "week_start must be a real Monday date in YYYY-MM-DD format");
}

Json::Value ReportService::monthly(std::int64_t user_id,
                                   std::int64_t budget_id,
                                   int year,
                                   int month) const {
    return build(user_id, budget_id, "monthly", reportPeriod(year, month));
}

Json::Value ReportService::weekly(std::int64_t user_id, std::int64_t budget_id,
                                  const std::string& week_start) const {
    return build(user_id, budget_id, "weekly", validateWeekStart(week_start));
}

namespace {
std::string csvForReport(const Json::Value& report) {
    std::ostringstream csv;
    csv << "category,planned_amount_cents,actual_amount_cents,difference_cents\r\n";
    for (const auto& category : report["categories"]) {
        csv << csvEscape(category["category"].asString()) << ','
            << category["planned_amount_cents"].asInt64() << ','
            << category["actual_amount_cents"].asInt64() << ','
            << category["difference_cents"].asInt64() << "\r\n";
    }
    const auto& totals = report["totals"];
    csv << "total," << totals["planned_amount_cents"].asInt64() << ','
        << totals["actual_amount_cents"].asInt64() << ','
        << totals["difference_cents"].asInt64() << "\r\n";
    return csv.str();
}
}  // namespace

std::string ReportService::monthlyCsv(std::int64_t user_id,
                                      std::int64_t budget_id,
                                      int year,
                                      int month) const {
    return csvForReport(monthly(user_id, budget_id, year, month));
}

std::string ReportService::weeklyCsv(std::int64_t user_id,
                                     std::int64_t budget_id,
                                     const std::string& week_start) const {
    return csvForReport(weekly(user_id, budget_id, week_start));
}

}  // namespace moneymate
