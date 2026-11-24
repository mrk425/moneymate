#pragma once

#include <json/json.h>

#include <cstdint>
#include <string>

namespace moneymate {

class ReportService {
  public:
    Json::Value monthly(std::int64_t user_id,
                        std::int64_t budget_id,
                        int year,
                        int month) const;
    std::string monthlyCsv(std::int64_t user_id,
                           std::int64_t budget_id,
                           int year,
                           int month) const;
    Json::Value weekly(std::int64_t user_id,
                       std::int64_t budget_id,
                       const std::string& week_start) const;
    std::string weeklyCsv(std::int64_t user_id,
                          std::int64_t budget_id,
                          const std::string& week_start) const;
};

std::string reportPeriod(int year, int month);
std::string validateWeekStart(const std::string& week_start);

}  // namespace moneymate
