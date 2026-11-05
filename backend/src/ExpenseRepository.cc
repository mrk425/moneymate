/*
This file implements transactional expense and split insertion while keeping consistently ordered
expense lists, with each expense including it's split rows.
*/

#include "moneymate/ExpenseRepository.h"

#include "moneymate/Database.h"

#include <drogon/orm/Result.h>

#include <algorithm>

namespace moneymate
{
    namespace
    {
        ExpenseRecord expenseFromRow(const drogon::orm::Row &row)
        {
            return {row["id"].as<std::int64_t>(),
                    row["group_id"].as<std::int64_t>(),
                    row["title"].as<std::string>(),
                    row["description"].as<std::string>(),
                    row["amount_cents"].as<std::int64_t>(),
                    row["paid_by_user_id"].as<std::int64_t>(),
                    row["created_at"].as<std::string>(),
                    {}};
        }
    } // namespace

    ExpenseRecord ExpenseRepository::create(std::int64_t group_id,
                                            const ExpenseCreateInput &input) const
    {
        auto transaction = Database::instance().transaction();
        try
        {
            const auto rows = transaction->execSqlSync(
                "INSERT INTO expenses(group_id, paid_by, title, description, amount_cents, created_at) "
                "VALUES (?, ?, ?, ?, ?, strftime('%Y-%m-%dT%H:%M:%SZ', 'now')) "
                "RETURNING id, group_id, paid_by AS paid_by_user_id, title, description, "
                "amount_cents, created_at",
                group_id, input.paid_by_user_id, input.title, input.description, input.amount_cents);
            auto expense = expenseFromRow(rows[0]);
            expense.splits.reserve(input.splits.size());
            for (const auto &split : input.splits)
            {
                transaction->execSqlSync(
                    "INSERT INTO expense_splits(expense_id, user_id, share_amount_cents) VALUES (?, ?, ?)",
                    expense.id, split.user_id, split.share_amount_cents);
                expense.splits.push_back({split.user_id, split.share_amount_cents});
            }
            std::sort(expense.splits.begin(), expense.splits.end(),
                      [](const ExpenseSplitRecord &left, const ExpenseSplitRecord &right)
                      { return left.user_id < right.user_id; });
            return expense;
        }
        catch (...)
        {
            transaction->rollback();
            throw;
        }
    }

    std::optional<std::int64_t> ExpenseRepository::findPayer(std::int64_t group_id,
                                                             std::int64_t expense_id) const
    {
        // Scoping by group_id makes an expense from another group look nonexistent.
        const auto rows = Database::instance().client()->execSqlSync(
            "SELECT paid_by FROM expenses WHERE id = ? AND group_id = ?", expense_id, group_id);
        if (rows.empty())
            return std::nullopt;
        return rows[0]["paid_by"].as<std::int64_t>();
    }

    bool ExpenseRepository::hasFormerMember(std::int64_t group_id, std::int64_t expense_id) const
    {
        const auto rows = Database::instance().client()->execSqlSync(
            "SELECT 1 FROM expense_splits s "
            "JOIN expenses e ON e.id = s.expense_id "
            "WHERE e.id = ? AND e.group_id = ? AND NOT EXISTS ("
            "  SELECT 1 FROM group_members gm WHERE gm.group_id = e.group_id AND gm.user_id = s.user_id"
            ") LIMIT 1",
            expense_id, group_id);
        return !rows.empty();
    }

    std::optional<ExpenseRecord> ExpenseRepository::update(std::int64_t group_id,
                                                           std::int64_t expense_id,
                                                           const ExpenseCreateInput &input) const
    {
        auto transaction = Database::instance().transaction();
        try
        {
            const auto rows = transaction->execSqlSync(
                "UPDATE expenses SET title = ?, description = ?, amount_cents = ? "
                "WHERE id = ? AND group_id = ? AND paid_by = ? "
                "RETURNING id, group_id, paid_by AS paid_by_user_id, title, description, "
                "amount_cents, created_at",
                input.title, input.description, input.amount_cents,
                expense_id, group_id, input.paid_by_user_id);
            if (rows.empty())
            {
                transaction->rollback();
                return std::nullopt;
            }
            auto expense = expenseFromRow(rows[0]);
            transaction->execSqlSync("DELETE FROM expense_splits WHERE expense_id = ?", expense_id);
            expense.splits.reserve(input.splits.size());
            for (const auto &split : input.splits)
            {
                transaction->execSqlSync(
                    "INSERT INTO expense_splits(expense_id, user_id, share_amount_cents) VALUES (?, ?, ?)",
                    expense_id, split.user_id, split.share_amount_cents);
                expense.splits.push_back({split.user_id, split.share_amount_cents});
            }
            std::sort(expense.splits.begin(), expense.splits.end(),
                      [](const ExpenseSplitRecord &left, const ExpenseSplitRecord &right)
                      { return left.user_id < right.user_id; });
            return expense;
        }
        catch (...)
        {
            transaction->rollback();
            throw;
        }
    }

    std::vector<ExpenseRecord> ExpenseRepository::listForGroup(std::int64_t group_id,
                                                               std::int64_t page,
                                                               std::int64_t page_size) const
    {
        const auto offset = (page - 1) * page_size;
        const auto rows = Database::instance().client()->execSqlSync(
            "WITH paged_expenses AS ("
            "  SELECT id, group_id, paid_by AS paid_by_user_id, title, description, amount_cents, created_at "
            "  FROM expenses WHERE group_id = ? "
            "  ORDER BY created_at DESC, id DESC LIMIT ? OFFSET ?"
            ") "
            "SELECT p.id, p.group_id, p.paid_by_user_id, p.title, p.description, p.amount_cents, "
            "p.created_at, s.user_id AS split_user_id, s.share_amount_cents "
            "FROM paged_expenses p "
            "LEFT JOIN expense_splits s ON s.expense_id = p.id "
            "ORDER BY p.created_at DESC, p.id DESC, s.user_id ASC",
            group_id, page_size, offset);

        std::vector<ExpenseRecord> expenses;
        for (const auto &row : rows)
        {
            const auto id = row["id"].as<std::int64_t>();
            if (expenses.empty() || expenses.back().id != id)
                expenses.push_back(expenseFromRow(row));
            if (!row["split_user_id"].isNull())
            {
                expenses.back().splits.push_back(
                    {row["split_user_id"].as<std::int64_t>(),
                     row["share_amount_cents"].as<std::int64_t>()});
            }
        }
        return expenses;
    }

    std::optional<std::optional<std::string>> ExpenseRepository::findReceiptPath(
        std::int64_t group_id, std::int64_t expense_id) const
    {
        // Scoping by group_id makes an expense from another group look nonexistent.
        const auto rows = Database::instance().client()->execSqlSync(
            "SELECT receipt_path FROM expenses WHERE id = ? AND group_id = ?", expense_id, group_id);
        if (rows.empty())
            return std::nullopt;
        if (rows[0]["receipt_path"].isNull())
            return std::optional<std::string>{};
        return std::optional<std::string>{rows[0]["receipt_path"].as<std::string>()};
    }

    bool ExpenseRepository::replaceReceiptPath(std::int64_t group_id,
                                               std::int64_t expense_id,
                                               const std::optional<std::string> &expected_path,
                                               const std::string &new_path) const
    {
        // Compare-and-set so two concurrent uploads cannot orphan each other's files.
        const auto result = expected_path
                                ? Database::instance().client()->execSqlSync(
                                      "UPDATE expenses SET receipt_path = ? "
                                      "WHERE id = ? AND group_id = ? AND receipt_path = ?",
                                      new_path, expense_id, group_id, *expected_path)
                                : Database::instance().client()->execSqlSync(
                                      "UPDATE expenses SET receipt_path = ? "
                                      "WHERE id = ? AND group_id = ? AND receipt_path IS NULL",
                                      new_path, expense_id, group_id);
        return result.affectedRows() == 1;
    }

} // namespace moneymate
