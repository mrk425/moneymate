#pragma once

#include <cstdint>

namespace moneymate {

class GroupAuthorizationService {
  public:
    void requireMember(std::int64_t group_id, std::int64_t user_id) const;
    void requireOwner(std::int64_t group_id, std::int64_t user_id) const;
};

}  // namespace moneymate
