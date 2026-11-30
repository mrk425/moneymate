// Weekly summaries and bill reminders (ScheduledNotificationService), run against fixed dates.

#include "moneymate/Database.h"
#include "moneymate/NotificationService.h"
#include "moneymate/ScheduledNotificationService.h"

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include <unistd.h>

namespace {
void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void insertUser(std::int64_t id, const std::string& preferences) {
    moneymate::Database::instance().client()->execSqlSync(
        "INSERT INTO users(id,name,email,username,password_hash,preferences,created_at) "
        "VALUES(?,'User',?,?, 'unused',?,strftime('%Y-%m-%dT%H:%M:%SZ','now'))",
        id, "scheduled" + std::to_string(id) + "@example.com", "scheduled_" + std::to_string(id),
        preferences);
}

void entry(std::int64_t user_id, const std::string& category, std::int64_t cents,
           const std::string& date, const std::string& type = "expense") {
    moneymate::Database::instance().client()->execSqlSync(
        "INSERT INTO user_expenses(user_id,title,category,amount_cents,date,type,created_at) "
        "VALUES(?,'Entry',?,?,?,?,strftime('%Y-%m-%dT%H:%M:%SZ','now'))",
        user_id, category, cents, date, type);
}

void bill(std::int64_t user_id, const std::string& title, const std::string& frequency,
          const std::string& start, const std::string& processed_through, std::int64_t cents = 5500) {
    moneymate::Database::instance().client()->execSqlSync(
        "INSERT INTO recurring_expenses(user_id,title,category,amount_cents,frequency,start_date,"
        "created_at,processed_through) VALUES(?,?,'utilities',?,?,?,"
        "strftime('%Y-%m-%dT%H:%M:%SZ','now'),?)",
        user_id, title, cents, frequency, start, processed_through);
}

std::vector<std::string> messages(std::int64_t user_id, const std::string& type) {
    std::vector<std::string> found;
    // Keep the list alive: looping over list(...)["items"] directly would read a destroyed value.
    const auto list = moneymate::NotificationService().list(user_id, 1, 50);
    for (const auto& item : list["items"])
        if (item["type"].asString() == type) found.push_back(item["message"].asString());
    return found;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-scheduled-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    try {
        moneymate::Database::instance().initialize(directory / "test.sqlite3", argv[1]);
        // Wednesday 2026-11-25: the last full week is Mon Nov 16 - Sun Nov 22.
        const moneymate::ScheduledNotificationService wednesday("2026-11-25");

        insertUser(1, R"({"weekly_summary":true,"currency":"CAD"})");
        entry(1, "dining", 2000, "2026-11-16");
        entry(1, "groceries", 3550, "2026-11-18");
        entry(1, "dining", 1000, "2026-11-22");
        entry(1, "salary", 50000, "2026-11-20", "income");
        entry(1, "dining", 1000, "2026-11-10");  // the week before
        entry(1, "dining", 9999, "2026-11-23");  // this week, not in the summary
        insertUser(2, R"({"currency":"USD"})");    // summaries are off by default
        entry(2, "dining", 2000, "2026-11-17");
        insertUser(3, R"({"weekly_summary":true})");  // nothing to summarise
        insertUser(4, R"({"weekly_summary":true})");  // spent less than the week before
        entry(4, "transport", 500, "2026-11-19");
        entry(4, "transport", 1500, "2026-11-12");
        insertUser(7, R"({"weekly_summary":true})");  // income only
        entry(7, "salary", 1234, "2026-11-21", "income");

        wednesday.run();
        wednesday.run();
        auto summary = messages(1, "weekly_summary");
        require(summary.size() == 1, "expected exactly one weekly summary");
        require(summary[0] ==
                    "Your week of Nov 16 – Nov 22: you spent CA$65.50 across 3 expenses and earned "
                    "CA$500.00. Most went to Groceries (CA$35.50). That's CA$55.50 more than the week before.",
                "summary text is wrong: " + summary[0]);
        require(messages(2, "weekly_summary").empty(), "summary sent while the setting is off");
        require(messages(3, "weekly_summary").empty(), "summary sent for an empty week");
        summary = messages(4, "weekly_summary");
        require(summary.size() == 1 &&
                    summary[0] == "Your week of Nov 16 – Nov 22: you spent $5.00 across 1 expense. Most went "
                                  "to Transport ($5.00). That's $10.00 less than the week before.",
                "less-than summary is wrong");
        summary = messages(7, "weekly_summary");
        require(summary.size() == 1 &&
                    summary[0] == "Your week of Nov 16 – Nov 22: no spending recorded and earned $12.34.",
                "income-only summary is wrong");

        // The next Monday sends the next week's summary, once.
        moneymate::ScheduledNotificationService("2026-11-30").run();
        moneymate::ScheduledNotificationService("2026-12-01").run();
        summary = messages(1, "weekly_summary");
        require(summary.size() == 2 && summary[0].rfind("Your week of Nov 23 – Nov 29: you spent CA$99.99", 0) == 0,
                "next week's summary missing");

        // Bill reminders: on by default, for occurrences due in the next three days.
        insertUser(5, "{}");
        bill(5, "Phone", "monthly", "2026-11-27", "2026-11-24");
        bill(5, "Gym", "weekly", "2026-11-26", "2026-11-24", 1500);
        bill(5, "Rent", "monthly", "2026-12-01", "2026-11-24");    // 6 days away
        bill(5, "Netflix", "monthly", "2026-10-25", "2026-11-25");  // due today, already posted
        insertUser(6, R"({"bill_reminders":false})");
        bill(6, "Phone", "monthly", "2026-11-26", "2026-11-24");

        wednesday.run();
        wednesday.run();
        auto reminders = messages(5, "bill_reminder");
        require(reminders.size() == 2, "expected two bill reminders, got " + std::to_string(reminders.size()));
        bool phone = false;
        bool gym = false;
        for (const auto& message : reminders) {
            phone = phone || message == "Your Phone payment of $55.00 is due in 2 days (Nov 27).";
            gym = gym || message == "Your Gym payment of $15.00 is due tomorrow (Nov 26).";
        }
        require(phone && gym, "bill reminder text is wrong");
        require(messages(6, "bill_reminder").empty(), "reminder sent while the setting is off");

        // A day later nothing repeats; Rent is still too far away.
        moneymate::ScheduledNotificationService("2026-11-26").run();
        require(messages(5, "bill_reminder").size() == 2, "reminders repeated");
        // Three days before Rent's first due date it is reminded about.
        moneymate::ScheduledNotificationService("2026-11-28").run();
        reminders = messages(5, "bill_reminder");
        require(reminders.size() == 3 && reminders[0] == "Your Rent payment of $55.00 is due in 3 days (Dec 1).",
                "rent reminder missing");

        std::cout << "scheduled notification tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        std::filesystem::remove_all(directory);
        return 1;
    }
    std::filesystem::remove_all(directory);
    return 0;
}
