#pragma once

#include <filesystem>
#include <string>

namespace moneymate {

struct Config {
    std::filesystem::path db_path;
    std::filesystem::path upload_dir;
    std::filesystem::path migrations_dir;
    std::filesystem::path paddle_ocr_dir;
    std::filesystem::path scan_dir;
    std::string jwt_secret;
    std::string zerobounce_api_key;
    std::string zerobounce_url;
    std::string bind_host;
    unsigned short port;

    static Config fromEnvironment(const std::filesystem::path& executable);
};

}  // namespace moneymate
