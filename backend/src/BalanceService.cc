/*
This file turns per-member ledger totals into net balances. Each item keeps its component
totals so a client can audit exactly how the net balance was calculated.
*/

#include "moneymate/BalanceService.h"

#include "moneymate/GroupAuthorizationService.h"

#include <algorithm>
#include <limits>
#include <map>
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

        // Largest remaining amount first; on a tie, the lower user_id first.
        std::vector<MemberNetBalance>::iterator largest(std::vector<MemberNetBalance> &members)
        {
            return std::max_element(members.begin(), members.end(),
                                    [](const MemberNetBalance &left, const MemberNetBalance &right)
                                    {
                                        if (left.net_cents != right.net_cents)
                                            return left.net_cents < right.net_cents;
                                        return left.user_id > right.user_id;
                                    });
        }
    } // namespace

    std::vector<SuggestedPayment> suggestPayments(const std::vector<MemberNetBalance> &balances)
    {
        // Both lists hold positive amounts: what a creditor is owed, and what a debtor owes.
        std::vector<MemberNetBalance> creditors;
        std::vector<MemberNetBalance> debtors;
        for (const auto &balance : balances)
        {
            if (balance.net_cents > 0)
                creditors.push_back(balance);
            else if (balance.net_cents < 0)
            {
                if (balance.net_cents == std::numeric_limits<std::int64_t>::min())
                    throw std::overflow_error("balance exceeds the supported range");
                debtors.push_back({balance.user_id, -balance.net_cents});
            }
        }

        // Every round settles at least one member completely, so the loop always ends.
        std::vector<SuggestedPayment> payments;
        while (!creditors.empty() && !debtors.empty())
        {
            const auto debtor = largest(debtors);
            const auto creditor = largest(creditors);
            const auto amount = std::min(debtor->net_cents, creditor->net_cents);
            payments.push_back({debtor->user_id, creditor->user_id, amount});
            debtor->net_cents -= amount;
            creditor->net_cents -= amount;
            if (debtor->net_cents == 0)
                debtors.erase(debtor);
            if (creditor->net_cents == 0)
                creditors.erase(creditor);
        }
        return payments;
    }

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

    Json::Value BalanceService::suggestedSettlements(std::int64_t requester_user_id,
                                                     std::int64_t group_id) const
    {
        GroupAuthorizationService().requireMember(group_id, requester_user_id);
        const auto members = SettlementRepository().memberTotals(group_id);

        std::vector<MemberNetBalance> balances;
        std::map<std::int64_t, const MemberLedgerTotals *> by_id;
        for (const auto &member : members)
        {
            balances.push_back({member.user_id, netBalanceCents(member)});
            by_id[member.user_id] = &member;
        }

        Json::Value response(Json::objectValue);
        response["group_id"] = Json::Int64(group_id);
        response["items"] = Json::Value(Json::arrayValue);
        for (const auto &payment : suggestPayments(balances))
        {
            const auto &from = *by_id.at(payment.from_user_id);
            const auto &to = *by_id.at(payment.to_user_id);
            Json::Value item(Json::objectValue);
            item["from_user_id"] = Json::Int64(payment.from_user_id);
            item["from_username"] = from.username;
            item["from_name"] = from.name;
            item["to_user_id"] = Json::Int64(payment.to_user_id);
            item["to_username"] = to.username;
            item["to_name"] = to.name;
            item["amount_cents"] = Json::Int64(payment.amount_cents);
            response["items"].append(item);
        }
        return response;
    }

} // namespace moneymate
