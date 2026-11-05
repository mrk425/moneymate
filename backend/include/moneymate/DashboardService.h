#pragma once

#include <json/json.h>

#include <cstdint>
#include <optional>
#include <string>

namespace moneymate {

// UTC, "YYYY-MM".
std::string currentUtcMonth();

// Throws DomainError 400 invalid_month unless the value is "YYYY-MM".
std::string validateMonth(const std::string& month);

// Nullopt when no budget is set; negative when over budget.
std::optional<std::int64_t> remainingBudgetCents(std::optional<std::int64_t> budget_cents,
                                                 std::int64_t spent_cents);

class DashboardService {
  public:
    Json::Value summary(std::int64_t user_id, const std::string& month) const;
};

}  // namespace moneymate
