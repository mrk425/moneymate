#pragma once

#include <json/json.h>

#include <cstdint>
#include <optional>
#include <string>

namespace moneymate {

struct UserRecord {
    std::int64_t id;
    std::string name;
    std::string email;
    std::string username;
    std::string password_hash;
    Json::Value preferences;
    std::string created_at;
};

class UserRepository {
  public:
    std::optional<UserRecord> findByEmail(const std::string& email) const;
    std::optional<UserRecord> findByUsername(const std::string& username) const;
    std::optional<UserRecord> findById(std::int64_t id) const;
    UserRecord create(const std::string& name, const std::string& email,
                      const std::string& password_hash,
                      const std::optional<std::string>& username) const;
    UserRecord updateProfile(std::int64_t id, const std::string& name,
                             const std::string& username,
                             const Json::Value& preferences) const;
};

Json::Value publicUser(const UserRecord& user);

}  // namespace moneymate
