#pragma once

#include <drogon/orm/DbClient.h>

#include <filesystem>
#include <memory>

namespace moneymate {

class Database {
  public:
    static Database& instance();
    void initialize(const std::filesystem::path& db_path,
                    const std::filesystem::path& migrations_dir);
    drogon::orm::DbClientPtr client();
    std::shared_ptr<drogon::orm::Transaction> transaction();

  private:
    drogon::orm::DbClientPtr client_;
};

}  // namespace moneymate
