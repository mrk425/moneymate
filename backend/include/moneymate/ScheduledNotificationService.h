#pragma once

#include <json/json.h>

#include <cstdint>
#include <string>

namespace moneymate {

// Notifications written on a schedule rather than in response to a request. main.cc runs this
// every minute; each notification has a dedupe key, so running it again never repeats one.
//
// weekly_summary (preference "weekly_summary", default off): once a week, from Monday (UTC), a
// recap of the previous Monday-to-Sunday week. Skipped for a week with no entries at all.
//
// bill_reminder (preference "bill_reminders", default on): one reminder for each upcoming
// occurrence of a recurring expense, sent when it is due within the next three days.
class ScheduledNotificationService {
  public:
    static constexpr int kBillReminderDays = 3;

    // `today` is the UTC date "YYYY-MM-DD"; tests pass a fixed one.
    explicit ScheduledNotificationService(std::string today = "");

    void run() const;
    void postWeeklySummaries() const;
    void postBillReminders() const;

    // The weekly summary text for one user and week (Monday "YYYY-MM-DD"), or "" if the week
    // has no entries. Exposed for tests.
    std::string weeklySummaryMessage(std::int64_t user_id, const std::string& week_start,
                                     const std::string& currency) const;

  private:
    std::string today_;
};

}  // namespace moneymate
