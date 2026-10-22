#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace moneymate {

struct GroupRecord {
    std::int64_t id;
    std::string name;
    std::int64_t created_by_user_id;
    std::string created_at;
};

struct GroupMemberRecord {
    std::int64_t id;
    std::string username;
    std::string name;
    std::string email;
};

class GroupRepository {
  public:
    GroupRecord create(const std::string& name, std::int64_t creator_user_id) const;
    std::vector<GroupRecord> listForUser(std::int64_t user_id,
                                         std::int64_t page,
                                         std::int64_t page_size) const;
    std::optional<GroupRecord> findById(std::int64_t group_id) const;
    std::vector<GroupMemberRecord> listMembers(std::int64_t group_id) const;
    bool hasMember(std::int64_t group_id, std::int64_t user_id) const;
    void addMember(std::int64_t group_id, std::int64_t user_id) const;
};

}  // namespace moneymate
