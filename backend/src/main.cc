#include "moneymate/Config.h"
#include "moneymate/Database.h"
#include "moneymate/ReceiptStorageService.h"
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

        // Apply schema changes and initialize shared services before accepting requests.
        moneymate::Database::instance().initialize(config.db_path, config.migrations_dir);
        moneymate::TokenService::instance().initialize(config.jwt_secret);

        // Used by the ORM regeneration script to prepare the schema without starting HTTP.
        if (argc == 2 && std::string(argv[1]) == "--migrate-only")
            return 0;
        // INFO logs are written to the process console, which Docker exposes via
        // `docker logs`. Never include passwords, bearer tokens, or request bodies.
        drogon::app()
            .setLogLevel(trantor::Logger::kInfo)
            .addListener(config.bind_host, config.port)
            .setThreadNum(2)
            // Room for a 5 MB receipt plus multipart framing; the exact file size is
            // re-checked by ReceiptStorageService after parsing.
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
