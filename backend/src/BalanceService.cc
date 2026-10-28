/*
This file turns per-member ledger totals into net balances. Each item keeps its component
totals so a client can audit exactly how the net balance was calculated.
*/

#include "moneymate/BalanceService.h"

#include "moneymate/GroupAuthorizationService.h"

#include <stdexcept>

namespace moneymate
{
    namespace
    {
        std::int64_t checkedAdd(std::int64_t left, std::int64_t right)
        {
            std::int64_t result = 0;
            if (__builtin_add_overflow(left, right, &result))
                throw std::overflow_error("balance exceeds the supported range");
            return result;
        }

        std::int64_t checkedSubtract(std::int64_t left, std::int64_t right)
        {
            std::int64_t result = 0;
            if (__builtin_sub_overflow(left, right, &result))
                throw std::overflow_error("balance exceeds the supported range");
            return result;
        }

        Json::Value balanceJson(const MemberLedgerTotals &totals)
        {
            Json::Value value(Json::objectValue);
            value["user_id"] = Json::Int64(totals.user_id);
            value["username"] = totals.username;
            value["name"] = totals.name;
            value["paid_cents"] = Json::Int64(totals.paid_cents);
            value["share_cents"] = Json::Int64(totals.share_cents);
            value["settlements_received_cents"] = Json::Int64(totals.settlements_received_cents);
            value["settlements_sent_cents"] = Json::Int64(totals.settlements_sent_cents);
            value["net_cents"] = Json::Int64(netBalanceCents(totals));
            return value;
        }
    } // namespace

    std::int64_t netBalanceCents(const MemberLedgerTotals &totals)
    {
        // Paying a debt moves the sender toward zero; receiving money reduces what is still owed.
        auto net = checkedSubtract(totals.paid_cents, totals.share_cents);
        net = checkedAdd(net, totals.settlements_sent_cents);
        return checkedSubtract(net, totals.settlements_received_cents);
    }

    Json::Value BalanceService::list(std::int64_t requester_user_id, std::int64_t group_id) const
    {
        GroupAuthorizationService().requireMember(group_id, requester_user_id);
        Json::Value response(Json::objectValue);
        response["group_id"] = Json::Int64(group_id);
        response["items"] = Json::Value(Json::arrayValue);
        for (const auto &totals : SettlementRepository().memberTotals(group_id))
            response["items"].append(balanceJson(totals));
        return response;
    }

} // namespace moneymate
