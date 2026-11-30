// "Budget month starts on" (month_start_day) and the preference helpers behind it.

#include "moneymate/BudgetPeriod.h"
#include "moneymate/BudgetRepository.h"
#include "moneymate/DashboardService.h"
#include "moneymate/Database.h"
#include "moneymate/NotificationService.h"
#include "moneymate/PersonalExpenseService.h"
#include "moneymate/ReportService.h"
#include "moneymate/UserPreferences.h"

#include <filesystem>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>

#include <unistd.h>

namespace {
void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void insertUser(std::int64_t id, const std::string& preferences) {
    moneymate::Database::instance().client()->execSqlSync(
        "INSERT INTO users(id,name,email,username,password_hash,preferences,created_at) "
        "VALUES(?,'User',?,?, 'unused',?,strftime('%Y-%m-%dT%H:%M:%SZ','now'))",
        id, "month" + std::to_string(id) + "@example.com", "month_" + std::to_string(id), preferences);
}

void entry(std::int64_t user_id, std::int64_t budget_id, std::int64_t cents, const std::string& date) {
    moneymate::Database::instance().client()->execSqlSync(
        "INSERT INTO user_expenses(user_id,title,category,amount_cents,date,type,budget_id,created_at) "
        "VALUES(?,'Entry','dining',?,?,'expense',?,strftime('%Y-%m-%dT%H:%M:%SZ','now'))",
        user_id, cents, date, budget_id);
}

Json::Value parse(const std::string& text) {
    Json::Value value;
    Json::CharReaderBuilder builder;
    std::string errors;
    std::istringstream stream(text);
    Json::parseFromStream(builder, stream, &value, &errors);
    return value;
}

void checkPeriod(const moneymate::BudgetPeriod& period, const std::string& start, const std::string& end,
                 const std::string& next) {
    require(period.start == start && period.end == end && period.next_start == next,
            "period " + period.start + ".." + period.end + " (" + period.next_start + ") should be " +
                start + ".." + end);
}

int alerts(std::int64_t user_id, const std::string& type) {
    int count = 0;
    const auto list = moneymate::NotificationService().list(user_id, 1, 50);
    for (const auto& item : list["items"])
        if (item["type"].asString() == type && item["message"].asString().find("dining") != std::string::npos)
            ++count;
    return count;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-budget-month-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    try {
        using namespace moneymate;

        // Budget month boundaries.
        checkPeriod(budgetMonth(2026, 11, 1), "2026-11-01", "2026-11-30", "2026-12-01");
        checkPeriod(budgetMonth(2026, 12, 15), "2026-12-15", "2027-01-14", "2027-01-15");
        checkPeriod(budgetMonth(2027, 2, 28), "2027-02-28", "2027-03-27", "2027-03-28");
        checkPeriod(budgetMonth(2028, 1, 31), "2028-01-01", "2028-01-31", "2028-02-01");  // out of range -> 1
        checkPeriod(budgetMonthForDate("2026-11-10", 15), "2026-10-15", "2026-11-14", "2026-11-15");
        checkPeriod(budgetMonthForDate("2026-11-15", 15), "2026-11-15", "2026-12-14", "2026-12-15");
        checkPeriod(budgetMonthForDate("2026-01-03", 5), "2025-12-05", "2026-01-04", "2026-01-05");
        require(budgetMonthLabel("2026-11-30", 1) == "2026-11", "calendar label");
        require(budgetMonthLabel("2026-01-03", 5) == "2025-12", "label crosses the year");
        require(addDays("2026-12-31", 1) == "2027-01-01" && addDays("2026-03-01", -1) == "2026-02-28",
                "addDays");

        // Preferences read the way the app writes them, with safe fallbacks.
        require(monthStartDay(parse(R"({"month_start_day":15})")) == 15, "start day");
        require(monthStartDay(parse(R"({"month_start_day":0})")) == 1 &&
                    monthStartDay(parse(R"({"month_start_day":29})")) == 1 &&
                    monthStartDay(parse(R"({"month_start_day":"5"})")) == 1 && monthStartDay(parse("{}")) == 1,
                "bad start days fall back to 1");
        require(currencyCode(parse(R"({"currency":"cad"})")) == "CAD" &&
                    currencyCode(parse(R"({"currency":12})")) == "USD" &&
                    currencyCode(parse(R"({"currency":"EURO"})")) == "USD" && currencyCode(parse("{}")) == "USD",
                "currency code");
        require(preferenceFlag(parse(R"({"weekly_summary":true})"), "weekly_summary", false) &&
                    !preferenceFlag(parse(R"({"weekly_summary":"yes"})"), "weekly_summary", false) &&
                    preferenceFlag(parse("{}"), "bill_reminders", true),
                "preference flags");
        require(formatMoney(123456, "USD") == "$1,234.56", "USD format");
        require(formatMoney(5, "CAD") == "CA$0.05", "CAD format");
        require(formatMoney(-400, "EUR") == "-€4.00", "negative EUR format");
        require(formatMoney(100000000, "GBP") == "£1,000,000.00", "GBP format");
        require(formatMoney(99900, "INR") == "₹999.00", "INR format");
        require(formatMoney(1234, "CHF") == "CHF 12.34", "unknown currency format");
        require(formatMoney(std::numeric_limits<std::int64_t>::min(), "USD") == "-$92,233,720,368,547,758.08",
                "smallest value");

        Database::instance().initialize(directory / "test.sqlite3", argv[1]);

        // Monthly reports follow the user's start day.
        insertUser(1, R"({"month_start_day":15})");
        insertUser(2, "{}");
        BudgetRepository budgets;
        const auto shifted = budgets.create(1, {"Monthly", {{"dining", 10000}, {"other", 1000}}});
        const auto calendar = budgets.create(2, {"Monthly", {{"dining", 10000}, {"other", 1000}}});
        for (const auto& [user, budget] : {std::pair{1, shifted.id}, std::pair{2, calendar.id}}) {
            entry(user, budget, 100, "2026-11-14");
            entry(user, budget, 200, "2026-11-15");
            entry(user, budget, 400, "2026-11-30");
            entry(user, budget, 800, "2026-12-14");
            entry(user, budget, 1600, "2026-12-15");
        }
        auto report = ReportService().monthly(1, shifted.id, 2026, 11);
        require(report["totals"]["actual_amount_cents"].asInt64() == 1400, "shifted month total");
        require(report["period"].asString() == "2026-11" && report["period_start"].asString() == "2026-11-15" &&
                    report["period_end"].asString() == "2026-12-14",
                "shifted report period");
        report = ReportService().monthly(2, calendar.id, 2026, 11);
        require(report["totals"]["actual_amount_cents"].asInt64() == 700, "calendar month total");
        require(report["period_start"].asString() == "2026-11-01" && report["period_end"].asString() == "2026-11-30",
                "calendar report period");

        // The dashboard measures the monthly budget over the current budget month.
        const auto today = currentBudgetUtcDate();
        const auto start_day = std::min(28, std::max(2, std::stoi(today.substr(8, 2))));
        insertUser(3, R"({"month_start_day":)" + std::to_string(start_day) + "}");
        const auto dashboard_budget = budgets.create(3, {"Monthly", {{"dining", 10000}, {"other", 1000}}});
        const auto period = budgetMonthForDate(today, start_day);
        entry(3, dashboard_budget.id, 300, period.start);
        entry(3, dashboard_budget.id, 5000, addDays(period.start, -1));
        const auto summary = DashboardService().summary(3, today.substr(0, 7));
        require(summary["budget_period_start"].asString() == period.start &&
                    summary["budget_period_end"].asString() == period.end,
                "dashboard budget period");
        require(summary["budget_spent_cents"].asInt64() == 300 &&
                    summary["remaining_budget_cents"].asInt64() == 11000 - 300,
                "dashboard remaining budget should only count the budget month");
        const auto plain = DashboardService().summary(2, "2026-11");
        require(plain["budget_period_start"].asString() == "2026-11-01" &&
                    plain["budget_spent_cents"].asInt64() == plain["total_spent_cents"].asInt64() &&
                    plain["remaining_budget_cents"].asInt64() == 11000 - 700,
                "calendar dashboard unchanged");

        // Budget alerts count the current budget month: spending at its first day counts...
        insertUser(4, R"({"month_start_day":28})");
        const auto counted = budgets.create(4, {"Monthly", {{"dining", 10000}, {"other", 1000}}});
        entry(4, counted.id, 9000, budgetMonthForDate(today, 28).start);
        PersonalExpenseService().create(4, {"Dinner", "dining", 1000, today, "expense", counted.id});
        require(alerts(4, "budget_100_percent") == 1, "budget month spending should trigger the alert");
        // ...and spending on the day before it doesn't.
        insertUser(5, R"({"month_start_day":28})");
        const auto excluded = budgets.create(5, {"Monthly", {{"dining", 10000}, {"other", 1000}}});
        entry(5, excluded.id, 9000, addDays(budgetMonthForDate(today, 28).start, -1));
        PersonalExpenseService().create(5, {"Dinner", "dining", 1000, today, "expense", excluded.id});
        require(alerts(5, "budget_100_percent") == 0 && alerts(5, "budget_80_percent") == 0,
                "last budget month's spending should not count");

        std::cout << "budget month tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        std::filesystem::remove_all(directory);
        return 1;
    }
    std::filesystem::remove_all(directory);
    return 0;
}
