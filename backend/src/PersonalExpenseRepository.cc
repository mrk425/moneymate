/*
This file stores a user's own (non-group) income and expenses. Every query filters by user_id, so a user
can only ever read, change, or delete their own rows.
*/

#include "moneymate/PersonalExpenseRepository.h"

#include "moneymate/Database.h"

#include <drogon/orm/Result.h>

namespace moneymate
{
    namespace
    {
        constexpr const char *kColumns = "id, user_id, title, category, amount_cents, date, created_at, type";

        PersonalExpenseRecord recordFromRow(const drogon::orm::Row &row)
        {
            return {row["id"].as<std::int64_t>(),
                    row["user_id"].as<std::int64_t>(),
                    row["title"].as<std::string>(),
                    row["category"].as<std::string>(),
                    row["amount_cents"].as<std::int64_t>(),
                    row["date"].as<std::string>(),
                    row["created_at"].as<std::string>(),
                    row["type"].as<std::string>()};
        }
    } // namespace

    PersonalExpenseRecord PersonalExpenseRepository::create(std::int64_t user_id,
                                                            const PersonalExpenseInput &input) const
    {
        const auto rows = Database::instance().client()->execSqlSync(
            std::string("INSERT INTO user_expenses(user_id, title, category, amount_cents, date, type, created_at) "
                        "VALUES (?, ?, ?, ?, ?, ?, strftime('%Y-%m-%dT%H:%M:%SZ', 'now')) RETURNING ") +
                kColumns,
            user_id, input.title, input.category, input.amount_cents, input.date, input.type);
        return recordFromRow(rows[0]);
    }

    std::vector<PersonalExpenseRecord> PersonalExpenseRepository::listForUser(std::int64_t user_id,
                                                                             std::int64_t page,
                                                                             std::int64_t page_size) const
    {
        const auto offset = (page - 1) * page_size;
        const auto rows = Database::instance().client()->execSqlSync(
            std::string("SELECT ") + kColumns +
                " FROM user_expenses WHERE user_id = ? ORDER BY date DESC, id DESC LIMIT ? OFFSET ?",
            user_id, page_size, offset);
        std::vector<PersonalExpenseRecord> expenses;
        expenses.reserve(rows.size());
        for (const auto &row : rows)
            expenses.push_back(recordFromRow(row));
        return expenses;
    }

    std::optional<PersonalExpenseRecord> PersonalExpenseRepository::update(
        std::int64_t user_id, std::int64_t expense_id, const PersonalExpenseInput &input) const
    {
        const auto rows = Database::instance().client()->execSqlSync(
            std::string("UPDATE user_expenses SET title = ?, category = ?, amount_cents = ?, date = ?, type = ? "
                        "WHERE id = ? AND user_id = ? RETURNING ") +
                kColumns,
            input.title, input.category, input.amount_cents, input.date, input.type, expense_id, user_id);
        if (rows.empty())
            return std::nullopt;
        return recordFromRow(rows[0]);
    }

    bool PersonalExpenseRepository::remove(std::int64_t user_id, std::int64_t expense_id) const
    {
        const auto result = Database::instance().client()->execSqlSync(
            "DELETE FROM user_expenses WHERE id = ? AND user_id = ?", expense_id, user_id);
        return result.affectedRows() == 1;
    }

} // namespace moneymate
