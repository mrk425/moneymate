#pragma once

#include "moneymate/Validation.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace moneymate {

struct SavingsGoalRecord {
    std::int64_t id;
    std::string name;
    std::int64_t target_amount_cents;
    std::string target_date;
    std::string created_at;
    std::int64_t saved_cents;         // sum of the goal's contributions
    std::int64_t contribution_count;
};

// Every method is scoped by user_id, so one user's goals are invisible to everyone else.
class SavingsGoalRepository {
  public:
    SavingsGoalRecord create(std::int64_t user_id, const SavingsGoalInput& input) const;
    // Soonest target date first, then oldest first.
    std::vector<SavingsGoalRecord> listForUser(std::int64_t user_id) const;
    // Empty when the goal does not exist or belongs to another user.
    std::optional<SavingsGoalRecord> find(std::int64_t user_id, std::int64_t goal_id) const;
    // Also re-checks the goal alerts, since a new target can change the progress.
    std::optional<SavingsGoalRecord> update(std::int64_t user_id,
                                            std::int64_t goal_id,
                                            const SavingsGoalInput& input) const;
    // False when the goal does not exist or belongs to another user. Its contributions go with it.
    bool remove(std::int64_t user_id, std::int64_t goal_id) const;
};

}  // namespace moneymate
