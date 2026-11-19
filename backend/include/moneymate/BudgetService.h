#pragma once

#include "moneymate/Validation.h"

#include <json/json.h>

#include <cstdint>

namespace moneymate {

class BudgetService {
  public:
    Json::Value create(std::int64_t user_id, const BudgetInput& input) const;
    Json::Value list(std::int64_t user_id, std::int64_t page, std::int64_t page_size) const;
    Json::Value get(std::int64_t user_id, std::int64_t budget_id) const;
    Json::Value replace(std::int64_t user_id,
                        std::int64_t budget_id,
                        const BudgetInput& input) const;
    void remove(std::int64_t user_id, std::int64_t budget_id) const;
    void requireCategory(std::int64_t user_id,
                         std::int64_t budget_id,
                         const std::string& category) const;
};

}  // namespace moneymate
