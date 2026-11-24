#pragma once

#include "moneymate/RecurringExpenseService.h"
#include "moneymate/Validation.h"

#include <json/json.h>

#include <cstdint>
#include <string>

namespace moneymate {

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
