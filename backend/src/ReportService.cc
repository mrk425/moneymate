#include "moneymate/ReportService.h"

#include "moneymate/Database.h"
#include "moneymate/Errors.h"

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

Json::Value build(std::int64_t user_id, std::int64_t budget_id, const std::string& period) {
    const auto client = Database::instance().client();
    const auto budget = client->execSqlSync(
        "SELECT id, name FROM budgets WHERE id = ? AND user_id = ?", budget_id, user_id);
    if (budget.empty()) {
        throw DomainError(drogon::k404NotFound, "budget_not_found", "Budget not found");
    }
    const auto rows = client->execSqlSync(
        "SELECT c.category, c.planned_amount_cents, "
        "COALESCE(SUM(e.amount_cents), 0) AS actual_amount_cents "
        "FROM budget_categories c "
        "LEFT JOIN user_expenses e ON e.budget_id = c.budget_id AND e.category = c.category "
        "AND e.user_id = ? AND e.type = 'expense' AND substr(e.date, 1, 7) = ? "
        "WHERE c.budget_id = ? GROUP BY c.category, c.planned_amount_cents ORDER BY c.category",
        user_id, period, budget_id);

    Json::Value report(Json::objectValue);
    report["period"] = period;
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

Json::Value ReportService::monthly(std::int64_t user_id,
                                   std::int64_t budget_id,
                                   int year,
                                   int month) const {
    return build(user_id, budget_id, reportPeriod(year, month));
}

std::string ReportService::monthlyCsv(std::int64_t user_id,
                                      std::int64_t budget_id,
                                      int year,
                                      int month) const {
    const auto report = monthly(user_id, budget_id, year, month);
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

}  // namespace moneymate
