#pragma once

#include "moneymate/Validation.h"

#include <json/json.h>

#include <cstdint>

namespace moneymate {

class SettlementService {
  public:
    Json::Value create(std::int64_t requester_user_id,
                       std::int64_t group_id,
                       const SettlementCreateInput& input) const;
    Json::Value list(std::int64_t requester_user_id,
                     std::int64_t group_id,
                     std::int64_t page,
                     std::int64_t page_size) const;
};

}  // namespace moneymate
