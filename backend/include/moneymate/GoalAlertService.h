#pragma once

#include <drogon/orm/DbClient.h>

#include <cstdint>

namespace moneymate {

// Sends "80% of your goal" and "goal reached" notifications, each at most once per goal and
// target amount. See docs/goal-contributions-api.md.
class GoalAlertService {
  public:
    // Call inside the same transaction as the change (a new contribution or an edited target).
    void evaluate(const drogon::orm::DbClientPtr& client, std::int64_t user_id, std::int64_t goal_id) const;
};

}  // namespace moneymate
