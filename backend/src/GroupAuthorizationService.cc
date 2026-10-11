/*
This file checks whether a group exists and whether a user is a member or its owner
It will return appropriate errors when a check fails

This file is setup for implementation but awaiting implementation
*/

#include "moneymate/GroupAuthorizationService.h"

#include "moneymate/Database.h"
#include "moneymate/Errors.h"

namespace moneymate
{
    namespace
    {

        void requireGroup(std::int64_t group_id)
        {
            const auto rows = Database::instance().client()->execSqlSync("SELECT id FROM groups WHERE id = ?", group_id);
            if (rows.empty())
                throw DomainError(drogon::k404NotFound, "group_not_found", "Group not found");
        }

    } // namespace

    void GroupAuthorizationService::requireMember(std::int64_t group_id, std::int64_t user_id) const
    {
        // Group routes can call this after AuthFilter identifies the requester.
        requireGroup(group_id);
        const auto rows = Database::instance().client()->execSqlSync(
            "SELECT 1 FROM group_members WHERE group_id = ? AND user_id = ?", group_id, user_id);
        if (rows.empty())
            throw DomainError(drogon::k403Forbidden, "not_group_member", "Group membership required");
    }

    void GroupAuthorizationService::requireOwner(std::int64_t group_id, std::int64_t user_id) const
    {
        requireGroup(group_id);
        const auto rows = Database::instance().client()->execSqlSync(
            "SELECT 1 FROM groups WHERE id = ? AND created_by = ?", group_id, user_id);
        if (rows.empty())
            throw DomainError(drogon::k403Forbidden, "not_group_owner", "Group ownership required");
    }

} // namespace moneymate
