/*
This file implements transactional expense and split insertion while keeping consistently ordered
expense lists, with each expense including it's split rows.
*/

#include "moneymate/ExpenseRepository.h"

#include "moneymate/Database.h"
#include "moneymate/BudgetAlertService.h"

#include <drogon/orm/Result.h>

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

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
                    {},
                    row["category"].as<std::string>()};
        }
    } // namespace

    ExpenseRecord ExpenseRepository::create(std::int64_t group_id,
                                            const ExpenseCreateInput &input) const
    {
        auto transaction = Database::instance().transaction();
        try
        {
            const auto rows = transaction->execSqlSync(
                "INSERT INTO expenses(group_id, paid_by, title, description, amount_cents, "
                "created_at, category, tracks_personal_shares) "
                "VALUES (?, ?, ?, ?, ?, strftime('%Y-%m-%dT%H:%M:%SZ', 'now'), ?, 1) "
                "RETURNING id, group_id, paid_by AS paid_by_user_id, title, description, "
                "amount_cents, created_at, category",
                group_id, input.paid_by_user_id, input.title, input.description,
                input.amount_cents, input.category.value_or("other"));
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
            for (const auto &split : expense.splits)
            {
                transaction->execSqlSync(
                    "INSERT INTO user_expenses(user_id, title, category, amount_cents, date, "
                    "type, budget_id, created_at, source_group_expense_id) "
                    "VALUES (?, ?, ?, ?, ?, 'expense', NULL, ?, ?)",
                    split.user_id, expense.title, expense.category, split.share_amount_cents,
                    expense.created_at.substr(0, 10), expense.created_at, expense.id);
            }
            for (const auto &split : expense.splits)
                BudgetAlertService().evaluateGroupShare(
                    transaction, split.user_id, expense.category, expense.created_at);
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
            const auto old_expense = transaction->execSqlSync(
                "SELECT category, tracks_personal_shares FROM expenses "
                "WHERE id = ? AND group_id = ? AND paid_by = ?",
                expense_id, group_id, input.paid_by_user_id);
            if (old_expense.empty())
            {
                transaction->rollback();
                return std::nullopt;
            }
            const bool tracks_shares = old_expense[0]["tracks_personal_shares"].as<int>() == 1;
            struct OldShare { std::int64_t id; std::string category; bool overridden; };
            std::unordered_map<std::int64_t, OldShare> old_shares;
            if (tracks_shares)
            {
                const auto rows = transaction->execSqlSync(
                    "SELECT id, user_id, category, group_category_override FROM user_expenses "
                    "WHERE source_group_expense_id = ?", expense_id);
                for (const auto &row : rows)
                    old_shares.emplace(row["user_id"].as<std::int64_t>(),
                                       OldShare{row["id"].as<std::int64_t>(),
                                                row["category"].as<std::string>(),
                                                row["group_category_override"].as<int>() == 1});
            }
            const auto rows = transaction->execSqlSync(
                "UPDATE expenses SET title = ?, description = ?, amount_cents = ?, category = ? "
                "WHERE id = ? AND group_id = ? AND paid_by = ? "
                "RETURNING id, group_id, paid_by AS paid_by_user_id, title, description, "
                "amount_cents, created_at, category",
                input.title, input.description, input.amount_cents,
                input.category.value_or(old_expense[0]["category"].as<std::string>()),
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
            if (tracks_shares)
            {
                std::unordered_set<std::int64_t> retained;
                for (const auto &split : expense.splits)
                {
                    retained.insert(split.user_id);
                    const auto existing = old_shares.find(split.user_id);
                    if (existing == old_shares.end())
                    {
                        transaction->execSqlSync(
                            "INSERT INTO user_expenses(user_id, title, category, amount_cents, date, "
                            "type, budget_id, created_at, source_group_expense_id) "
                            "VALUES (?, ?, ?, ?, ?, 'expense', NULL, ?, ?)",
                            split.user_id, expense.title, expense.category, split.share_amount_cents,
                            expense.created_at.substr(0, 10), expense.created_at, expense.id);
                    }
                    else
                    {
                        transaction->execSqlSync(
                            "UPDATE user_expenses SET title = ?, amount_cents = ?, "
                            "category = CASE WHEN group_category_override = 0 THEN ? ELSE category END "
                            "WHERE id = ?",
                            expense.title, split.share_amount_cents, expense.category,
                            existing->second.id);
                    }
                }
                for (const auto &[user_id, share] : old_shares)
                    if (!retained.contains(user_id))
                        transaction->execSqlSync("DELETE FROM user_expenses WHERE id = ?", share.id);
                for (const auto &[user_id, share] : old_shares)
                    BudgetAlertService().evaluateGroupShare(
                        transaction, user_id, share.category, expense.created_at);
                for (const auto &split : expense.splits)
                {
                    const auto existing = old_shares.find(split.user_id);
                    const auto category = existing != old_shares.end() && existing->second.overridden
                        ? existing->second.category : expense.category;
                    BudgetAlertService().evaluateGroupShare(
                        transaction, split.user_id, category, expense.created_at);
                }
            }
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
            "  SELECT id, group_id, paid_by AS paid_by_user_id, title, description, amount_cents, created_at, category "
            "  FROM expenses WHERE group_id = ? "
            "  ORDER BY created_at DESC, id DESC LIMIT ? OFFSET ?"
            ") "
            "SELECT p.id, p.group_id, p.paid_by_user_id, p.title, p.description, p.amount_cents, "
            "p.created_at, p.category, s.user_id AS split_user_id, s.share_amount_cents "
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
