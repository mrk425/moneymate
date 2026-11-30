/*
This file builds the dashboard summary: monthly spending and income, remaining budget, and the
user's net balance in each group, calculated the same way as GET /groups/{id}/balances.
*/

#include "moneymate/DashboardService.h"

#include "moneymate/BalanceService.h"
#include "moneymate/BudgetPeriod.h"
#include "moneymate/Database.h"
#include "moneymate/Errors.h"
#include "moneymate/SettlementRepository.h"
#include "moneymate/UserPreferences.h"

#include <cctype>
#include <ctime>
#include <stdexcept>

namespace moneymate
{
    namespace
    {
        std::int64_t checkedAdd(std::int64_t left, std::int64_t right)
        {
            std::int64_t result = 0;
            if (__builtin_add_overflow(left, right, &result))
                throw std::overflow_error("spending exceeds the supported range");
            return result;
        }

        // Both date formats start with "YYYY-MM", so the first seven characters are the month.
        std::int64_t personalTotalCents(std::int64_t user_id,
                                        const std::string &type,
                                        const std::string &month,
                                        bool group_derived = false)
        {
            const auto rows = Database::instance().client()->execSqlSync(
                "SELECT COALESCE(SUM(amount_cents), 0) AS total FROM user_expenses "
                "WHERE user_id = ? AND type = ? AND substr(date, 1, 7) = ? "
                "AND ((? = 1 AND (source_settlement_id IS NOT NULL OR "
                "source_group_expense_id IS NOT NULL)) OR "
                "(? = 0 AND source_settlement_id IS NULL AND "
                "source_group_expense_id IS NULL))",
                user_id, type, month, group_derived ? 1 : 0, group_derived ? 1 : 0);
            return rows[0]["total"].as<std::int64_t>();
        }

        std::int64_t groupShareCents(std::int64_t user_id, const std::string &month)
        {
            return personalTotalCents(user_id, "expense", month, true);
        }

        // All spending in [period.start, period.next_start): own entries, group shares and settlements.
        std::int64_t weeklySpentCents(std::int64_t user_id, const BudgetPeriod& week)
        {
            const auto rows = Database::instance().client()->execSqlSync(
                "SELECT COALESCE(SUM(amount_cents), 0) AS total FROM user_expenses "
                "WHERE user_id = ? AND type = 'expense' "
                "AND substr(date, 1, 10) >= ? AND substr(date, 1, 10) < ?",
                user_id, week.start, week.next_start);
            return rows[0]["total"].as<std::int64_t>();
        }

        std::optional<std::int64_t> budgetCents(std::int64_t user_id,
                                                const std::string& frequency)
        {
            const auto rows = Database::instance().client()->execSqlSync(
                "SELECT SUM(c.planned_amount_cents) AS total "
                "FROM budget_categories c JOIN budgets b ON b.id = c.budget_id "
                "WHERE b.user_id = ? AND b.frequency = ?",
                user_id, frequency);
            if (rows[0]["total"].isNull())
                return std::nullopt;
            return rows[0]["total"].as<std::int64_t>();
        }

        Json::Value groupBalances(std::int64_t user_id)
        {
            const auto groups = Database::instance().client()->execSqlSync(
                "SELECT g.id, g.name FROM groups g "
                "JOIN group_members gm ON gm.group_id = g.id "
                "WHERE gm.user_id = ? "
                "ORDER BY g.created_at DESC, g.id DESC",
                user_id);
            Json::Value items(Json::arrayValue);
            for (const auto &group : groups)
            {
                const auto group_id = group["id"].as<std::int64_t>();
                std::int64_t net = 0;
                for (const auto &totals : SettlementRepository().memberTotals(group_id))
                {
                    if (totals.user_id == user_id)
                        net = netBalanceCents(totals);
                }
                Json::Value item(Json::objectValue);
                item["group_id"] = Json::Int64(group_id);
                item["name"] = group["name"].as<std::string>();
                item["net_cents"] = Json::Int64(net);
                items.append(item);
            }
            return items;
        }

        Json::Value optionalCents(std::optional<std::int64_t> cents)
        {
            return cents ? Json::Value(Json::Int64(*cents)) : Json::Value(Json::nullValue);
        }
    } // namespace

    std::string currentUtcMonth()
    {
        const auto now = std::time(nullptr);
        std::tm utc{};
        gmtime_r(&now, &utc);
        char buffer[8];
        std::strftime(buffer, sizeof buffer, "%Y-%m", &utc);
        return buffer;
    }

    std::string validateMonth(const std::string &month)
    {
        const auto invalid = [] {
            return DomainError(drogon::k400BadRequest, "invalid_month", "month must be in YYYY-MM format");
        };
        if (month.size() != 7 || month[4] != '-')
            throw invalid();
        for (std::size_t i = 0; i < month.size(); ++i)
        {
            if (i != 4 && !std::isdigit(static_cast<unsigned char>(month[i])))
                throw invalid();
        }
        const auto number = std::stoi(month.substr(5, 2));
        if (number < 1 || number > 12)
            throw invalid();
        return month;
    }

    std::optional<std::int64_t> remainingBudgetCents(std::optional<std::int64_t> budget_cents,
                                                     std::int64_t spent_cents)
    {
        if (!budget_cents)
            return std::nullopt;
        std::int64_t result = 0;
        if (__builtin_sub_overflow(*budget_cents, spent_cents, &result))
            throw std::overflow_error("remaining budget exceeds the supported range");
        return result;
    }

    Json::Value DashboardService::summary(std::int64_t user_id, const std::string &month) const
    {
        const auto personal = personalTotalCents(user_id, "expense", month);
        const auto group_share = groupShareCents(user_id, month);
        const auto spent = checkedAdd(personal, group_share);
        const auto budget = budgetCents(user_id, "monthly");
        // With the default start day the budget month is the requested calendar month. Otherwise
        // the monthly budget is measured over the current budget month (e.g. Nov 15 - Dec 14),
        // the same period the Budgets screen and budget alerts use.
        const auto start_day = monthStartDay(Database::instance().client(), user_id);
        const auto budget_period = start_day == 1
            ? budgetMonth(std::stoi(month.substr(0, 4)), std::stoi(month.substr(5, 2)), 1)
            : budgetMonthForDate(currentBudgetUtcDate(), start_day);
        const auto budget_spent = start_day == 1 ? spent : weeklySpentCents(user_id, budget_period);
        const auto week = currentWeek();
        const auto weekly_spent = weeklySpentCents(user_id, week);
        const auto weekly_budget = budgetCents(user_id, "weekly");

        Json::Value response(Json::objectValue);
        response["month"] = month;
        response["total_spent_cents"] = Json::Int64(spent);
        response["personal_spent_cents"] = Json::Int64(personal);
        response["group_share_cents"] = Json::Int64(group_share);
        response["total_income_cents"] = Json::Int64(personalTotalCents(user_id, "income", month));
        response["budget_cents"] = optionalCents(budget);
        response["remaining_budget_cents"] = optionalCents(remainingBudgetCents(budget, budget_spent));
        response["budget_period_start"] = budget_period.start;
        response["budget_period_end"] = budget_period.end;
        response["budget_spent_cents"] = Json::Int64(budget_spent);
        response["week_start"] = week.start;
        response["week_end"] = week.end;
        response["weekly_spent_cents"] = Json::Int64(weekly_spent);
        response["weekly_budget_cents"] = optionalCents(weekly_budget);
        response["weekly_remaining_budget_cents"] =
            optionalCents(remainingBudgetCents(weekly_budget, weekly_spent));
        response["groups"] = groupBalances(user_id);
        return response;
    }

} // namespace moneymate
