/*
This file builds the end-of-month report. Spending counts every expense entry dated in the month,
including the entries created when the user settles a group debt, so the totals match the
dashboard. Budget sections reuse ReportService; group balances reuse netBalanceCents.
*/

#include "moneymate/MonthEndReportService.h"

#include "moneymate/BalanceService.h"
#include "moneymate/Database.h"
#include "moneymate/ReportService.h"
#include "moneymate/SettlementRepository.h"

#include <cstdio>
#include <stdexcept>

namespace moneymate
{
    namespace
    {
        std::int64_t checkedSubtract(std::int64_t left, std::int64_t right)
        {
            std::int64_t result = 0;
            if (__builtin_sub_overflow(left, right, &result))
                throw std::overflow_error("report total exceeds the supported range");
            return result;
        }

        // Both date formats start with "YYYY-MM", so the first seven characters are the month.
        std::int64_t personalTotalCents(std::int64_t user_id, const std::string &type, const std::string &month)
        {
            const auto rows = Database::instance().client()->execSqlSync(
                "SELECT COALESCE(SUM(amount_cents), 0) AS total FROM user_expenses "
                "WHERE user_id = ? AND type = ? AND substr(date, 1, 7) = ?",
                user_id, type, month);
            return rows[0]["total"].as<std::int64_t>();
        }

        Json::Value spendingByCategory(std::int64_t user_id, const std::string &month)
        {
            const auto rows = Database::instance().client()->execSqlSync(
                "SELECT category, SUM(amount_cents) AS total FROM user_expenses "
                "WHERE user_id = ? AND type = 'expense' AND substr(date, 1, 7) = ? "
                "GROUP BY category ORDER BY total DESC, category",
                user_id, month);
            Json::Value items(Json::arrayValue);
            for (const auto &row : rows)
            {
                Json::Value item(Json::objectValue);
                item["category"] = row["category"].as<std::string>();
                item["amount_cents"] = Json::Int64(row["total"].as<std::int64_t>());
                items.append(item);
            }
            return items;
        }

        Json::Value budgetPerformance(std::int64_t user_id, const std::string &month)
        {
            const auto budgets = Database::instance().client()->execSqlSync(
                "SELECT id FROM budgets WHERE user_id = ? ORDER BY id", user_id);
            const int year = std::stoi(month.substr(0, 4));
            const int month_number = std::stoi(month.substr(5, 2));
            Json::Value items(Json::arrayValue);
            for (const auto &budget : budgets)
                items.append(ReportService().monthly(user_id, budget["id"].as<std::int64_t>(), year, month_number));
            return items;
        }

        Json::Value groupActivity(std::int64_t user_id, const std::string &month)
        {
            const auto client = Database::instance().client();
            const auto groups = client->execSqlSync(
                "SELECT g.id, g.name, "
                "(SELECT COUNT(*) FROM expenses e "
                "  WHERE e.group_id = g.id AND substr(e.created_at, 1, 7) = ?) AS expense_count, "
                "(SELECT COALESCE(SUM(e.amount_cents), 0) FROM expenses e "
                "  WHERE e.group_id = g.id AND substr(e.created_at, 1, 7) = ?) AS group_spent_cents, "
                "(SELECT COALESCE(SUM(s.share_amount_cents), 0) FROM expense_splits s "
                "  JOIN expenses e ON e.id = s.expense_id "
                "  WHERE e.group_id = g.id AND s.user_id = ? AND substr(e.created_at, 1, 7) = ?) "
                "  AS your_share_cents, "
                "(SELECT COALESCE(SUM(st.amount_cents), 0) FROM settlements st "
                "  WHERE st.group_id = g.id AND st.from_user = ? AND substr(st.created_at, 1, 7) = ?) "
                "  AS settlements_paid_cents, "
                "(SELECT COALESCE(SUM(st.amount_cents), 0) FROM settlements st "
                "  WHERE st.group_id = g.id AND st.to_user = ? AND substr(st.created_at, 1, 7) = ?) "
                "  AS settlements_received_cents "
                "FROM groups g JOIN group_members gm ON gm.group_id = g.id "
                "WHERE gm.user_id = ? "
                "ORDER BY g.created_at DESC, g.id DESC",
                month, month, user_id, month, user_id, month, user_id, month, user_id);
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
                item["expense_count"] = Json::Int64(group["expense_count"].as<std::int64_t>());
                item["group_spent_cents"] = Json::Int64(group["group_spent_cents"].as<std::int64_t>());
                item["your_share_cents"] = Json::Int64(group["your_share_cents"].as<std::int64_t>());
                item["settlements_paid_cents"] = Json::Int64(group["settlements_paid_cents"].as<std::int64_t>());
                item["settlements_received_cents"] =
                    Json::Int64(group["settlements_received_cents"].as<std::int64_t>());
                item["net_cents"] = Json::Int64(net);
                items.append(item);
            }
            return items;
        }
    } // namespace

    std::string previousMonth(const std::string &month)
    {
        int year = std::stoi(month.substr(0, 4));
        int number = std::stoi(month.substr(5, 2)) - 1;
        if (number == 0)
        {
            number = 12;
            --year;
        }
        char buffer[16];
        std::snprintf(buffer, sizeof buffer, "%04d-%02d", year, number);
        return buffer;
    }

    Json::Value MonthEndReportService::build(std::int64_t user_id, const std::string &month) const
    {
        const auto income = personalTotalCents(user_id, "income", month);
        const auto spent = personalTotalCents(user_id, "expense", month);

        Json::Value report(Json::objectValue);
        report["month"] = month;
        report["income_cents"] = Json::Int64(income);
        report["spent_cents"] = Json::Int64(spent);
        report["net_cents"] = Json::Int64(checkedSubtract(income, spent));
        report["previous_month_spent_cents"] = Json::Int64(personalTotalCents(user_id, "expense", previousMonth(month)));
        report["spending_by_category"] = spendingByCategory(user_id, month);
        report["budgets"] = budgetPerformance(user_id, month);
        report["groups"] = groupActivity(user_id, month);
        return report;
    }

} // namespace moneymate
