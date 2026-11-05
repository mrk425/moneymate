#pragma once

#include "moneymate/Validation.h"

#include <json/json.h>

#include <cstdint>

namespace moneymate {

class ExpenseService {
  public:
    Json::Value create(std::int64_t requester_user_id,
                       std::int64_t group_id,
                       const ExpenseCreateInput& input) const;
    // Replaces the title, description, amount, and splits. Only the original payer may edit.
    Json::Value update(std::int64_t requester_user_id,
                       std::int64_t group_id,
                       std::int64_t expense_id,
                       const ExpenseCreateInput& input) const;
    Json::Value list(std::int64_t requester_user_id,
                     std::int64_t group_id,
                     std::int64_t page,
                     std::int64_t page_size) const;
};

}  // namespace moneymate
