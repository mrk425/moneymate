/*
This file stores a user's savings goals and reads them back with their saved total. Every query
filters by user_id, so a user can only ever read, change, or delete their own goals.
*/

#include "moneymate/SavingsGoalRepository.h"

#include "moneymate/Database.h"
#include "moneymate/GoalAlertService.h"

#include <drogon/orm/Result.h>

namespace moneymate
{
    namespace
    {
        constexpr const char *kSelect =
            "SELECT g.id, g.name, g.target_amount_cents, g.target_date, g.created_at, "
            "COALESCE(SUM(c.amount_cents), 0) AS saved_cents, COUNT(c.id) AS contribution_count "
            "FROM savings_goals g LEFT JOIN goal_contributions c ON c.goal_id = g.id ";

        SavingsGoalRecord recordFromRow(const drogon::orm::Row &row)
        {
            return {row["id"].as<std::int64_t>(),
                    row["name"].as<std::string>(),
                    row["target_amount_cents"].as<std::int64_t>(),
                    row["target_date"].as<std::string>(),
                    row["created_at"].as<std::string>(),
                    row["saved_cents"].as<std::int64_t>(),
                    row["contribution_count"].as<std::int64_t>()};
        }

        std::optional<SavingsGoalRecord> findWith(const drogon::orm::DbClientPtr &client,
                                                  std::int64_t user_id, std::int64_t goal_id)
        {
            const auto rows = client->execSqlSync(
                std::string(kSelect) + "WHERE g.id = ? AND g.user_id = ? GROUP BY g.id", goal_id, user_id);
            if (rows.empty())
                return std::nullopt;
            return recordFromRow(rows[0]);
        }
    } // namespace

    SavingsGoalRecord SavingsGoalRepository::create(std::int64_t user_id, const SavingsGoalInput &input) const
    {
        const auto client = Database::instance().client();
        const auto rows = client->execSqlSync(
            "INSERT INTO savings_goals(user_id, name, target_amount_cents, target_date, created_at) "
            "VALUES (?, ?, ?, ?, strftime('%Y-%m-%dT%H:%M:%SZ', 'now')) RETURNING id",
            user_id, input.name, input.target_amount_cents, input.target_date);
        return *findWith(client, user_id, rows[0]["id"].as<std::int64_t>());
    }

    std::vector<SavingsGoalRecord> SavingsGoalRepository::listForUser(std::int64_t user_id) const
    {
        const auto rows = Database::instance().client()->execSqlSync(
            std::string(kSelect) + "WHERE g.user_id = ? GROUP BY g.id ORDER BY g.target_date, g.id", user_id);
        std::vector<SavingsGoalRecord> records;
        records.reserve(rows.size());
        for (const auto &row : rows)
            records.push_back(recordFromRow(row));
        return records;
    }

    std::optional<SavingsGoalRecord> SavingsGoalRepository::find(std::int64_t user_id, std::int64_t goal_id) const
    {
        return findWith(Database::instance().client(), user_id, goal_id);
    }

    std::optional<SavingsGoalRecord> SavingsGoalRepository::update(std::int64_t user_id,
                                                                   std::int64_t goal_id,
                                                                   const SavingsGoalInput &input) const
    {
        auto transaction = Database::instance().transaction();
        try
        {
            const auto result = transaction->execSqlSync(
                "UPDATE savings_goals SET name = ?, target_amount_cents = ?, target_date = ? "
                "WHERE id = ? AND user_id = ?",
                input.name, input.target_amount_cents, input.target_date, goal_id, user_id);
            if (result.affectedRows() != 1)
                return std::nullopt;
            GoalAlertService().evaluate(transaction, user_id, goal_id);
            return findWith(transaction, user_id, goal_id);
        }
        catch (...)
        {
            transaction->rollback();
            throw;
        }
    }

    bool SavingsGoalRepository::remove(std::int64_t user_id, std::int64_t goal_id) const
    {
        const auto result = Database::instance().client()->execSqlSync(
            "DELETE FROM savings_goals WHERE id = ? AND user_id = ?", goal_id, user_id);
        return result.affectedRows() == 1;
    }

} // namespace moneymate
