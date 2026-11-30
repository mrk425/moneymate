#include "moneymate/BudgetAlertService.h"

#include "moneymate/CategoryService.h"
#include "moneymate/Validation.h"

#include "moneymate/BudgetPeriod.h"
#include "moneymate/DashboardService.h"
#include "moneymate/UserPreferences.h"

#include <json/json.h>

#include <optional>
#include <limits>
#include <sstream>

namespace moneymate {
namespace {

bool alertsEnabled(const drogon::orm::DbClientPtr& client, std::int64_t user_id) {
    if (client->execSqlSync("SELECT 1 FROM users WHERE id = ?", user_id).empty()) return false;
    return preferenceFlag(loadPreferences(client, user_id), "budget_alerts", true);
}

// The current week, or the current budget month (which starts on the user's chosen day).
BudgetPeriod currentPeriod(const drogon::orm::DbClientPtr& client, std::int64_t user_id,
                           const std::string& frequency) {
    if (frequency == "weekly") return currentWeek();
    return budgetMonthForDate(currentBudgetUtcDate(), monthStartDay(client, user_id));
}

// Alert keys name the period. A monthly key keeps the "YYYY-MM" form it has always had (the
// budget month's starting month), so existing alerts are never sent again.
std::string periodKey(const BudgetPeriod& period, const std::string& frequency) {
    return frequency == "weekly" ? period.start : period.start.substr(0, 7);
}

bool isCurrent(const drogon::orm::DbClientPtr& client, std::int64_t user_id,
               const std::string& date, const std::string& frequency) {
    const auto period = currentPeriod(client, user_id, frequency);
    return date.substr(0, 10) >= period.start && date.substr(0, 10) < period.next_start;
}

std::int64_t spent(const drogon::orm::DbClientPtr& client,
                   std::int64_t user_id,
                   const BudgetPeriod& period,
                   std::optional<std::int64_t> budget_id = std::nullopt,
                   const std::string& category = "") {
    const std::string link = budget_id
        ? " AND (budget_id = ? OR source_group_expense_id IS NOT NULL OR "
          "source_recurring_expense_id IS NOT NULL) AND category = ?" : "";
    const std::string sql = "SELECT COALESCE(SUM(amount_cents), 0) AS total FROM user_expenses "
                            "WHERE user_id = ? AND type = 'expense'" + link +
                            " AND substr(date, 1, 10) >= ? AND substr(date, 1, 10) < ?";
    if (budget_id)
        return client->execSqlSync(sql, user_id, *budget_id, category, period.start,
                                   period.next_start)[0]["total"].as<std::int64_t>();
    return client->execSqlSync(sql, user_id, period.start,
                               period.next_start)[0]["total"].as<std::int64_t>();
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
    const auto period = currentPeriod(client, user_id, frequency);
    // Preserve existing monthly keys so a migration cannot recreate an old alert.
    const auto key = "budget:" + std::to_string(user_id) + ":" +
                     std::to_string(budget_id) + ":" + category + ":" +
                     (frequency == "weekly" ? "weekly:" : "") + periodKey(period, frequency);
    evaluateThresholds(client, user_id, limit,
                       spent(client, user_id, period, budget_id, category),
                       isCustomCategoryKey(category) ? CategoryService::label(client, user_id, category) : category,
                       frequency, key);
}

void BudgetAlertService::evaluateForExpense(const drogon::orm::DbClientPtr& client,
                                            std::int64_t user_id,
                                            std::int64_t budget_id,
                                            const std::string& category,
                                            const std::string& date) const {
    const auto rows = client->execSqlSync(
        "SELECT frequency FROM budgets WHERE id = ? AND user_id = ?", budget_id, user_id);
    if (!rows.empty() && isCurrent(client, user_id, date, rows[0]["frequency"].as<std::string>()))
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
    const auto period = currentPeriod(client, user_id, frequency);
    const auto key = "budget:overall:" + std::to_string(user_id) + ":" + frequency +
                     ":" + periodKey(period, frequency);
    evaluateThresholds(client, user_id, limit, spent(client, user_id, period),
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
        if (isCurrent(client, user_id, date, budget["frequency"].as<std::string>()))
            evaluateCurrentPeriod(client, user_id, budget["id"].as<std::int64_t>(), category);
    }
    if (isCurrent(client, user_id, date, "monthly")) evaluateOverall(client, user_id, "monthly");
    if (isCurrent(client, user_id, date, "weekly")) evaluateOverall(client, user_id, "weekly");
}

void BudgetAlertService::evaluateRecurringExpense(const drogon::orm::DbClientPtr& client,
                                                  std::int64_t user_id,
                                                  const std::string& category,
                                                  const std::string& date) const {
    evaluateGroupShare(client, user_id, category, date);
}

}  // namespace moneymate
