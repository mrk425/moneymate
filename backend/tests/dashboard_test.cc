#include "moneymate/BalanceService.h"
#include "moneymate/BudgetPeriod.h"
#include "moneymate/DashboardService.h"
#include "moneymate/Database.h"
#include "moneymate/Errors.h"
#include "moneymate/ExpenseService.h"
#include "moneymate/GroupRepository.h"
#include "moneymate/SettlementService.h"
#include "moneymate/Validation.h"

#include <filesystem>
#include <functional>
#include <iostream>
#include <limits>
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

    void insertUser(std::int64_t id, const std::string &name)
    {
        moneymate::Database::instance().client()->execSqlSync(
            "INSERT INTO users(id, name, email, username, password_hash, preferences, created_at) "
            "VALUES (?, ?, ?, ?, 'unused', '{}', strftime('%Y-%m-%dT%H:%M:%SZ', 'now'))",
            id, name, "user" + std::to_string(id) + "@example.com", "person_" + std::to_string(id));
    }

    std::int64_t insertBudget(std::int64_t user_id, const std::string &name,
                              const std::string &frequency = "monthly")
    {
        const auto rows = moneymate::Database::instance().client()->execSqlSync(
            "INSERT INTO budgets(user_id, name, frequency) VALUES (?, ?, ?) RETURNING id",
            user_id, name, frequency);
        return rows[0]["id"].as<std::int64_t>();
    }

    void insertCategory(std::int64_t budget_id, const std::string &category, std::int64_t cents)
    {
        moneymate::Database::instance().client()->execSqlSync(
            "INSERT INTO budget_categories(budget_id, category, planned_amount_cents) VALUES (?, ?, ?)",
            budget_id, category, cents);
    }

    void insertPersonalExpense(std::int64_t user_id, std::int64_t budget_id, const std::string &category,
                               std::int64_t cents, const std::string &date)
    {
        moneymate::Database::instance().client()->execSqlSync(
            "INSERT INTO user_expenses(user_id, title, category, amount_cents, date, budget_id, created_at) "
            "VALUES (?, ?, ?, ?, ?, ?, strftime('%Y-%m-%dT%H:%M:%SZ', 'now'))",
            user_id, category, category, cents, date, budget_id);
    }

    void insertIncome(std::int64_t user_id, std::int64_t cents, const std::string &date)
    {
        moneymate::Database::instance().client()->execSqlSync(
            "INSERT INTO user_expenses(user_id, title, category, amount_cents, date, type, created_at) "
            "VALUES (?, 'Pay', 'income', ?, ?, 'income', strftime('%Y-%m-%dT%H:%M:%SZ', 'now'))",
            user_id, cents, date);
    }

    void expectInvalidMonth(const std::string &month)
    {
        try
        {
            moneymate::validateMonth(month);
        }
        catch (const moneymate::DomainError &error)
        {
            require(error.status() == drogon::k400BadRequest && error.code() == "invalid_month",
                    "wrong error for month: " + month);
            return;
        }
        throw std::runtime_error("month was accepted: " + month);
    }

    std::int64_t balanceFromGroupRoute(std::int64_t user_id, std::int64_t group_id)
    {
        // Keep the response alive: in C++20 a range-for over a member of a temporary dangles.
        const auto balances = moneymate::BalanceService().list(user_id, group_id);
        for (const auto &item : balances["items"])
        {
            if (item["user_id"].asInt64() == user_id)
                return item["net_cents"].asInt64();
        }
        throw std::runtime_error("user missing from group balances");
    }

    void requireGroupsMatchBalances(std::int64_t user_id, const Json::Value &summary)
    {
        for (const auto &group : summary["groups"])
        {
            require(group["net_cents"].asInt64() ==
                        balanceFromGroupRoute(user_id, group["group_id"].asInt64()),
                    "dashboard group balance disagrees with the balances route");
        }
    }
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-dashboard-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    try
    {
        require(moneymate::validateMonth("2026-01") == "2026-01", "valid month rejected");
        require(moneymate::validateMonth("2026-12") == "2026-12", "valid month rejected");
        for (const auto *month : {"", "2026", "2026-1", "2026-13", "2026-00", "26-11-01",
                                  "2026/11", "2026-1a", "abcd-11", "2026-11-05", " 2026-11"})
            expectInvalidMonth(month);
        const auto current = moneymate::currentUtcMonth();
        require(moneymate::validateMonth(current) == current, "current month is not valid");

        require(!moneymate::remainingBudgetCents(std::nullopt, 500), "no budget should stay unset");
        require(moneymate::remainingBudgetCents(1000, 400) == 600, "remaining budget is wrong");
        require(moneymate::remainingBudgetCents(1000, 1250) == -250, "over budget should be negative");
        bool overflowed = false;
        try
        {
            moneymate::remainingBudgetCents(std::numeric_limits<std::int64_t>::min(), 1);
        }
        catch (const std::overflow_error &)
        {
            overflowed = true;
        }
        require(overflowed, "remaining budget overflow was not detected");

        auto &database = moneymate::Database::instance();
        database.initialize(directory / "test.sqlite3", argv[1]);
        for (std::int64_t id = 1; id <= 4; ++id)
            insertUser(id, "Person " + std::to_string(id));

        auto summary = moneymate::DashboardService().summary(1, current);
        require(summary["month"].asString() == current, "month not echoed");
        require(summary["total_spent_cents"].asInt64() == 0 && summary["personal_spent_cents"].asInt64() == 0 &&
                    summary["group_share_cents"].asInt64() == 0 && summary["total_income_cents"].asInt64() == 0,
                "new user totals are not zero");
        require(summary["budget_cents"].isNull() && summary["remaining_budget_cents"].isNull(),
                "new user should have no budget");
        require(summary["groups"].isArray() && summary["groups"].empty(), "new user should have no groups");

        const auto monthly = insertBudget(1, "Monthly");
        insertCategory(monthly, "groceries", 40000);
        insertCategory(monthly, "dining", 20000);
        const auto school = insertBudget(1, "School");
        insertCategory(school, "textbooks", 15000);
        const auto other_budget = insertBudget(4, "Other");
        insertCategory(other_budget, "groceries", 99999);

        const auto this_month_day = current + "-03";
        insertPersonalExpense(1, monthly, "groceries", 5000, this_month_day);
        insertPersonalExpense(1, monthly, "dining", 2500, current + "-28");
        insertPersonalExpense(1, monthly, "groceries", 7777, "2000-01-15");
        insertPersonalExpense(4, other_budget, "groceries", 8888, this_month_day);
        insertIncome(1, 120000, this_month_day);
        insertIncome(1, 5000, "2000-01-20");

        moneymate::GroupRepository groups;
        const auto apartment = groups.create("Apartment", 1);
        groups.addMember(apartment.id, 2);
        groups.addMember(apartment.id, 3);
        const auto trip = groups.create("Trip", 2);
        groups.addMember(trip.id, 1);
        const auto unrelated = groups.create("Unrelated", 4);
        moneymate::ExpenseService().create(
            1, apartment.id, moneymate::ExpenseCreateInput{"Rent", "", 10000, 1, {{1, 4000}, {2, 3000}, {3, 3000}}});
        moneymate::ExpenseService().create(
            2, trip.id, moneymate::ExpenseCreateInput{"Gas", "", 6000, 2, {{1, 3000}, {2, 3000}}});
        moneymate::ExpenseService().create(
            4, unrelated.id, moneymate::ExpenseCreateInput{"Solo", "", 50000, 4, {{4, 50000}}});

        summary = moneymate::DashboardService().summary(1, current);
        require(summary["personal_spent_cents"].asInt64() == 7500, "income should not count as spending");
        require(summary["total_income_cents"].asInt64() == 120000, "income total is wrong");
        require(summary["group_share_cents"].asInt64() == 0, "unsettled group shares should not count");
        require(summary["total_spent_cents"].asInt64() == 7500, "total spending is wrong");
        require(summary["budget_cents"].asInt64() == 75000, "budget total is wrong");
        require(summary["remaining_budget_cents"].asInt64() == 67500, "remaining budget is wrong");

        require(summary["groups"].size() == 2, "expected exactly user 1's two groups");
        require(summary["groups"][0]["group_id"].asInt64() == trip.id &&
                    summary["groups"][0]["name"].asString() == "Trip",
                "groups are not newest first");
        require(summary["groups"][0]["net_cents"].asInt64() == -3000, "trip balance is wrong");
        require(summary["groups"][1]["net_cents"].asInt64() == 6000, "apartment balance is wrong");
        requireGroupsMatchBalances(1, summary);

        Json::Value settle(Json::objectValue);
        settle["from_user_id"] = Json::Int64(1);
        settle["to_user_id"] = Json::Int64(2);
        settle["amount_cents"] = Json::Int64(3000);
        moneymate::SettlementService().create(1, trip.id, moneymate::validateSettlementCreate(settle));
        summary = moneymate::DashboardService().summary(1, current);
        require(summary["groups"][0]["net_cents"].asInt64() == 0, "settlement did not clear the trip balance");
        require(summary["group_share_cents"].asInt64() == 3000, "settlement was not counted as group spending");
        require(summary["total_spent_cents"].asInt64() == 10500, "settlement spending is wrong");
        requireGroupsMatchBalances(1, summary);

        insertPersonalExpense(1, school, "textbooks", 70000, this_month_day);
        summary = moneymate::DashboardService().summary(1, current);
        require(summary["total_spent_cents"].asInt64() == 80500, "total after big expense is wrong");
        require(summary["remaining_budget_cents"].asInt64() == -5500, "over-budget amount is wrong");

        summary = moneymate::DashboardService().summary(1, "2000-01");
        require(summary["personal_spent_cents"].asInt64() == 7777 && summary["group_share_cents"].asInt64() == 0 &&
                    summary["total_income_cents"].asInt64() == 5000,
                "past month spending is wrong");
        require(summary["remaining_budget_cents"].asInt64() == 75000 - 7777, "past month remaining is wrong");

        const auto weekly_before = summary["weekly_spent_cents"].asInt64();
        const auto weekly = insertBudget(1, "Weekly", "weekly");
        insertCategory(weekly, "other", 20000);
        insertPersonalExpense(1, weekly, "other", 2000, moneymate::currentBudgetUtcDate());
        summary = moneymate::DashboardService().summary(1, "2000-01");
        const auto week = moneymate::currentWeek();
        require(summary["week_start"].asString() == week.start &&
                    summary["week_end"].asString() == week.end,
                "dashboard week dates are wrong");
        require(summary["weekly_spent_cents"].asInt64() == weekly_before + 2000 &&
                    summary["weekly_budget_cents"].asInt64() == 20000 &&
                    summary["weekly_remaining_budget_cents"].asInt64() == 18000 - weekly_before,
                "weekly dashboard totals are wrong");
        require(summary["budget_cents"].asInt64() == 75000 &&
                    summary["remaining_budget_cents"].asInt64() == 75000 - 7777,
                "weekly budget changed historical monthly totals");

        summary = moneymate::DashboardService().summary(3, current);
        require(summary["groups"].size() == 1 && summary["groups"][0]["net_cents"].asInt64() == -3000,
                "user 3 should owe 30.00 in the apartment");
        require(summary["budget_cents"].isNull(), "user 3 has no budget");
        requireGroupsMatchBalances(3, summary);

        std::filesystem::remove_all(directory);
        std::cout << "dashboard tests passed\n";
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << "dashboard test failed: " << error.what() << '\n';
        std::filesystem::remove_all(directory);
        return 1;
    }
}
