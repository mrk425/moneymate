#pragma once

#include "moneymate/PersonalExpenseRepository.h"

#include <json/json.h>

#include <cstdint>

namespace moneymate {

// A user's own spending, separate from group expenses. Users only ever see their own.
class PersonalExpenseService {
  public:
    Json::Value create(std::int64_t requester_user_id, const PersonalExpenseInput& input) const;
    Json::Value list(std::int64_t requester_user_id,
                     std::int64_t page,
                     std::int64_t page_size,
                     const PersonalExpenseFilter& filter = {}) const;
    Json::Value update(std::int64_t requester_user_id,
                       std::int64_t expense_id,
                       const PersonalExpenseInput& input) const;
    void remove(std::int64_t requester_user_id, std::int64_t expense_id) const;
    Json::Value updateBudgetLink(std::int64_t requester_user_id,
                                 std::int64_t expense_id,
                                 const BudgetLinkInput& input) const;
};

}  // namespace moneymate
