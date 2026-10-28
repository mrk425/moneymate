#pragma once

#include "moneymate/Validation.h"

#include <cstdint>
#include <string>
#include <vector>

namespace moneymate {

struct ExpenseSplitRecord {
    std::int64_t user_id;
    std::int64_t share_amount_cents;
};

struct ExpenseRecord {
    std::int64_t id;
    std::int64_t group_id;
    std::string title;
    std::string description;
    std::int64_t amount_cents;
    std::int64_t paid_by_user_id;
    std::string created_at;
    std::vector<ExpenseSplitRecord> splits;
};

class ExpenseRepository {
  public:
    ExpenseRecord create(std::int64_t group_id, const ExpenseCreateInput& input) const;
    std::vector<ExpenseRecord> listForGroup(std::int64_t group_id,
                                            std::int64_t page,
                                            std::int64_t page_size) const;
};

}  // namespace moneymate
