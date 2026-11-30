/*
This file stores a user's own (non-group) income and expenses. Every query filters by user_id, so a user
can only ever read, change, or delete their own rows.
*/

#include "moneymate/PersonalExpenseRepository.h"

#include "moneymate/Database.h"
#include "moneymate/BudgetAlertService.h"
#include "moneymate/BudgetPeriod.h"
#include "moneymate/DashboardService.h"

#include <drogon/orm/Result.h>

namespace moneymate
{
    namespace
    {
        constexpr const char *kColumns =
            "id, user_id, title, category, amount_cents, date, created_at, type, "
            "budget_id, source_settlement_id, source_group_expense_id, source_recurring_expense_id";

        PersonalExpenseRecord recordFromRow(const drogon::orm::Row &row)
        {
            return {row["id"].as<std::int64_t>(),
                    row["user_id"].as<std::int64_t>(),
                    row["title"].as<std::string>(),
                    row["category"].as<std::string>(),
                    row["amount_cents"].as<std::int64_t>(),
                    row["date"].as<std::string>(),
                    row["created_at"].as<std::string>(),
                    row["type"].as<std::string>(),
                    row["budget_id"].isNull()
                        ? std::optional<std::int64_t>{}
                        : std::optional<std::int64_t>{row["budget_id"].as<std::int64_t>()},
                    row["source_settlement_id"].isNull()
                        ? std::optional<std::int64_t>{}
                        : std::optional<std::int64_t>{row["source_settlement_id"].as<std::int64_t>()},
                    row["source_group_expense_id"].isNull()
                        ? std::optional<std::int64_t>{}
                        : std::optional<std::int64_t>{row["source_group_expense_id"].as<std::int64_t>()},
                    row["source_recurring_expense_id"].isNull()
                        ? std::optional<std::int64_t>{}
                        : std::optional<std::int64_t>{row["source_recurring_expense_id"].as<std::int64_t>()}};
        }

        void evaluateAlert(const drogon::orm::DbClientPtr &client,
                           const PersonalExpenseRecord &record)
        {
            if (record.type != "expense") return;
            const auto alerts = BudgetAlertService();
            if (record.source_group_expense_id)
            {
                alerts.evaluateGroupShare(client, record.user_id, record.category, record.date);
                return;
            }
            if (record.source_recurring_expense_id)
            {
                alerts.evaluateRecurringExpense(client, record.user_id, record.category, record.date);
                return;
            }
            if (record.budget_id)
                alerts.evaluateForExpense(client, record.user_id, *record.budget_id,
                                          record.category, record.date);
            if (record.date.substr(0, 7) == currentUtcMonth())
                alerts.evaluateOverall(client, record.user_id, "monthly");
            const auto week = currentWeek();
            if (record.date.substr(0, 10) >= week.start &&
                record.date.substr(0, 10) < week.next_start)
                alerts.evaluateOverall(client, record.user_id, "weekly");
        }
    } // namespace

    PersonalExpenseRecord PersonalExpenseRepository::create(std::int64_t user_id,
                                                            const PersonalExpenseInput &input) const
    {
        auto transaction = Database::instance().transaction();
        try
        {
        const auto rows = transaction->execSqlSync(
            std::string("INSERT INTO user_expenses(user_id, title, category, amount_cents, date, type, "
                        "budget_id, created_at) VALUES (?, ?, ?, ?, ?, ?, ?, "
                        "strftime('%Y-%m-%dT%H:%M:%SZ', 'now')) RETURNING ") +
                kColumns,
            user_id, input.title, input.category, input.amount_cents, input.date, input.type,
            input.budget_id);
        const auto created = recordFromRow(rows[0]);
        evaluateAlert(transaction, created);
        return created;
        }
        catch (...)
        {
            transaction->rollback();
            throw;
        }
    }

    std::vector<PersonalExpenseRecord> PersonalExpenseRepository::listForUser(
        std::int64_t user_id,
        std::int64_t page,
        std::int64_t page_size,
        const PersonalExpenseFilter &filter) const
    {
        const auto offset = (page - 1) * page_size;
        const auto rows = Database::instance().client()->execSqlSync(
            std::string("SELECT ") + kColumns +
                " FROM user_expenses WHERE user_id = ? "
                "AND (? = 0 OR budget_id = ? OR "
                "((source_group_expense_id IS NOT NULL OR "
                "source_recurring_expense_id IS NOT NULL) AND EXISTS ("
                "SELECT 1 FROM budget_categories c WHERE c.budget_id = ? "
                "AND c.category = user_expenses.category))) "
                "AND (? = '' OR substr(date, 1, 7) = ?) "
                "AND (? = '' OR category = ?) "
                "AND (? = '' OR type = ?) "
                "AND (? = '' OR (? = 'personal' AND source_recurring_expense_id IS NULL AND "
                "source_group_expense_id IS NULL AND source_settlement_id IS NULL) OR "
                "(? = 'recurring' AND source_recurring_expense_id IS NOT NULL) OR "
                "(? = 'group_share' AND source_group_expense_id IS NOT NULL) OR "
                "(? = 'group_settlement' AND source_settlement_id IS NOT NULL)) "
                "AND (? = '' OR substr(date, 1, 10) >= ?) "
                "AND (? = '' OR substr(date, 1, 10) <= ?) "
                "ORDER BY date DESC, id DESC LIMIT ? OFFSET ?",
            user_id,
            filter.budget_id.value_or(0), filter.budget_id.value_or(0),
            filter.budget_id.value_or(0),
            filter.month.value_or(""), filter.month.value_or(""),
            filter.category.value_or(""), filter.category.value_or(""),
            filter.type.value_or(""), filter.type.value_or(""),
            filter.source.value_or(""), filter.source.value_or(""), filter.source.value_or(""),
            filter.source.value_or(""), filter.source.value_or(""),
            filter.from.value_or(""), filter.from.value_or(""),
            filter.to.value_or(""), filter.to.value_or(""),
            page_size, offset);
        std::vector<PersonalExpenseRecord> expenses;
        expenses.reserve(rows.size());
        for (const auto &row : rows)
            expenses.push_back(recordFromRow(row));
        return expenses;
    }

    std::optional<PersonalExpenseRecord> PersonalExpenseRepository::findForUser(
        std::int64_t user_id, std::int64_t expense_id) const
    {
        const auto rows = Database::instance().client()->execSqlSync(
            std::string("SELECT ") + kColumns + " FROM user_expenses WHERE id = ? AND user_id = ?",
            expense_id, user_id);
        if (rows.empty())
            return std::nullopt;
        return recordFromRow(rows[0]);
    }

    std::optional<PersonalExpenseRecord> PersonalExpenseRepository::update(
        std::int64_t user_id, std::int64_t expense_id, const PersonalExpenseInput &input) const
    {
        auto transaction = Database::instance().transaction();
        try
        {
        const auto before_rows = transaction->execSqlSync(
            std::string("SELECT ") + kColumns + " FROM user_expenses WHERE id = ? AND user_id = ?",
            expense_id, user_id);
        if (before_rows.empty())
        {
            transaction->rollback();
            return std::nullopt;
        }
        const auto before = recordFromRow(before_rows[0]);
        const auto rows = transaction->execSqlSync(
            std::string("UPDATE user_expenses SET title = ?, category = ?, amount_cents = ?, date = ?, type = ?, "
                        "budget_id = ? "
                        "WHERE id = ? AND user_id = ? AND source_group_expense_id IS NULL RETURNING ") +
                kColumns,
            input.title, input.category, input.amount_cents, input.date, input.type, input.budget_id,
            expense_id, user_id);
        if (rows.empty())
        {
            transaction->rollback();
            return std::nullopt;
        }
        const auto updated = recordFromRow(rows[0]);
        evaluateAlert(transaction, before);
        evaluateAlert(transaction, updated);
        return updated;
        }
        catch (...)
        {
            transaction->rollback();
            throw;
        }
    }

    std::optional<PersonalExpenseRecord> PersonalExpenseRepository::updateBudgetLink(
        std::int64_t user_id, std::int64_t expense_id, const BudgetLinkInput &input) const
    {
        auto transaction = Database::instance().transaction();
        try
        {
        const auto before_rows = transaction->execSqlSync(
            std::string("SELECT ") + kColumns + " FROM user_expenses WHERE id = ? AND user_id = ?",
            expense_id, user_id);
        if (before_rows.empty())
        {
            transaction->rollback();
            return std::nullopt;
        }
        const auto before = recordFromRow(before_rows[0]);
        const auto rows = transaction->execSqlSync(
            std::string("UPDATE user_expenses SET category = ?, budget_id = ?, "
                        "group_category_override = CASE WHEN source_group_expense_id IS NOT NULL "
                        "THEN 1 ELSE group_category_override END "
                        "WHERE id = ? AND user_id = ? AND type = 'expense' "
                        "AND (source_group_expense_id IS NULL OR ? IS NULL) RETURNING ") +
                kColumns,
            input.category, input.budget_id, expense_id, user_id, input.budget_id);
        if (rows.empty())
        {
            transaction->rollback();
            return std::nullopt;
        }
        const auto updated = recordFromRow(rows[0]);
        evaluateAlert(transaction, before);
        evaluateAlert(transaction, updated);
        return updated;
        }
        catch (...)
        {
            transaction->rollback();
            throw;
        }
    }

    bool PersonalExpenseRepository::remove(std::int64_t user_id, std::int64_t expense_id) const
    {
        auto transaction = Database::instance().transaction();
        try
        {
            const auto rows = transaction->execSqlSync(
                std::string("SELECT ") + kColumns + " FROM user_expenses WHERE id = ? AND user_id = ?",
                expense_id, user_id);
            if (rows.empty())
            {
                transaction->rollback();
                return false;
            }
            const auto before = recordFromRow(rows[0]);
            const auto result = transaction->execSqlSync(
                "DELETE FROM user_expenses WHERE id = ? AND user_id = ? "
                "AND source_group_expense_id IS NULL", expense_id, user_id);
            if (result.affectedRows() == 0)
            {
                transaction->rollback();
                return false;
            }
            evaluateAlert(transaction, before);
            return true;
        }
        catch (...)
        {
            transaction->rollback();
            throw;
        }
    }

} // namespace moneymate
