#include "moneymate/Config.h"
#include "moneymate/Database.h"
#include "moneymate/OcrWorker.h"
#include "moneymate/ReceiptScanController.h"
#include "moneymate/ReceiptStorageService.h"
#include "moneymate/SettlementProofService.h"
#include "moneymate/Token.h"

#include <drogon/drogon.h>

#include <sys/stat.h>

#include <filesystem>
#include <iostream>
#include <string>

int main(int argc, char **argv)
{
    try
    {
        // Keep newly created database and upload files private to this process's user.
        umask(0077);
        const auto config = moneymate::Config::fromEnvironment(argv[0]);
        std::filesystem::create_directories(config.upload_dir);
        moneymate::ReceiptStorageService::configureRoot(config.upload_dir);
        // Settlement proofs live in their own directory so a proof can never be served as a
        // receipt, or the other way round.
        const auto settlement_proof_dir = config.upload_dir / "settlement-proofs";
        std::filesystem::create_directories(settlement_proof_dir);
        moneymate::SettlementProofService::configureRoot(settlement_proof_dir);
        std::filesystem::create_directories(config.scan_dir);
        moneymate::ReceiptScanController::configureScanDir(config.scan_dir);
        moneymate::OcrWorker::configure(config.paddle_ocr_dir);

        // Apply schema changes and initialize shared services before accepting requests.
        moneymate::Database::instance().initialize(config.db_path, config.migrations_dir);
        moneymate::TokenService::instance().initialize(config.jwt_secret);

        // Used by the ORM regeneration script to prepare the schema without starting HTTP.
        if (argc == 2 && std::string(argv[1]) == "--migrate-only")
            return 0;
        // Load the receipt-scanning models in the background so the first scan is fast.
        // A failure is only logged: the rest of the API works without OCR, and a scan
        // request tries to spawn the worker again.
        drogon::app().registerBeginningAdvice([] {
            moneymate::OcrWorker::warmUp([](const std::string &error) {
                if (!error.empty())
                    LOG_WARN << "PaddleOCR warm-up failed: " << error;
            });
        });
        // INFO logs are written to the process console, which Docker exposes via
        // `docker logs`. Never include passwords, bearer tokens, or request bodies.
        drogon::app()
            .setLogLevel(trantor::Logger::kInfo)
            .addListener(config.bind_host, config.port)
            .setThreadNum(2)
            // Room for a 5 MB receipt (or receipt scan) plus multipart framing; the exact
            // file size is re-checked by ReceiptStorageService / ReceiptScanController.
            .setClientMaxBodySize(moneymate::ReceiptStorageService::kMaxReceiptBytes + 64 * 1024)
            .run();
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << "Backend startup failed: " << error.what() << '\n';
        return 1;
    }
}
