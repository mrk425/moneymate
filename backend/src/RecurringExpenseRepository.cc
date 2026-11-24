/*
This file stores a user's recurring expenses. Every query filters by user_id, so a user can only
ever read, change, or delete their own rows.
*/

#include "moneymate/RecurringExpenseRepository.h"

#include "moneymate/Database.h"

#include <drogon/orm/Result.h>

namespace moneymate
{
    namespace
    {
        constexpr const char *kColumns =
            "id, title, category, amount_cents, frequency, start_date, created_at, processed_through";

        RecurringExpenseRecord recordFromRow(const drogon::orm::Row &row)
        {
            return {row["id"].as<std::int64_t>(),
                    row["title"].as<std::string>(),
                    row["category"].as<std::string>(),
                    row["amount_cents"].as<std::int64_t>(),
                    row["frequency"].as<std::string>(),
                    row["start_date"].as<std::string>(),
                    row["created_at"].as<std::string>(),
                    row["processed_through"].as<std::string>()};
        }
    } // namespace

    RecurringExpenseRecord RecurringExpenseRepository::create(std::int64_t user_id,
                                                              const RecurringExpenseInput &input,
                                                              const std::string &processed_through) const
    {
        const auto rows = Database::instance().client()->execSqlSync(
            std::string("INSERT INTO recurring_expenses(user_id, title, category, amount_cents, frequency, "
                        "start_date, created_at, processed_through) "
                        "VALUES (?, ?, ?, ?, ?, ?, strftime('%Y-%m-%dT%H:%M:%SZ', 'now'), ?) RETURNING ") +
                kColumns,
            user_id, input.title, input.category, input.amount_cents, input.frequency,
            input.start_date, processed_through);
        return recordFromRow(rows[0]);
    }

    std::vector<RecurringExpenseRecord> RecurringExpenseRepository::listForUser(std::int64_t user_id) const
    {
        const auto rows = Database::instance().client()->execSqlSync(
            std::string("SELECT ") + kColumns + " FROM recurring_expenses WHERE user_id = ? ORDER BY id",
            user_id);
        std::vector<RecurringExpenseRecord> records;
        records.reserve(rows.size());
        for (const auto &row : rows)
            records.push_back(recordFromRow(row));
        return records;
    }

    std::optional<RecurringExpenseRecord> RecurringExpenseRepository::update(
        std::int64_t user_id, std::int64_t recurring_id, const RecurringExpenseInput &input,
        const std::string &processed_through) const
    {
        const auto rows = Database::instance().client()->execSqlSync(
            std::string("UPDATE recurring_expenses SET title = ?, category = ?, amount_cents = ?, "
                        "frequency = ?, start_date = ?, "
                        "processed_through = max(processed_through, ?) "
                        "WHERE id = ? AND user_id = ? RETURNING ") +
                kColumns,
            input.title, input.category, input.amount_cents, input.frequency, input.start_date,
            processed_through, recurring_id, user_id);
        if (rows.empty())
            return std::nullopt;
        return recordFromRow(rows[0]);
    }

    bool RecurringExpenseRepository::remove(std::int64_t user_id, std::int64_t recurring_id) const
    {
        const auto result = Database::instance().client()->execSqlSync(
            "DELETE FROM recurring_expenses WHERE id = ? AND user_id = ?", recurring_id, user_id);
        return result.affectedRows() == 1;
    }

} // namespace moneymate
