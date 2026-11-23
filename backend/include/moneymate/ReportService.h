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
};

std::string reportPeriod(int year, int month);

}  // namespace moneymate
