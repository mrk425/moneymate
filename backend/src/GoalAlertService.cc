/*
This file sends the savings goal notifications. It mirrors the budget alerts: reaching 80% sends
one goal_80_percent notification, reaching 100% sends one goal_100_percent notification, and a
jump straight to 100% sends only the 100% one. The deduplication key includes the target amount,
so raising a goal's target lets the alerts fire again for the new amount.
*/

#include "moneymate/GoalAlertService.h"

#include <json/json.h>

#include <sstream>
#include <string>

namespace moneymate
{
    namespace
    {
        // The user's goal_alerts preference; missing (or unreadable preferences) means enabled.
        bool alertsEnabled(const drogon::orm::DbClientPtr &client, std::int64_t user_id)
        {
            const auto rows = client->execSqlSync("SELECT preferences FROM users WHERE id = ?", user_id);
            if (rows.empty())
                return false;
            Json::Value preferences;
            Json::CharReaderBuilder builder;
            std::string errors;
            std::istringstream stream(rows[0]["preferences"].as<std::string>());
            if (!Json::parseFromStream(builder, stream, &preferences, &errors) || !preferences.isObject())
                return true;
            return !preferences.isMember("goal_alerts") || preferences["goal_alerts"].asBool();
        }

        std::string key(std::int64_t user_id, std::int64_t goal_id, std::int64_t target_cents, int threshold)
        {
            return "goal:" + std::to_string(user_id) + ":" + std::to_string(goal_id) + ":" +
                   std::to_string(target_cents) + ":" + std::to_string(threshold);
        }

        bool exists(const drogon::orm::DbClientPtr &client, const std::string &dedupe_key)
        {
            return !client->execSqlSync("SELECT 1 FROM notifications WHERE dedupe_key = ?", dedupe_key).empty();
        }

        void insert(const drogon::orm::DbClientPtr &client, std::int64_t user_id, const std::string &name,
                    int threshold, const std::string &dedupe_key)
        {
            const auto type = threshold == 100 ? "goal_100_percent" : "goal_80_percent";
            const auto message = threshold == 100
                                     ? "You reached your savings goal \"" + name + "\"!"
                                     : "You've saved 80% of your savings goal \"" + name + "\".";
            client->execSqlSync(
                "INSERT INTO notifications(user_id, type, message, created_at, dedupe_key) "
                "VALUES (?, ?, ?, strftime('%Y-%m-%dT%H:%M:%SZ', 'now'), ?) "
                "ON CONFLICT(dedupe_key) DO NOTHING",
                user_id, type, message, dedupe_key);
        }
    } // namespace

    void GoalAlertService::evaluate(const drogon::orm::DbClientPtr &client, std::int64_t user_id,
                                    std::int64_t goal_id) const
    {
        if (!alertsEnabled(client, user_id))
            return;
        const auto rows = client->execSqlSync(
            "SELECT g.name, g.target_amount_cents, "
            "(SELECT COALESCE(SUM(amount_cents), 0) FROM goal_contributions WHERE goal_id = g.id) AS saved "
            "FROM savings_goals g WHERE g.id = ? AND g.user_id = ?",
            goal_id, user_id);
        if (rows.empty())
            return;
        const auto name = rows[0]["name"].as<std::string>();
        const auto target = rows[0]["target_amount_cents"].as<std::int64_t>();
        const auto saved = rows[0]["saved"].as<std::int64_t>();

        const auto hundred_key = key(user_id, goal_id, target, 100);
        if (saved >= target)
        {
            insert(client, user_id, name, 100, hundred_key);
            return;
        }
        // saved / target >= 80%, in 128-bit so the multiplication cannot overflow.
        if (static_cast<__int128>(saved) * 5 >= static_cast<__int128>(target) * 4 && !exists(client, hundred_key))
            insert(client, user_id, name, 80, key(user_id, goal_id, target, 80));
    }

} // namespace moneymate
