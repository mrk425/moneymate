#pragma once

#include <json/json.h>

#include <cstdint>
#include <optional>
#include <string>

namespace moneymate {

class NotificationService {
  public:
    Json::Value createForUser(std::int64_t user_id,
                              const std::string& type,
                              const std::string& message,
                              const std::optional<std::string>& dedupe_key = std::nullopt) const;
    Json::Value list(std::int64_t user_id, std::int64_t page, std::int64_t page_size) const;
    Json::Value markRead(std::int64_t user_id, std::int64_t notification_id) const;
};

}  // namespace moneymate
