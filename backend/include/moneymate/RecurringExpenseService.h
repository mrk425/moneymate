#pragma once

#include "moneymate/Validation.h"

#include <json/json.h>

#include <cstdint>
#include <string>

namespace moneymate {

// UTC, "YYYY-MM-DD".
std::string currentUtcDate();

// The first due date on or after `today` for a schedule that began on `start_date`. Monthly and
// yearly dates keep the start day where the month allows it (Jan 31 -> Feb 28 -> Mar 31).
std::string nextDueDate(const std::string& start_date, const std::string& frequency, const std::string& today);

class RecurringExpenseService {
  public:
    explicit RecurringExpenseService(std::string today = currentUtcDate());

    Json::Value create(std::int64_t requester_user_id, const RecurringExpenseInput& input) const;
    // Soonest next due date first. Not paginated: a student has a handful of bills.
    Json::Value list(std::int64_t requester_user_id) const;
    Json::Value update(std::int64_t requester_user_id,
                       std::int64_t recurring_id,
                       const RecurringExpenseInput& input) const;
    void remove(std::int64_t requester_user_id, std::int64_t recurring_id) const;
    // Post every unprocessed due occurrence through the service's UTC date.
    void postDueThrough() const;

  private:
    std::string today_;
};

}  // namespace moneymate
