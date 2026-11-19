#include "moneymate/BudgetAlertService.h"

#include "moneymate/DashboardService.h"

#include <json/json.h>

#include <sstream>

namespace moneymate {
namespace {

bool alertsEnabled(const drogon::orm::DbClientPtr& client, std::int64_t user_id) {
    const auto rows = client->execSqlSync("SELECT preferences FROM users WHERE id = ?", user_id);
    if (rows.empty()) return false;
    Json::Value preferences;
    Json::CharReaderBuilder builder;
    std::string errors;
    std::istringstream stream(rows[0]["preferences"].as<std::string>());
    if (!Json::parseFromStream(builder, stream, &preferences, &errors) || !preferences.isObject()) {
        return true;
    }
    return !preferences.isMember("budget_alerts") || preferences["budget_alerts"].asBool();
}

std::string key(std::int64_t user_id,
                std::int64_t budget_id,
                const std::string& category,
                const std::string& month,
                int threshold) {
    return "budget:" + std::to_string(user_id) + ":" + std::to_string(budget_id) + ":" +
           category + ":" + month + ":" + std::to_string(threshold);
}

bool exists(const drogon::orm::DbClientPtr& client, const std::string& dedupe_key) {
    return !client->execSqlSync("SELECT 1 FROM notifications WHERE dedupe_key = ?", dedupe_key).empty();
}

void insert(const drogon::orm::DbClientPtr& client,
            std::int64_t user_id,
            const std::string& category,
            int threshold,
            const std::string& dedupe_key) {
    const auto type = threshold == 100 ? "budget_100_percent" : "budget_80_percent";
    const auto message = "Your " + category + " spending has reached " +
                         std::to_string(threshold) + "% of its monthly budget.";
    client->execSqlSync(
        "INSERT INTO notifications(user_id, type, message, created_at, dedupe_key) "
        "VALUES (?, ?, ?, strftime('%Y-%m-%dT%H:%M:%SZ', 'now'), ?) "
        "ON CONFLICT(dedupe_key) DO NOTHING",
        user_id, type, message, dedupe_key);
}

}  // namespace

void BudgetAlertService::evaluateCurrentMonth(const drogon::orm::DbClientPtr& client,
                                              std::int64_t user_id,
                                              std::int64_t budget_id,
                                              const std::string& category) const {
    if (!alertsEnabled(client, user_id)) return;
    const auto planned = client->execSqlSync(
        "SELECT c.planned_amount_cents FROM budget_categories c "
        "JOIN budgets b ON b.id = c.budget_id "
        "WHERE c.budget_id = ? AND c.category = ? AND b.user_id = ?",
        budget_id, category, user_id);
    if (planned.empty()) return;
    const auto month = currentUtcMonth();
    const auto spent_rows = client->execSqlSync(
        "SELECT COALESCE(SUM(amount_cents), 0) AS total FROM user_expenses "
        "WHERE user_id = ? AND budget_id = ? AND category = ? AND type = 'expense' "
        "AND substr(date, 1, 7) = ?",
        user_id, budget_id, category, month);
    const auto spent = spent_rows[0]["total"].as<std::int64_t>();
    const auto limit = planned[0]["planned_amount_cents"].as<std::int64_t>();
    const auto hundred_key = key(user_id, budget_id, category, month, 100);
    const auto eighty_key = key(user_id, budget_id, category, month, 80);
    if (spent >= limit) {
        insert(client, user_id, category, 100, hundred_key);
        return;
    }
    const auto eighty_limit = (limit / 5) * 4 + ((limit % 5) * 4 + 4) / 5;
    if (spent >= eighty_limit && !exists(client, hundred_key)) {
        insert(client, user_id, category, 80, eighty_key);
    }
}

}  // namespace moneymate
