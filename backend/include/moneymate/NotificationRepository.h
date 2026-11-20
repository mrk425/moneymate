#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace moneymate {

struct NotificationRecord {
    std::int64_t id;
    std::int64_t user_id;
    std::string type;
    std::string message;
    bool is_read;
    std::string created_at;
    std::optional<std::string> dedupe_key;
};

class NotificationRepository {
  public:
    NotificationRecord create(std::int64_t user_id,
                              const std::string& type,
                              const std::string& message,
                              const std::optional<std::string>& dedupe_key = std::nullopt) const;
    std::vector<NotificationRecord> listForUser(std::int64_t user_id,
                                                std::int64_t page,
                                                std::int64_t page_size) const;
    std::optional<NotificationRecord> markRead(std::int64_t user_id,
                                               std::int64_t notification_id) const;
    bool hasDedupeKey(const std::string& dedupe_key) const;
};

}  // namespace moneymate
