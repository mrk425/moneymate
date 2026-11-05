/*
This file implements group business rules, authorization, response serialization, user
lookup, duplicate-member handling, and successful member-addition logging.
*/

#include "moneymate/GroupService.h"

#include "moneymate/Errors.h"
#include "moneymate/GroupAuthorizationService.h"
#include "moneymate/GroupRepository.h"
#include "moneymate/UserRepository.h"

#include <drogon/orm/Exception.h>
#include <trantor/utils/Logger.h>

namespace moneymate
{
    namespace
    {
        Json::Value groupJson(const GroupRecord &group)
        {
            Json::Value value(Json::objectValue);
            value["id"] = Json::Int64(group.id);
            value["name"] = group.name;
            value["created_by_user_id"] = Json::Int64(group.created_by_user_id);
            value["created_at"] = group.created_at;
            return value;
        }

        Json::Value memberJson(const GroupMemberRecord &member)
        {
            Json::Value value(Json::objectValue);
            value["id"] = Json::Int64(member.id);
            value["username"] = member.username;
            value["name"] = member.name;
            value["email"] = member.email;
            return value;
        }

        Json::Value memberJson(const UserRecord &member)
        {
            Json::Value value(Json::objectValue);
            value["id"] = Json::Int64(member.id);
            value["username"] = member.username;
            value["name"] = member.name;
            value["email"] = member.email;
            return value;
        }

        [[noreturn]] void duplicateMember()
        {
            throw DomainError(drogon::k409Conflict, "member_already_exists",
                              "This user is already a member of the group");
        }
    } // namespace

    Json::Value GroupService::create(std::int64_t requester_user_id, const GroupCreateInput &input) const
    {
        const auto created = GroupRepository().create(input.name, requester_user_id);
        LOG_INFO << "group.created user_id=" << requester_user_id << " group_id=" << created.id;
        return groupJson(created);
    }

    Json::Value GroupService::list(std::int64_t requester_user_id,
                                   std::int64_t page,
                                   std::int64_t page_size) const
    {
        Json::Value response(Json::objectValue);
        response["items"] = Json::Value(Json::arrayValue);
        for (const auto &group : GroupRepository().listForUser(requester_user_id, page, page_size))
            response["items"].append(groupJson(group));
        response["page"] = Json::Int64(page);
        response["page_size"] = Json::Int64(page_size);
        return response;
    }

    Json::Value GroupService::get(std::int64_t requester_user_id, std::int64_t group_id) const
    {
        GroupAuthorizationService().requireMember(group_id, requester_user_id);
        GroupRepository groups;
        const auto group = groups.findById(group_id);
        if (!group)
            throw DomainError(drogon::k404NotFound, "group_not_found", "Group not found");
        auto response = groupJson(*group);
        response["members"] = Json::Value(Json::arrayValue);
        for (const auto &member : groups.listMembers(group_id))
            response["members"].append(memberJson(member));
        return response;
    }

    Json::Value GroupService::addMember(std::int64_t requester_user_id,
                                        std::int64_t group_id,
                                        const MemberLookupInput &input) const
    {
        GroupAuthorizationService().requireOwner(group_id, requester_user_id);
        UserRepository users;
        const auto user = input.email ? users.findByEmail(*input.email) : users.findByUsername(*input.username);
        if (!user)
            throw DomainError(drogon::k404NotFound, "user_not_found", "User not found");

        GroupRepository groups;
        if (groups.hasMember(group_id, user->id))
            duplicateMember();
        try
        {
            groups.addMember(group_id, user->id);
        }
        catch (const drogon::orm::IntegrityConstraintViolation &)
        {
            if (groups.hasMember(group_id, user->id))
                duplicateMember();
            throw;
        }
        LOG_INFO << "group.member_added group_id=" << group_id
                 << " user_id=" << user->id
                 << " actor_user_id=" << requester_user_id;
        return memberJson(*user);
    }

} // namespace moneymate
