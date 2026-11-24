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
    // True once a proof photo has been uploaded for this settlement (story #21).
    bool has_proof = false;
};

// What the proof endpoints need to know about a settlement before touching a file:
// who paid (only they may attach a proof) and which proof, if any, is already stored.
struct SettlementProofOwner {
    std::int64_t from_user_id;
    std::optional<std::string> stored_name;
};

// A stored proof photo, as the download endpoint needs it.
struct SettlementProofRecord {
    std::string stored_name;
    std::string content_type;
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
    // Empty when the settlement does not exist in this group.
    std::optional<SettlementProofOwner> findProofOwner(std::int64_t group_id,
                                                       std::int64_t settlement_id) const;
    std::optional<SettlementProofRecord> findProof(std::int64_t group_id,
                                                   std::int64_t settlement_id) const;
    // Replaces any existing proof and returns the stored name it replaced, so the caller
    // can remove the orphaned file.
    std::optional<std::string> replaceProof(std::int64_t settlement_id,
                                            const std::string& stored_name,
                                            const std::string& content_type,
                                            std::int64_t size_bytes,
                                            std::int64_t uploaded_by) const;
    std::vector<MemberLedgerTotals> memberTotals(std::int64_t group_id) const;
};

}  // namespace moneymate
