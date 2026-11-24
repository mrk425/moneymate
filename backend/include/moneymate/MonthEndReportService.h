#pragma once

#include <json/json.h>

#include <cstdint>
#include <string>

namespace moneymate {

std::string previousMonth(const std::string& month);

class MonthEndReportService {
  public:
    Json::Value build(std::int64_t user_id, const std::string& month) const;
};

}
