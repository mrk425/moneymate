/*
This file stores a user's savings goals. Every query filters by user_id, so a user can only ever
read, change, or delete their own goals.
*/

#include "moneymate/SavingsGoalRepository.h"

#include "moneymate/Database.h"

#include <drogon/orm/Result.h>

namespace moneymate
{
    namespace
    {
        constexpr const char *kColumns = "id, name, target_amount_cents, target_date, created_at";

        SavingsGoalRecord recordFromRow(const drogon::orm::Row &row)
        {
            return {row["id"].as<std::int64_t>(),
                    row["name"].as<std::string>(),
                    row["target_amount_cents"].as<std::int64_t>(),
                    row["target_date"].as<std::string>(),
                    row["created_at"].as<std::string>()};
        }
    } // namespace

    SavingsGoalRecord SavingsGoalRepository::create(std::int64_t user_id, const SavingsGoalInput &input) const
    {
        const auto rows = Database::instance().client()->execSqlSync(
            std::string("INSERT INTO savings_goals(user_id, name, target_amount_cents, target_date, created_at) "
                        "VALUES (?, ?, ?, ?, strftime('%Y-%m-%dT%H:%M:%SZ', 'now')) RETURNING ") +
                kColumns,
            user_id, input.name, input.target_amount_cents, input.target_date);
        return recordFromRow(rows[0]);
    }

    std::vector<SavingsGoalRecord> SavingsGoalRepository::listForUser(std::int64_t user_id) const
    {
        const auto rows = Database::instance().client()->execSqlSync(
            std::string("SELECT ") + kColumns +
                " FROM savings_goals WHERE user_id = ? ORDER BY target_date, id",
            user_id);
        std::vector<SavingsGoalRecord> records;
        records.reserve(rows.size());
        for (const auto &row : rows)
            records.push_back(recordFromRow(row));
        return records;
    }

    std::optional<SavingsGoalRecord> SavingsGoalRepository::find(std::int64_t user_id, std::int64_t goal_id) const
    {
        const auto rows = Database::instance().client()->execSqlSync(
            std::string("SELECT ") + kColumns + " FROM savings_goals WHERE id = ? AND user_id = ?",
            goal_id, user_id);
        if (rows.empty())
            return std::nullopt;
        return recordFromRow(rows[0]);
    }

    std::optional<SavingsGoalRecord> SavingsGoalRepository::update(std::int64_t user_id,
                                                                   std::int64_t goal_id,
                                                                   const SavingsGoalInput &input) const
    {
        const auto rows = Database::instance().client()->execSqlSync(
            std::string("UPDATE savings_goals SET name = ?, target_amount_cents = ?, target_date = ? "
                        "WHERE id = ? AND user_id = ? RETURNING ") +
                kColumns,
            input.name, input.target_amount_cents, input.target_date, goal_id, user_id);
        if (rows.empty())
            return std::nullopt;
        return recordFromRow(rows[0]);
    }

    bool SavingsGoalRepository::remove(std::int64_t user_id, std::int64_t goal_id) const
    {
        const auto result = Database::instance().client()->execSqlSync(
            "DELETE FROM savings_goals WHERE id = ? AND user_id = ?", goal_id, user_id);
        return result.affectedRows() == 1;
    }

} // namespace moneymate
