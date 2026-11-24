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

}  // namespace moneymate
