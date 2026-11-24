#pragma once

#include <json/json.h>

#include <cstdint>
#include <string>

namespace moneymate {

// "2026-01" -> "2025-12". `month` must already be valid YYYY-MM.
std::string previousMonth(const std::string& month);

// One month in review: income and spending (same totals as the dashboard), spending by category,
// each budget's planned vs. actual (the same report as GET /reports/{year}/{month}), and the
// month's activity in every group the user belongs to.
class MonthEndReportService {
  public:
    Json::Value build(std::int64_t user_id, const std::string& month) const;
};

}  // namespace moneymate
