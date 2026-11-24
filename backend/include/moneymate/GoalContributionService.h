#pragma once

#include "moneymate/RecurringExpenseService.h"
#include "moneymate/Validation.h"

#include <json/json.h>

#include <cstdint>
#include <string>

namespace moneymate {

class GoalContributionService {
  public:
    // `today` (UTC, YYYY-MM-DD) is injectable so tests can fix the date.
    explicit GoalContributionService(std::string today = currentUtcDate());

    // Returns { "contribution": ..., "goal": ... } so the app can show the new progress at once.
    // Throws 404 goal_not_found, or 422 contribution_date_in_future when the date is after today.
    Json::Value add(std::int64_t requester_user_id, std::int64_t goal_id, const GoalContributionInput& input) const;
    // Newest date first. Not paginated.
    Json::Value list(std::int64_t requester_user_id, std::int64_t goal_id) const;
    // Throws 404 goal_not_found or contribution_not_found.
    void remove(std::int64_t requester_user_id, std::int64_t goal_id, std::int64_t contribution_id) const;

  private:
    std::string today_;
};

}  // namespace moneymate
