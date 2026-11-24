#include "moneymate/BudgetAlertService.h"

#include "moneymate/BudgetPeriod.h"
#include "moneymate/DashboardService.h"

#include <json/json.h>

#include <optional>
#include <limits>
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
    if (!Json::parseFromStream(builder, stream, &preferences, &errors) || !preferences.isObject())
        return true;
    return !preferences.isMember("budget_alerts") || preferences["budget_alerts"].asBool();
}

std::string periodKey(const std::string& frequency) {
    return frequency == "weekly" ? currentWeek().start : currentUtcMonth();
}

bool isCurrent(const std::string& date, const std::string& frequency) {
    if (frequency == "monthly") return date.substr(0, 7) == currentUtcMonth();
    const auto week = currentWeek();
    return date.substr(0, 10) >= week.start && date.substr(0, 10) < week.next_start;
}

std::int64_t spent(const drogon::orm::DbClientPtr& client,
                   std::int64_t user_id,
                   const std::string& frequency,
                   std::optional<std::int64_t> budget_id = std::nullopt,
                   const std::string& category = "") {
    const std::string link = budget_id
        ? " AND (budget_id = ? OR source_group_expense_id IS NOT NULL OR "
          "source_recurring_expense_id IS NOT NULL) AND category = ?" : "";
    const std::string sql = "SELECT COALESCE(SUM(amount_cents), 0) AS total FROM user_expenses "
                            "WHERE user_id = ? AND type = 'expense'" + link +
                            (frequency == "weekly"
                                 ? " AND substr(date, 1, 10) >= ? AND substr(date, 1, 10) < ?"
                                 : " AND substr(date, 1, 7) = ?");
    if (frequency == "weekly") {
        const auto week = currentWeek();
        if (budget_id)
            return client->execSqlSync(sql, user_id, *budget_id, category, week.start,
                                       week.next_start)[0]["total"].as<std::int64_t>();
        return client->execSqlSync(sql, user_id, week.start,
                                   week.next_start)[0]["total"].as<std::int64_t>();
    }
    const auto month = currentUtcMonth();
    if (budget_id)
        return client->execSqlSync(sql, user_id, *budget_id, category,
                                   month)[0]["total"].as<std::int64_t>();
    return client->execSqlSync(sql, user_id, month)[0]["total"].as<std::int64_t>();
}

bool exists(const drogon::orm::DbClientPtr& client, const std::string& dedupe_key) {
    return !client->execSqlSync("SELECT 1 FROM notifications WHERE dedupe_key = ?", dedupe_key).empty();
}

void insert(const drogon::orm::DbClientPtr& client,
            std::int64_t user_id,
            const std::string& subject,
            const std::string& frequency,
            int threshold,
            const std::string& dedupe_key) {
    const auto type = threshold == 100 ? "budget_100_percent" : "budget_80_percent";
    const auto message = "Your " + subject + " spending has reached " +
                         std::to_string(threshold) + "% of its " + frequency + " budget.";
    client->execSqlSync(
        "INSERT INTO notifications(user_id, type, message, created_at, dedupe_key) "
        "VALUES (?, ?, ?, strftime('%Y-%m-%dT%H:%M:%SZ', 'now'), ?) "
        "ON CONFLICT(dedupe_key) DO NOTHING",
        user_id, type, message, dedupe_key);
}

void evaluateThresholds(const drogon::orm::DbClientPtr& client,
                        std::int64_t user_id,
                        std::int64_t limit,
                        std::int64_t actual,
                        const std::string& subject,
                        const std::string& frequency,
                        const std::string& key_prefix) {
    const auto hundred_key = key_prefix + ":100";
    if (actual >= limit) {
        insert(client, user_id, subject, frequency, 100, hundred_key);
        return;
    }
    const auto eighty_limit = (limit / 5) * 4 + ((limit % 5) * 4 + 4) / 5;
    if (actual >= eighty_limit && !exists(client, hundred_key))
        insert(client, user_id, subject, frequency, 80, key_prefix + ":80");
}

}  // namespace

void BudgetAlertService::evaluateCurrentPeriod(const drogon::orm::DbClientPtr& client,
                                               std::int64_t user_id,
                                               std::int64_t budget_id,
                                               const std::string& category) const {
    if (!alertsEnabled(client, user_id)) return;
    const auto planned = client->execSqlSync(
        "SELECT c.planned_amount_cents, b.frequency FROM budget_categories c "
        "JOIN budgets b ON b.id = c.budget_id "
        "WHERE c.budget_id = ? AND c.category = ? AND b.user_id = ?",
        budget_id, category, user_id);
    if (planned.empty()) return;
    const auto frequency = planned[0]["frequency"].as<std::string>();
    const auto limit = planned[0]["planned_amount_cents"].as<std::int64_t>();
    // Preserve existing monthly keys so a migration cannot recreate an old alert.
    const auto key = "budget:" + std::to_string(user_id) + ":" +
                     std::to_string(budget_id) + ":" + category + ":" +
                     (frequency == "weekly" ? "weekly:" : "") + periodKey(frequency);
    evaluateThresholds(client, user_id, limit,
                       spent(client, user_id, frequency, budget_id, category), category,
                       frequency, key);
}

void BudgetAlertService::evaluateForExpense(const drogon::orm::DbClientPtr& client,
                                            std::int64_t user_id,
                                            std::int64_t budget_id,
                                            const std::string& category,
                                            const std::string& date) const {
    const auto rows = client->execSqlSync(
        "SELECT frequency FROM budgets WHERE id = ? AND user_id = ?", budget_id, user_id);
    if (!rows.empty() && isCurrent(date, rows[0]["frequency"].as<std::string>()))
        evaluateCurrentPeriod(client, user_id, budget_id, category);
}

void BudgetAlertService::evaluateOverall(const drogon::orm::DbClientPtr& client,
                                         std::int64_t user_id,
                                         const std::string& frequency) const {
    if (!alertsEnabled(client, user_id)) return;
    const auto planned = client->execSqlSync(
        "SELECT c.planned_amount_cents FROM budget_categories c "
        "JOIN budgets b ON b.id = c.budget_id WHERE b.user_id = ? AND b.frequency = ?",
        user_id, frequency);
    if (planned.empty()) return;
    std::int64_t limit = 0;
    for (const auto& row : planned) {
        const auto amount = row["planned_amount_cents"].as<std::int64_t>();
        if (amount > std::numeric_limits<std::int64_t>::max() - limit) {
            limit = std::numeric_limits<std::int64_t>::max();
            break;
        }
        limit += amount;
    }
    const auto key = "budget:overall:" + std::to_string(user_id) + ":" + frequency +
                     ":" + periodKey(frequency);
    evaluateThresholds(client, user_id, limit, spent(client, user_id, frequency),
                       "overall", frequency, key);
}

void BudgetAlertService::evaluateGroupShare(const drogon::orm::DbClientPtr& client,
                                            std::int64_t user_id,
                                            const std::string& category,
                                            const std::string& date) const {
    const auto budgets = client->execSqlSync(
        "SELECT b.id, b.frequency FROM budgets b "
        "JOIN budget_categories c ON c.budget_id = b.id "
        "WHERE b.user_id = ? AND c.category = ?",
        user_id, category);
    for (const auto& budget : budgets) {
        if (isCurrent(date, budget["frequency"].as<std::string>()))
            evaluateCurrentPeriod(client, user_id, budget["id"].as<std::int64_t>(), category);
    }
    if (isCurrent(date, "monthly")) evaluateOverall(client, user_id, "monthly");
    if (isCurrent(date, "weekly")) evaluateOverall(client, user_id, "weekly");
}

void BudgetAlertService::evaluateRecurringExpense(const drogon::orm::DbClientPtr& client,
                                                  std::int64_t user_id,
                                                  const std::string& category,
                                                  const std::string& date) const {
    evaluateGroupShare(client, user_id, category, date);
}

}  // namespace moneymate
