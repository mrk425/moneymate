#pragma once

#include <drogon/HttpController.h>

#include <cstddef>
#include <filesystem>

namespace moneymate {

// POST /api/v1/receipts/scan: preview-only receipt OCR. Runs the uploaded photo through
// PaddleOCR and returns suggested items; nothing is written to the database and the
// uploaded image is deleted once the response is sent.
class ReceiptScanController : public drogon::HttpController<ReceiptScanController> {
  public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(ReceiptScanController::scan, "/api/v1/receipts/scan", drogon::Post,
                  "moneymate::AuthFilter");
    METHOD_LIST_END

    static constexpr std::size_t kMaxImageBytes = 5 * 1024 * 1024;
    static constexpr double kRetryDelaySeconds = 1.0;

    // Scratch directory for uploads while they are being scanned.
    static void configureScanDir(const std::filesystem::path& dir);

    void scan(const drogon::HttpRequestPtr& request,
              std::function<void(const drogon::HttpResponsePtr&)>&& callback);
};

}  // namespace moneymate
