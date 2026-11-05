#pragma once

#include "moneymate/SettlementRepository.h"

#include <json/json.h>

#include <cstdint>
#include <vector>

namespace moneymate {

// paid - shares + settlements sent - settlements received. Positive means the member should
// receive money; negative means they owe. Throws std::overflow_error outside int64 range.
std::int64_t netBalanceCents(const MemberLedgerTotals& totals);

struct MemberNetBalance {
    std::int64_t user_id;
    std::int64_t net_cents;
};

// One suggested "from pays to" transfer. amount_cents is always positive.
struct SuggestedPayment {
    std::int64_t from_user_id;
    std::int64_t to_user_id;
    std::int64_t amount_cents;
};

// Turns net balances into a short list of payments that brings every member to zero.
// Greedy: the member who owes the most pays the member who is owed the most, repeated until
// one side runs out. Uses at most (members with a non-zero balance - 1) payments. Ties go to the
// lower user_id, so the same balances always give the same plan. Throws std::overflow_error if a
// debt cannot be represented as a positive int64.
std::vector<SuggestedPayment> suggestPayments(const std::vector<MemberNetBalance>& balances);

class BalanceService {
  public:
    Json::Value list(std::int64_t requester_user_id, std::int64_t group_id) const;
    // "Who pays whom" for the whole group, built from the same balances as list().
    Json::Value suggestedSettlements(std::int64_t requester_user_id, std::int64_t group_id) const;
};

}  // namespace moneymate
