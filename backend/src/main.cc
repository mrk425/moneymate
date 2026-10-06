#include "moneymate/Config.h"
#include "moneymate/Database.h"
#include "moneymate/Token.h"

#include <drogon/drogon.h>

#include <sys/stat.h>

#include <filesystem>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    try {
        umask(0077);
        const auto config = moneymate::Config::fromEnvironment(argv[0]);
        std::filesystem::create_directories(config.upload_dir);
        moneymate::Database::instance().initialize(config.db_path, config.migrations_dir);
        moneymate::TokenService::instance().initialize(config.jwt_secret);
        if (argc == 2 && std::string(argv[1]) == "--migrate-only") return 0;
        drogon::app().addListener(config.bind_host, config.port).setThreadNum(2).run();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Backend startup failed: " << error.what() << '\n';
        return 1;
    }
}
