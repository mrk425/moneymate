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

// "YYYY-MM-DD" moved by a number of days (negative goes back).
std::string addDays(const std::string& date, int days);

// Monthly budgets run from the user's "Budget month starts on" day (1 to 28) to the day before it
// in the next month, e.g. Nov 15 - Dec 14. A budget month is named after the month it starts in,
// so with start day 1 it is exactly the calendar month.
BudgetPeriod budgetMonth(int year, int month, int start_day);
BudgetPeriod budgetMonthForDate(const std::string& date, int start_day);
// "YYYY-MM" of the budget month containing `date`.
std::string budgetMonthLabel(const std::string& date, int start_day);

}  // namespace moneymate
