#pragma once

#include "moneymate/Validation.h"

#include <cstdint>
#include <optional>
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
};

// One row of a group's settlement history, with both people's names for display.
struct SettlementHistoryItem {
    SettlementRecord settlement;
    std::string from_name;
    std::string from_username;
    std::string to_name;
    std::string to_username;
    bool has_proof;
};

// What a proof upload or download needs to know about one settlement.
struct SettlementProofRef {
    std::int64_t from_user_id;
    std::optional<std::string> proof_path;  // Empty when no proof has been attached.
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
                            const SettlementCreateInput& input) const;
    std::vector<MemberLedgerTotals> memberTotals(std::int64_t group_id) const;
    // Newest first. Includes settlements with members who have since left the group.
    std::vector<SettlementHistoryItem> listForGroup(std::int64_t group_id) const;
    // Nullopt when the settlement does not exist in this group.
    std::optional<SettlementProofRef> findProof(std::int64_t group_id, std::int64_t settlement_id) const;
    // Compare-and-set, like ExpenseRepository::replaceReceiptPath.
    bool replaceProofPath(std::int64_t group_id,
                          std::int64_t settlement_id,
                          const std::optional<std::string>& expected_path,
                          const std::string& new_path) const;
};

}  // namespace moneymate
