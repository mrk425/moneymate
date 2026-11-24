#include "moneymate/BalanceService.h"
#include "moneymate/BudgetRepository.h"
#include "moneymate/Database.h"
#include "moneymate/MonthEndReportService.h"
#include "moneymate/ReportService.h"

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

#include <unistd.h>

namespace
{
    void require(bool condition, const std::string &message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    void sql(const std::string &statement)
    {
        moneymate::Database::instance().client()->execSqlSync(statement);
    }

    void insertUser(std::int64_t id)
    {
        moneymate::Database::instance().client()->execSqlSync(
            "INSERT INTO users(id, name, email, username, password_hash, preferences, created_at) "
            "VALUES (?, ?, ?, ?, 'unused', '{}', strftime('%Y-%m-%dT%H:%M:%SZ', 'now'))",
            id, "Person " + std::to_string(id), "user" + std::to_string(id) + "@example.com",
            "person_" + std::to_string(id));
    }

    std::int64_t netFromBalancesRoute(std::int64_t user_id, std::int64_t group_id)
    {
        // Keep the response alive: looping over list(...)["items"] directly would read it after it is destroyed.
        const auto balances = moneymate::BalanceService().list(user_id, group_id);
        for (const auto &item : balances["items"])
        {
            if (item["user_id"].asInt64() == user_id)
                return item["net_cents"].asInt64();
        }
        throw std::runtime_error("user missing from group balances");
    }
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-month-end-report-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    try
    {
        require(moneymate::previousMonth("2026-11") == "2026-10", "previous month is wrong");
        require(moneymate::previousMonth("2026-01") == "2025-12", "previous month should cross the year");

        auto &database = moneymate::Database::instance();
        database.initialize(directory / "test.sqlite3", argv[1]);
        for (std::int64_t id = 1; id <= 3; ++id)
            insertUser(id);

        sql("INSERT INTO groups(id, name, created_by, created_at) VALUES "
            "(1, 'Apartment', 1, '2026-09-01T00:00:00Z'), (2, 'Trip', 1, '2026-10-01T00:00:00Z'), "
            "(3, 'Other', 3, '2026-10-01T00:00:00Z')");
        sql("INSERT INTO group_members(group_id, user_id) VALUES (1, 1), (1, 2), (2, 1), (3, 3)");
        sql("INSERT INTO expenses(id, group_id, paid_by, title, amount_cents, created_at) VALUES "
            "(1, 1, 2, 'Groceries', 6000, '2026-11-03T15:00:00Z'), "
            "(2, 1, 1, 'Internet', 4000, '2026-10-20T15:00:00Z'), "
            "(3, 3, 3, 'Not yours', 9999, '2026-11-03T15:00:00Z')");
        sql("INSERT INTO expense_splits(expense_id, user_id, share_amount_cents) VALUES "
            "(1, 1, 3000), (1, 2, 3000), (2, 1, 2000), (2, 2, 2000), (3, 3, 9999)");
        sql("INSERT INTO settlements(id, group_id, from_user, to_user, amount_cents, created_at) VALUES "
            "(1, 1, 1, 2, 1500, '2026-11-12T18:00:00Z')");

        sql("INSERT INTO budgets(id, user_id, name) VALUES (1, 1, 'Monthly plan')");
        sql("INSERT INTO budget_categories(budget_id, category, planned_amount_cents) VALUES "
            "(1, 'groceries', 25000), (1, 'other', 5000)");

        sql("INSERT INTO user_expenses(user_id, title, category, amount_cents, date, type, budget_id, created_at, "
            "source_settlement_id) VALUES "
            "(1, 'Lunch', 'dining', 1200, '2026-11-05', 'expense', NULL, 't', NULL), "
            "(1, 'Costco', 'groceries', 3000, '2026-11-10', 'expense', 1, 't', NULL), "
            "(1, 'Settlement: Apartment', 'dining', 1500, '2026-11-12', 'expense', NULL, 't', 1), "
            "(1, 'Part-time job', 'income', 50000, '2026-11-01', 'income', NULL, 't', NULL), "
            "(1, 'Rent', 'housing', 90000, '2026-10-01', 'expense', NULL, 't', NULL), "
            "(2, 'Not yours', 'dining', 999, '2026-11-05', 'expense', NULL, 't', NULL)");

        const auto report = moneymate::MonthEndReportService().build(1, "2026-11");
        require(report["month"].asString() == "2026-11", "month not echoed");
        require(report["income_cents"].asInt64() == 50000, "income is wrong");
        require(report["spent_cents"].asInt64() == 5700, "spending should include settlements and nothing else");
        require(report["net_cents"].asInt64() == 44300, "net is wrong");
        require(report["previous_month_spent_cents"].asInt64() == 90000, "previous month spending is wrong");

        const auto &categories = report["spending_by_category"];
        require(categories.size() == 2 && categories[0]["category"].asString() == "groceries" &&
                    categories[0]["amount_cents"].asInt64() == 3000 &&
                    categories[1]["category"].asString() == "dining" &&
                    categories[1]["amount_cents"].asInt64() == 2700,
                "spending by category is wrong or not largest first");

        require(report["budgets"].size() == 1, "expected one budget");
        require(report["budgets"][0] == moneymate::ReportService().monthly(1, 1, 2026, 11),
                "budget section differs from the budget report");
        require(report["budgets"][0]["totals"]["actual_amount_cents"].asInt64() == 3000,
                "only linked expenses count toward a budget");

        const auto &groups = report["groups"];
        require(groups.size() == 2, "expected only the user's two groups");
        require(groups[0]["name"].asString() == "Trip" && groups[0]["expense_count"].asInt64() == 0 &&
                    groups[0]["group_spent_cents"].asInt64() == 0 && groups[0]["net_cents"].asInt64() == 0,
                "quiet group should show no activity");
        const auto &apartment = groups[1];
        require(apartment["group_id"].asInt64() == 1 && apartment["expense_count"].asInt64() == 1 &&
                    apartment["group_spent_cents"].asInt64() == 6000 &&
                    apartment["your_share_cents"].asInt64() == 3000 &&
                    apartment["settlements_paid_cents"].asInt64() == 1500 &&
                    apartment["settlements_received_cents"].asInt64() == 0,
                "group activity is wrong");
        require(apartment["net_cents"].asInt64() == 500 && apartment["net_cents"].asInt64() == netFromBalancesRoute(1, 1),
                "group balance disagrees with the balances route");

        const auto other_side = moneymate::MonthEndReportService().build(2, "2026-11");
        require(other_side["spent_cents"].asInt64() == 999, "user 2 spending is wrong");
        require(other_side["groups"][0]["settlements_received_cents"].asInt64() == 1500 &&
                    other_side["groups"][0]["net_cents"].asInt64() == -500,
                "user 2 should have received the settlement");

        const auto quiet = moneymate::MonthEndReportService().build(1, "2026-12");
        require(quiet["spent_cents"].asInt64() == 0 && quiet["income_cents"].asInt64() == 0 &&
                    quiet["previous_month_spent_cents"].asInt64() == 5700 &&
                    quiet["spending_by_category"].empty() && quiet["groups"][1]["expense_count"].asInt64() == 0 &&
                    quiet["groups"][1]["net_cents"].asInt64() == 500,
                "a month with no activity is wrong");

        moneymate::BudgetRepository().create(1, {"Weekly", {{"other", 1000}}, "weekly"});
        const auto after_weekly = moneymate::MonthEndReportService().build(1, "2026-11");
        require(after_weekly["budgets"].size() == 1 &&
                    after_weekly["budgets"][0]["budget_id"].asInt64() == 1,
                "weekly budgets should be excluded from month-end comparisons");

        const auto stranger = moneymate::MonthEndReportService().build(3, "2026-11");
        require(stranger["budgets"].empty() && stranger["groups"].size() == 1, "user 3 should only see their own");
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        std::filesystem::remove_all(directory);
        return 1;
    }
    std::filesystem::remove_all(directory);
    return 0;
}
