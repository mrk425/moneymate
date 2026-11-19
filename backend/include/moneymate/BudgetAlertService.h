#pragma once

#include <drogon/orm/DbClient.h>

#include <cstdint>
#include <string>

namespace moneymate {

class BudgetAlertService {
  public:
    void evaluateCurrentMonth(const drogon::orm::DbClientPtr& client,
                              std::int64_t user_id,
                              std::int64_t budget_id,
                              const std::string& category) const;
};

}  // namespace moneymate
