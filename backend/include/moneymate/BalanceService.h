#pragma once

#include "moneymate/SettlementRepository.h"

#include <json/json.h>

#include <cstdint>

namespace moneymate {

// paid - shares + settlements sent - settlements received. Positive means the member should
// receive money; negative means they owe. Throws std::overflow_error outside int64 range.
std::int64_t netBalanceCents(const MemberLedgerTotals& totals);

class BalanceService {
  public:
    Json::Value list(std::int64_t requester_user_id, std::int64_t group_id) const;
};

}  // namespace moneymate
