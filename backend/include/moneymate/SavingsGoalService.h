#pragma once

#include "moneymate/RecurringExpenseService.h"
#include "moneymate/SavingsGoalRepository.h"
#include "moneymate/Validation.h"

#include <json/json.h>

#include <cstdint>
#include <string>

namespace moneymate {

// Whole days from `from` to `to` (both YYYY-MM-DD); negative when `to` is earlier.
std::int64_t daysBetween(const std::string& from, const std::string& to);

// A goal with its progress fields, as of `today`. See docs/savings-goals-api.md.
Json::Value savingsGoalJson(const SavingsGoalRecord& record, const std::string& today);

class SavingsGoalService {
  public:
    // `today` (UTC, YYYY-MM-DD) is injectable so tests can fix the date.
    explicit SavingsGoalService(std::string today = currentUtcDate());

    // Throws 422 target_date_in_past when the target date is before today.
    Json::Value create(std::int64_t requester_user_id, const SavingsGoalInput& input) const;
    // Soonest target date first. Not paginated: a student has a handful of goals.
    Json::Value list(std::int64_t requester_user_id) const;
    Json::Value get(std::int64_t requester_user_id, std::int64_t goal_id) const;
    // Any real target date is allowed, so an old goal can still be edited.
    Json::Value update(std::int64_t requester_user_id, std::int64_t goal_id, const SavingsGoalInput& input) const;
    void remove(std::int64_t requester_user_id, std::int64_t goal_id) const;

  private:
    std::string today_;
};

}  // namespace moneymate
