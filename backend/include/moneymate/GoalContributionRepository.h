#pragma once

#include "moneymate/Validation.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace moneymate {

struct GoalContributionRecord {
    std::int64_t id;
    std::int64_t goal_id;
    std::int64_t amount_cents;
    std::string date;
    std::optional<std::string> note;
    std::string created_at;
};

// Every method checks that the goal belongs to user_id, so nobody can touch another user's goals.
class GoalContributionRepository {
  public:
    // Adds the contribution and sends any goal alert in one transaction.
    // Empty when the goal does not exist or belongs to another user.
    std::optional<GoalContributionRecord> create(std::int64_t user_id,
                                                 std::int64_t goal_id,
                                                 const GoalContributionInput& input) const;
    // Newest date first. Empty when the goal does not exist or belongs to another user.
    std::optional<std::vector<GoalContributionRecord>> listForGoal(std::int64_t user_id,
                                                                   std::int64_t goal_id) const;
    // False when there is no such contribution on this user's goal.
    bool remove(std::int64_t user_id, std::int64_t goal_id, std::int64_t contribution_id) const;
};

}  // namespace moneymate
