/*
This file stores the money put toward savings goals. Every query first checks that the goal
belongs to the requesting user.
*/

#include "moneymate/GoalContributionRepository.h"

#include "moneymate/Database.h"
#include "moneymate/GoalAlertService.h"

#include <drogon/orm/Result.h>

namespace moneymate
{
    namespace
    {
        constexpr const char *kColumns = "id, goal_id, amount_cents, date, note, created_at";

        GoalContributionRecord recordFromRow(const drogon::orm::Row &row)
        {
            std::optional<std::string> note;
            if (!row["note"].isNull())
                note = row["note"].as<std::string>();
            return {row["id"].as<std::int64_t>(),
                    row["goal_id"].as<std::int64_t>(),
                    row["amount_cents"].as<std::int64_t>(),
                    row["date"].as<std::string>(),
                    std::move(note),
                    row["created_at"].as<std::string>()};
        }

        bool ownsGoal(const drogon::orm::DbClientPtr &client, std::int64_t user_id, std::int64_t goal_id)
        {
            return !client->execSqlSync("SELECT 1 FROM savings_goals WHERE id = ? AND user_id = ?", goal_id, user_id)
                        .empty();
        }
    } // namespace

    std::optional<GoalContributionRecord> GoalContributionRepository::create(std::int64_t user_id,
                                                                             std::int64_t goal_id,
                                                                             const GoalContributionInput &input) const
    {
        auto transaction = Database::instance().transaction();
        try
        {
            if (!ownsGoal(transaction, user_id, goal_id))
                return std::nullopt;
            const auto rows =
                input.note
                    ? transaction->execSqlSync(
                          std::string("INSERT INTO goal_contributions(goal_id, amount_cents, date, note, created_at) "
                                      "VALUES (?, ?, ?, ?, strftime('%Y-%m-%dT%H:%M:%SZ', 'now')) RETURNING ") +
                              kColumns,
                          goal_id, input.amount_cents, input.date, *input.note)
                    : transaction->execSqlSync(
                          std::string("INSERT INTO goal_contributions(goal_id, amount_cents, date, created_at) "
                                      "VALUES (?, ?, ?, strftime('%Y-%m-%dT%H:%M:%SZ', 'now')) RETURNING ") +
                              kColumns,
                          goal_id, input.amount_cents, input.date);
            GoalAlertService().evaluate(transaction, user_id, goal_id);
            return recordFromRow(rows[0]);
        }
        catch (...)
        {
            transaction->rollback();
            throw;
        }
    }

    std::optional<std::vector<GoalContributionRecord>> GoalContributionRepository::listForGoal(
        std::int64_t user_id, std::int64_t goal_id) const
    {
        const auto client = Database::instance().client();
        if (!ownsGoal(client, user_id, goal_id))
            return std::nullopt;
        const auto rows = client->execSqlSync(
            std::string("SELECT ") + kColumns +
                " FROM goal_contributions WHERE goal_id = ? ORDER BY date DESC, id DESC",
            goal_id);
        std::vector<GoalContributionRecord> records;
        records.reserve(rows.size());
        for (const auto &row : rows)
            records.push_back(recordFromRow(row));
        return records;
    }

    bool GoalContributionRepository::remove(std::int64_t user_id, std::int64_t goal_id,
                                            std::int64_t contribution_id) const
    {
        const auto result = Database::instance().client()->execSqlSync(
            "DELETE FROM goal_contributions WHERE id = ? AND goal_id = ? "
            "AND goal_id IN (SELECT id FROM savings_goals WHERE user_id = ?)",
            contribution_id, goal_id, user_id);
        return result.affectedRows() == 1;
    }

} // namespace moneymate
