#pragma once

#include "moneymate/Validation.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace moneymate {

struct RecurringExpenseRecord {
    std::int64_t id;
    std::string title;
    std::string category;
    std::int64_t amount_cents;
    std::string frequency;
    std::string start_date;
    std::string created_at;
    std::string processed_through;
};

// Every method is scoped by user_id, so one user's recurring expenses are invisible to everyone else.
class RecurringExpenseRepository {
  public:
    RecurringExpenseRecord create(std::int64_t user_id, const RecurringExpenseInput& input,
                                  const std::string& processed_through) const;
    std::vector<RecurringExpenseRecord> listForUser(std::int64_t user_id) const;
    // Empty when the recurring expense does not exist or belongs to another user.
    std::optional<RecurringExpenseRecord> update(std::int64_t user_id,
                                                 std::int64_t recurring_id,
                                                 const RecurringExpenseInput& input,
                                                 const std::string& processed_through) const;
    // False when the recurring expense does not exist or belongs to another user.
    bool remove(std::int64_t user_id, std::int64_t recurring_id) const;
};

}  // namespace moneymate
