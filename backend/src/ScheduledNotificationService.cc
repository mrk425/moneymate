/*
This file writes the notifications that come from the calendar rather than from a request: the
weekly spending summary and reminders before recurring bills are due. Both are switched on and off
by the user's preferences ("weekly_summary", off by default; "bill_reminders", on by default) and
both are deduplicated, so main.cc can run them every minute.
*/

#include "moneymate/ScheduledNotificationService.h"

#include "moneymate/BudgetPeriod.h"
#include "moneymate/Database.h"
#include "moneymate/RecurringExpenseService.h"
#include "moneymate/UserPreferences.h"

#include <cctype>
#include <sstream>
#include <utility>

namespace moneymate {
namespace {

Json::Value parsePreferences(const std::string& text) {
    Json::Value parsed;
    Json::CharReaderBuilder builder;
    std::string errors;
    std::istringstream stream(text);
    if (Json::parseFromStream(builder, stream, &parsed, &errors) && parsed.isObject()) return parsed;
    return Json::Value(Json::objectValue);
}

// "Nov 16".
std::string shortDate(const std::string& date) {
    static const char* const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                         "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    return std::string(months[std::stoi(date.substr(5, 2)) - 1]) + " " +
           std::to_string(std::stoi(date.substr(8, 2)));
}

// "dining" -> "Dining".
std::string categoryTitle(std::string category) {
    if (!category.empty())
        category[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(category[0])));
    return category;
}

bool exists(const drogon::orm::DbClientPtr& client, const std::string& dedupe_key) {
    return !client->execSqlSync("SELECT 1 FROM notifications WHERE dedupe_key = ?", dedupe_key).empty();
}

void insert(const drogon::orm::DbClientPtr& client, std::int64_t user_id, const std::string& type,
            const std::string& message, const std::string& dedupe_key) {
    client->execSqlSync(
        "INSERT INTO notifications(user_id, type, message, created_at, dedupe_key) "
        "VALUES (?, ?, ?, strftime('%Y-%m-%dT%H:%M:%SZ', 'now'), ?) "
        "ON CONFLICT(dedupe_key) DO NOTHING",
        user_id, type, message, dedupe_key);
}

struct WeekTotals {
    std::int64_t spent = 0;
    std::int64_t expense_count = 0;
    std::int64_t earned = 0;
    std::int64_t income_count = 0;
};

// Every entry in the user's ledger counts: their own, recurring, group shares and settlements,
// the same as the dashboard's spending.
WeekTotals totals(const drogon::orm::DbClientPtr& client, std::int64_t user_id,
                  const std::string& start, const std::string& next_start) {
    const auto rows = client->execSqlSync(
        "SELECT type, COALESCE(SUM(amount_cents), 0) AS total, COUNT(*) AS entries "
        "FROM user_expenses WHERE user_id = ? AND substr(date, 1, 10) >= ? "
        "AND substr(date, 1, 10) < ? GROUP BY type",
        user_id, start, next_start);
    WeekTotals result;
    for (const auto& row : rows) {
        const auto total = row["total"].as<std::int64_t>();
        const auto entries = row["entries"].as<std::int64_t>();
        if (row["type"].as<std::string>() == "income") {
            result.earned = total;
            result.income_count = entries;
        } else {
            result.spent = total;
            result.expense_count = entries;
        }
    }
    return result;
}

}  // namespace

ScheduledNotificationService::ScheduledNotificationService(std::string today)
    : today_(today.empty() ? currentUtcDate() : std::move(today)) {}

void ScheduledNotificationService::run() const {
    postBillReminders();
    postWeeklySummaries();
}

std::string ScheduledNotificationService::weeklySummaryMessage(std::int64_t user_id,
                                                               const std::string& week_start,
                                                               const std::string& currency) const {
    const auto client = Database::instance().client();
    const auto week = weekForDate(week_start);
    const auto current = totals(client, user_id, week.start, week.next_start);
    if (current.expense_count == 0 && current.income_count == 0) return "";

    std::string message = "Your week of " + shortDate(week.start) + " – " + shortDate(week.end) + ": ";
    if (current.expense_count == 0) {
        message += "no spending recorded";
    } else {
        message += "you spent " + formatMoney(current.spent, currency) + " across " +
                   std::to_string(current.expense_count) +
                   (current.expense_count == 1 ? " expense" : " expenses");
    }
    if (current.income_count > 0) message += " and earned " + formatMoney(current.earned, currency);
    message += ".";

    if (current.expense_count > 0) {
        const auto top = client->execSqlSync(
            "SELECT category, SUM(amount_cents) AS total FROM user_expenses "
            "WHERE user_id = ? AND type = 'expense' AND substr(date, 1, 10) >= ? "
            "AND substr(date, 1, 10) < ? GROUP BY category ORDER BY total DESC, category LIMIT 1",
            user_id, week.start, week.next_start);
        if (!top.empty())
            message += " Most went to " + categoryTitle(top[0]["category"].as<std::string>()) + " (" +
                       formatMoney(top[0]["total"].as<std::int64_t>(), currency) + ").";
    }

    const auto previous = totals(client, user_id, addDays(week.start, -7), week.start);
    const auto change = current.spent - previous.spent;
    if (change > 0)
        message += " That's " + formatMoney(change, currency) + " more than the week before.";
    else if (change < 0)
        message += " That's " + formatMoney(-change, currency) + " less than the week before.";
    else if (current.spent > 0)
        message += " That's the same as the week before.";
    return message;
}

void ScheduledNotificationService::postWeeklySummaries() const {
    const auto client = Database::instance().client();
    // The week that ended most recently: last Monday to last Sunday.
    const auto week_start = addDays(weekForDate(today_).start, -7);
    const auto users = client->execSqlSync("SELECT id, preferences FROM users ORDER BY id");
    for (const auto& user : users) {
        const auto preferences = parsePreferences(user["preferences"].as<std::string>());
        if (!preferenceFlag(preferences, "weekly_summary", false)) continue;
        const auto user_id = user["id"].as<std::int64_t>();
        const auto key = "weekly_summary:" + std::to_string(user_id) + ":" + week_start;
        if (exists(client, key)) continue;
        const auto message = weeklySummaryMessage(user_id, week_start, currencyCode(preferences));
        if (!message.empty()) insert(client, user_id, "weekly_summary", message, key);
    }
}

void ScheduledNotificationService::postBillReminders() const {
    const auto client = Database::instance().client();
    const auto tomorrow = addDays(today_, 1);
    const auto last_day = addDays(today_, kBillReminderDays);
    const auto bills = client->execSqlSync(
        "SELECT r.id, r.user_id, r.title, r.amount_cents, r.frequency, r.start_date, "
        "r.processed_through, u.preferences FROM recurring_expenses r "
        "JOIN users u ON u.id = r.user_id ORDER BY r.id");
    for (const auto& bill : bills) {
        const auto preferences = parsePreferences(bill["preferences"].as<std::string>());
        if (!preferenceFlag(preferences, "bill_reminders", true)) continue;

        // The next occurrence that hasn't been posted yet and isn't today (today's has posted).
        auto from = tomorrow;
        if (!bill["processed_through"].isNull()) {
            const auto after_processed = addDays(bill["processed_through"].as<std::string>(), 1);
            if (after_processed > from) from = after_processed;
        }
        const auto due = nextDueDate(bill["start_date"].as<std::string>(),
                                     bill["frequency"].as<std::string>(), from);
        if (due > last_day) continue;

        const auto recurring_id = bill["id"].as<std::int64_t>();
        // Recurring ids are never reused (migration 012), so the key is unique to this bill.
        const auto key = "bill:" + std::to_string(recurring_id) + ":" + due;
        if (exists(client, key)) continue;
        int days = 1;
        while (addDays(today_, days) != due) ++days;
        const auto when = days == 1 ? std::string("tomorrow") : "in " + std::to_string(days) + " days";
        const auto message = "Your " + bill["title"].as<std::string>() + " payment of " +
                             formatMoney(bill["amount_cents"].as<std::int64_t>(), currencyCode(preferences)) +
                             " is due " + when + " (" + shortDate(due) + ").";
        insert(client, bill["user_id"].as<std::int64_t>(), "bill_reminder", message, key);
    }
}

}  // namespace moneymate
