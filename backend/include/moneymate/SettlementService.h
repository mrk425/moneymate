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
    // The group's settlement history, newest first; any member may read it.
    Json::Value list(std::int64_t requester_user_id, std::int64_t group_id) const;
};

}  // namespace moneymate
