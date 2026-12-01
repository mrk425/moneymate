/*
This file reads environment settings for paths, host, port, JWT secret, and ZeroBounce.
Checks that the port is valid and the secret is at least 32 characters.
*/

#include "moneymate/Config.h"

#include <cstdlib>
#include <stdexcept>

namespace moneymate
{
    namespace
    {

        std::string envOr(const char *key, const std::string &fallback)
        {
            const char *value = std::getenv(key);
            return value && *value ? value : fallback;
        }

    } // namespace

    Config Config::fromEnvironment(const std::filesystem::path &executable)
    {
        Config config;
        const auto executable_dir = std::filesystem::absolute(executable).parent_path();
        // Data paths follow the working directory; migrations ship beside the built server.
        config.db_path = std::filesystem::absolute(envOr("MONEYMATE_DB_PATH", "data/moneymate.sqlite3"));
        config.upload_dir = std::filesystem::absolute(envOr("MONEYMATE_UPLOAD_DIR", "data/uploads/receipts"));
        config.migrations_dir = envOr("MONEYMATE_MIGRATIONS_DIR", (executable_dir / "migrations").string());
        // Receipt-scanning Python worker (ocr_server.py + .venv_paddleocr/).
        config.paddle_ocr_dir = std::filesystem::absolute(envOr("MONEYMATE_PADDLE_OCR_DIR", "paddle_ocr"));
        // Scratch files for receipt scans; each is deleted once its scan responds.
        config.scan_dir = std::filesystem::absolute(envOr("MONEYMATE_SCAN_DIR", "data/uploads/scans"));
        config.jwt_secret = envOr("MONEYMATE_JWT_SECRET", "");
        // Email checks at registration; an empty key turns them off.
        config.zerobounce_api_key = envOr("MONEYMATE_ZEROBOUNCE_API_KEY", "");
        config.zerobounce_url = envOr("MONEYMATE_ZEROBOUNCE_URL", "https://api.zerobounce.net");
        // Plain HTTP would expose the API key, so it is only for a local test server.
        if (config.zerobounce_url.rfind("https://", 0) != 0 &&
            config.zerobounce_url.rfind("http://127.0.0.1:", 0) != 0)
        {
            throw std::runtime_error("MONEYMATE_ZEROBOUNCE_URL must use https");
        }
        config.bind_host = envOr("MONEYMATE_BIND_HOST", "127.0.0.1");
        const std::string port = envOr("MONEYMATE_PORT", "8080");
        std::size_t consumed = 0;
        const int parsed_port = std::stoi(port, &consumed);
        if (consumed != port.size() || parsed_port < 1 || parsed_port > 65535)
        {
            throw std::runtime_error("MONEYMATE_PORT must be between 1 and 65535");
        }
        config.port = static_cast<unsigned short>(parsed_port);
        if (config.jwt_secret.size() < 32)
        {
            throw std::runtime_error("MONEYMATE_JWT_SECRET must contain at least 32 characters");
        }
        return config;
    }

} // namespace moneymate
