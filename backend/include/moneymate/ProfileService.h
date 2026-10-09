#pragma once

#include "moneymate/Validation.h"

#include <json/json.h>

#include <cstdint>

namespace moneymate {

class ProfileService {
  public:
    Json::Value get(std::int64_t user_id) const;
    Json::Value update(std::int64_t user_id, const ProfileInput& input) const;
};

}  // namespace moneymate
