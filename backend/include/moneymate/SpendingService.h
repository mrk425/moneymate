#pragma once

#include <json/json.h>

#include <cstdint>
#include <optional>
#include <string>

namespace moneymate {

// Inclusive range of dates written as YYYY-MM-DD.
struct DateRange {
    std::string from;
    std::string to;
};

// The current UTC month, from its first day to its last.
DateRange currentUtcMonthRange();

// Both or neither of from/to. Neither means the current UTC month. Throws DomainError 400
// invalid_date for a bad date, or invalid_date_range when only one is given or from is after to.
DateRange validateDateRange(const std::optional<std::string>& from, const std::optional<std::string>& to);

// A category's share of the total in tenths of a percent, rounded half up (1 of 16 -> 63, i.e. 6.3%).
std::int64_t percentTenths(std::int64_t amount_cents, std::int64_t total_cents);

class SpendingService {
  public:
    // Expense entries (including settlement entries, excluding income) dated in the range,
    // grouped by category, largest first. See docs/spending-by-category-api.md.
    Json::Value byCategory(std::int64_t user_id, const DateRange& range) const;
};

}  // namespace moneymate
