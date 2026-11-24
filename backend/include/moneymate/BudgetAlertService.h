#pragma once

#include <drogon/orm/DbClient.h>

#include <cstdint>
#include <string>

namespace moneymate {

class BudgetAlertService {
  public:
    void evaluateCurrentPeriod(const drogon::orm::DbClientPtr& client,
                               std::int64_t user_id,
                               std::int64_t budget_id,
                               const std::string& category) const;
    void evaluateForExpense(const drogon::orm::DbClientPtr& client,
                            std::int64_t user_id,
                            std::int64_t budget_id,
                            const std::string& category,
                            const std::string& date) const;
    void evaluateOverall(const drogon::orm::DbClientPtr& client,
                         std::int64_t user_id,
                         const std::string& frequency) const;
    // A group share counts automatically in every owned budget with its category.
    void evaluateGroupShare(const drogon::orm::DbClientPtr& client,
                            std::int64_t user_id,
                            const std::string& category,
                            const std::string& date) const;
    void evaluateRecurringExpense(const drogon::orm::DbClientPtr& client,
                                  std::int64_t user_id,
                                  const std::string& category,
                                  const std::string& date) const;
};

}  // namespace moneymate
