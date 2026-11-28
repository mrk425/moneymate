#pragma once

#include <json/json.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace moneymate {

// One file part from a multipart upload, already separated from the HTTP framework.
struct ReceiptUpload {
    std::string field_name;
    std::string filename;
    std::string content_type;  // Empty when the client sent no or an unrecognized type.
    std::string_view content;
};

struct ReceiptDownload {
    std::string content;
    std::string content_type;
    std::string download_name;
};

class ReceiptStorageService {
  public:
    static constexpr std::size_t kMaxReceiptBytes = 5 * 1024 * 1024;
    static constexpr const char* kFieldName = "file";

    // Called once at startup with Config::upload_dir.
    static void configureRoot(const std::filesystem::path& root);
    static const std::filesystem::path& configuredRoot();

    // The name generator is replaceable so tests can force filename collisions.
    explicit ReceiptStorageService(std::filesystem::path root,
                                   std::function<std::string()> name_generator = {});

    Json::Value upload(std::int64_t requester_user_id,
                       std::int64_t group_id,
                       std::int64_t expense_id,
                       const ReceiptUpload& upload) const;
    ReceiptDownload download(std::int64_t requester_user_id,
                             std::int64_t group_id,
                             std::int64_t expense_id) const;

    // Story #21: a proof file on a settlement. Only its sender may upload; any member may read.
    Json::Value uploadSettlementProof(std::int64_t requester_user_id,
                                      std::int64_t group_id,
                                      std::int64_t settlement_id,
                                      const ReceiptUpload& upload) const;
    ReceiptDownload downloadSettlementProof(std::int64_t requester_user_id,
                                            std::int64_t group_id,
                                            std::int64_t settlement_id) const;

  private:
    std::filesystem::path root_;
    std::function<std::string()> name_generator_;
};

}  // namespace moneymate
