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
};

// Every method is scoped by user_id, so one user's goals are invisible to everyone else.
class SavingsGoalRepository {
  public:
    SavingsGoalRecord create(std::int64_t user_id, const SavingsGoalInput& input) const;
    // Soonest target date first, then oldest first.
    std::vector<SavingsGoalRecord> listForUser(std::int64_t user_id) const;
    // Empty when the goal does not exist or belongs to another user.
    std::optional<SavingsGoalRecord> find(std::int64_t user_id, std::int64_t goal_id) const;
    std::optional<SavingsGoalRecord> update(std::int64_t user_id,
                                            std::int64_t goal_id,
                                            const SavingsGoalInput& input) const;
    // False when the goal does not exist or belongs to another user.
    bool remove(std::int64_t user_id, std::int64_t goal_id) const;
};

}  // namespace moneymate
