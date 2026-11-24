#pragma once

// Proof photos reuse ReceiptUpload / ReceiptDownload: both describe a single file taken
// from a multipart body, and the controllers parse them identically. The storage rules
// differ (proofs are keyed by settlement, not expense), so the services stay separate.
// Worth unifying the shared validation once both are covered by green tests.
#include "moneymate/ReceiptStorageService.h"

#include <json/json.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace moneymate {

class SettlementProofService {
  public:
    // Called once at startup, with a directory of its own under the upload root.
    static void configureRoot(const std::filesystem::path& root);
    static const std::filesystem::path& configuredRoot();

    explicit SettlementProofService(std::filesystem::path root,
                                    std::function<std::string()> name_generator = {});

    Json::Value upload(std::int64_t requester_user_id,
                       std::int64_t group_id,
                       std::int64_t settlement_id,
                       const ReceiptUpload& upload) const;
    ReceiptDownload download(std::int64_t requester_user_id,
                             std::int64_t group_id,
                             std::int64_t settlement_id) const;

  private:
    std::filesystem::path root_;
    std::function<std::string()> name_generator_;
};

}  // namespace moneymate
