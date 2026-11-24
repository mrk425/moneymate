#pragma once

#include "moneymate/Validation.h"

#include <cstdint>
#include <string>
#include <vector>

namespace moneymate {

struct SettlementRecord {
    std::int64_t id;
    std::int64_t group_id;
    std::int64_t from_user_id;
    std::int64_t to_user_id;
    std::int64_t amount_cents;
    std::string created_at;
    // True once a proof photo has been uploaded for this settlement (story #21).
    bool has_proof = false;
};

// Raw per-member ledger sums for one group; BalanceService turns them into a net balance.
struct MemberLedgerTotals {
    std::int64_t user_id;
    std::string username;
    std::string name;
    std::int64_t paid_cents;
    std::int64_t share_cents;
    std::int64_t settlements_received_cents;
    std::int64_t settlements_sent_cents;
};

class SettlementRepository {
  public:
    SettlementRecord create(std::int64_t group_id,
                            const std::string& group_name,
                            const SettlementCreateInput& input) const;
    // Newest first, so a group's settlement history reads like a feed.
    std::vector<SettlementRecord> listForGroup(std::int64_t group_id,
                                               std::int64_t page,
                                               std::int64_t page_size) const;
    std::vector<MemberLedgerTotals> memberTotals(std::int64_t group_id) const;
};

}  // namespace moneymate
