/*
This file enforces settlement rules: the requester must be a group member and the sender,
and both users must belong to the group. Settlements never modify expense or split rows.
*/

#include "moneymate/SettlementService.h"

#include "moneymate/Errors.h"
#include "moneymate/GroupAuthorizationService.h"
#include "moneymate/GroupRepository.h"
#include "moneymate/SettlementRepository.h"

#include <trantor/utils/Logger.h>

namespace moneymate
{
    namespace
    {
        Json::Value settlementJson(const SettlementRecord &settlement)
        {
            Json::Value value(Json::objectValue);
            value["id"] = Json::Int64(settlement.id);
            value["group_id"] = Json::Int64(settlement.group_id);
            value["from_user_id"] = Json::Int64(settlement.from_user_id);
            value["to_user_id"] = Json::Int64(settlement.to_user_id);
            value["amount_cents"] = Json::Int64(settlement.amount_cents);
            value["created_at"] = settlement.created_at;
            return value;
        }

        Json::Value historyJson(const SettlementHistoryItem &item)
        {
            auto value = settlementJson(item.settlement);
            value["from_name"] = item.from_name;
            value["from_username"] = item.from_username;
            value["to_name"] = item.to_name;
            value["to_username"] = item.to_username;
            value["has_proof"] = item.has_proof;
            return value;
        }
    } // namespace

    Json::Value SettlementService::create(std::int64_t requester_user_id,
                                          std::int64_t group_id,
                                          const SettlementCreateInput &input) const
    {
        GroupAuthorizationService().requireMember(group_id, requester_user_id);

        GroupRepository groups;
        if (!groups.hasMember(group_id, input.from_user_id))
        {
            throw DomainError(drogon::k422UnprocessableEntity, "from_user_not_group_member",
                              "The sender must be a member of the group");
        }
        if (!groups.hasMember(group_id, input.to_user_id))
        {
            throw DomainError(drogon::k422UnprocessableEntity, "to_user_not_group_member",
                              "The recipient must be a member of the group");
        }
        if (requester_user_id != input.from_user_id)
        {
            throw DomainError(drogon::k422UnprocessableEntity, "sender_mismatch",
                              "The requester must be the settlement sender");
        }
        const auto group = groups.findById(group_id);
        if (!group)
            throw DomainError(drogon::k404NotFound, "group_not_found", "Group not found");
        const auto created = SettlementRepository().create(group_id, input);
        LOG_INFO << "settlement.recorded user_id=" << requester_user_id
                 << " group_id=" << group_id
                 << " settlement_id=" << created.id
                 << " to_user_id=" << input.to_user_id
                 << " amount_cents=" << created.amount_cents;
        auto response = settlementJson(created);
        response["has_proof"] = false;
        return response;
    }

    Json::Value SettlementService::list(std::int64_t requester_user_id, std::int64_t group_id) const
    {
        GroupAuthorizationService().requireMember(group_id, requester_user_id);
        Json::Value response(Json::objectValue);
        response["group_id"] = Json::Int64(group_id);
        response["items"] = Json::Value(Json::arrayValue);
        for (const auto &item : SettlementRepository().listForGroup(group_id))
            response["items"].append(historyJson(item));
        return response;
    }

} // namespace moneymate
