#pragma once

#include "moneymate/Validation.h"

#include <json/json.h>

#include <cstdint>

namespace moneymate {

class GroupService {
  public:
    Json::Value create(std::int64_t requester_user_id, const GroupCreateInput& input) const;
    Json::Value list(std::int64_t requester_user_id,
                     std::int64_t page,
                     std::int64_t page_size) const;
    Json::Value get(std::int64_t requester_user_id, std::int64_t group_id) const;
    Json::Value addMember(std::int64_t requester_user_id,
                          std::int64_t group_id,
                          const MemberLookupInput& input) const;
};

}  // namespace moneymate
