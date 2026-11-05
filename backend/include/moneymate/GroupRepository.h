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

enum class LeaveOutcome {
    Left,
    NotMember,
    LastMember,
    BalanceNotSettled,
};

struct LeaveResult {
    LeaveOutcome outcome;
    // Set only when the owner left: the member who now owns the group.
    std::optional<std::int64_t> new_owner_user_id;
};

class GroupRepository {
  public:
    GroupRecord create(const std::string& name, std::int64_t creator_user_id) const;
    // Empty when the group does not exist.
    std::optional<GroupRecord> rename(std::int64_t group_id, const std::string& name) const;
    // In one transaction: refuses if the user is the last member or their balance in the group is
    // not zero; otherwise removes them, and if they owned the group, hands ownership to the
    // remaining member who joined earliest.
    LeaveResult leave(std::int64_t group_id, std::int64_t user_id) const;
    std::vector<GroupRecord> listForUser(std::int64_t user_id,
                                         std::int64_t page,
                                         std::int64_t page_size) const;
    std::optional<GroupRecord> findById(std::int64_t group_id) const;
    std::vector<GroupMemberRecord> listMembers(std::int64_t group_id) const;
    bool hasMember(std::int64_t group_id, std::int64_t user_id) const;
    void addMember(std::int64_t group_id, std::int64_t user_id) const;
};

}  // namespace moneymate
