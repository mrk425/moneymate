#include "moneymate/BudgetPeriod.h"

#include "moneymate/Validation.h"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace moneymate {
namespace {

std::string formatDate(std::chrono::sys_days day) {
    const auto value = std::chrono::year_month_day{day};
    std::ostringstream out;
    out << std::setfill('0') << std::setw(4) << int(value.year()) << '-'
        << std::setw(2) << unsigned(value.month()) << '-'
        << std::setw(2) << unsigned(value.day());
    return out.str();
}

std::chrono::sys_days parseDay(const std::string& date) {
    using namespace std::chrono;
    return sys_days{year{std::stoi(date.substr(0, 4))} /
                    month{static_cast<unsigned>(std::stoi(date.substr(5, 2)))} /
                    day{static_cast<unsigned>(std::stoi(date.substr(8, 2)))}};
}

int clampStartDay(int start_day) { return start_day >= 1 && start_day <= 28 ? start_day : 1; }

}  // namespace

std::string currentBudgetUtcDate() {
    const auto now = std::time(nullptr);
    std::tm utc{};
    gmtime_r(&now, &utc);
    char buffer[11];
    std::strftime(buffer, sizeof buffer, "%Y-%m-%d", &utc);
    return buffer;
}

BudgetPeriod weekForDate(const std::string& date) {
    validateCalendarDate(date, "date");
    using namespace std::chrono;
    const auto day = sys_days{year{std::stoi(date.substr(0, 4))} /
                              month{static_cast<unsigned>(std::stoi(date.substr(5, 2)))} /
                              std::chrono::day{static_cast<unsigned>(std::stoi(date.substr(8, 2)))}};
    const auto monday = day - days{weekday{day}.iso_encoding() - 1};
    return {formatDate(monday), formatDate(monday + days{6}),
            formatDate(monday + days{7})};
}

BudgetPeriod currentWeek() { return weekForDate(currentBudgetUtcDate()); }

std::string addDays(const std::string& date, int days) {
    return formatDate(parseDay(date) + std::chrono::days{days});
}

BudgetPeriod budgetMonth(int year, int month, int start_day) {
    using namespace std::chrono;
    const auto day_number = static_cast<unsigned>(clampStartDay(start_day));
    const auto first = year_month{std::chrono::year{year}, std::chrono::month{static_cast<unsigned>(month)}};
    const auto start = sys_days{first / std::chrono::day{day_number}};
    const auto next = sys_days{(first + months{1}) / std::chrono::day{day_number}};
    return {formatDate(start), formatDate(next - days{1}), formatDate(next)};
}

BudgetPeriod budgetMonthForDate(const std::string& date, int start_day) {
    validateCalendarDate(date, "date");
    int year = std::stoi(date.substr(0, 4));
    int month = std::stoi(date.substr(5, 2));
    if (std::stoi(date.substr(8, 2)) < clampStartDay(start_day)) {
        // Before this month's start day, so still in the budget month that began last month.
        if (--month == 0) {
            month = 12;
            --year;
        }
    }
    return budgetMonth(year, month, start_day);
}

std::string budgetMonthLabel(const std::string& date, int start_day) {
    return budgetMonthForDate(date, start_day).start.substr(0, 7);
}

}  // namespace moneymate
