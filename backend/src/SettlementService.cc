/*
This file enforces settlement rules: the requester must be a group member and the sender,
and both users must belong to the group. Settlements never modify expense or split rows.
*/

#include "moneymate/SettlementService.h"

#include "moneymate/Errors.h"
#include "moneymate/BudgetService.h"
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
            value["has_proof"] = settlement.has_proof;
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
        if (input.budget_id)
            BudgetService().requireCategory(requester_user_id, *input.budget_id, input.category);
        const auto group = groups.findById(group_id);
        if (!group)
            throw DomainError(drogon::k404NotFound, "group_not_found", "Group not found");
        const auto created = SettlementRepository().create(group_id, group->name, input);
        LOG_INFO << "settlement.recorded user_id=" << requester_user_id
                 << " group_id=" << group_id
                 << " settlement_id=" << created.id
                 << " to_user_id=" << input.to_user_id
                 << " amount_cents=" << created.amount_cents;
        return settlementJson(created);
    }

    Json::Value SettlementService::list(std::int64_t requester_user_id,
                                        std::int64_t group_id,
                                        std::int64_t page,
                                        std::int64_t page_size) const
    {
        // Any member may read the whole group's history: the balances it explains are shared,
        // so the payments behind them are too.
        GroupAuthorizationService().requireMember(group_id, requester_user_id);
        Json::Value response(Json::objectValue);
        response["items"] = Json::Value(Json::arrayValue);
        for (const auto &settlement : SettlementRepository().listForGroup(group_id, page, page_size))
            response["items"].append(settlementJson(settlement));
        response["page"] = Json::Int64(page);
        response["page_size"] = Json::Int64(page_size);
        return response;
    }

} // namespace moneymate
