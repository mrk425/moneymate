#pragma once

#include <string>

namespace moneymate {

struct BudgetPeriod {
    std::string start;
    std::string end;
    std::string next_start;
};

// All period boundaries use UTC calendar dates. The week starts on Monday.
std::string currentBudgetUtcDate();
BudgetPeriod weekForDate(const std::string& date);
BudgetPeriod currentWeek();

}  // namespace moneymate
