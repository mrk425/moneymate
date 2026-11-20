#include "moneymate/NotificationRepository.h"

#include "moneymate/Database.h"

namespace moneymate {
namespace {

constexpr const char* kColumns =
    "id, user_id, type, message, is_read, created_at, dedupe_key";

NotificationRecord recordFromRow(const drogon::orm::Row& row) {
    return {row["id"].as<std::int64_t>(),
            row["user_id"].as<std::int64_t>(),
            row["type"].as<std::string>(),
            row["message"].as<std::string>(),
            row["is_read"].as<int>() != 0,
            row["created_at"].as<std::string>(),
            row["dedupe_key"].isNull()
                ? std::optional<std::string>{}
                : std::optional<std::string>{row["dedupe_key"].as<std::string>()}};
}

}  // namespace

NotificationRecord NotificationRepository::create(
    std::int64_t user_id,
    const std::string& type,
    const std::string& message,
    const std::optional<std::string>& dedupe_key) const {
    const auto client = Database::instance().client();
    if (!dedupe_key) {
        const auto rows = client->execSqlSync(
            std::string("INSERT INTO notifications(user_id, type, message, created_at) "
                        "VALUES (?, ?, ?, strftime('%Y-%m-%dT%H:%M:%SZ', 'now')) RETURNING ") +
                kColumns,
            user_id, type, message);
        return recordFromRow(rows[0]);
    }
    const auto rows = client->execSqlSync(
        std::string("INSERT INTO notifications(user_id, type, message, created_at, dedupe_key) "
                    "VALUES (?, ?, ?, strftime('%Y-%m-%dT%H:%M:%SZ', 'now'), ?) "
                    "ON CONFLICT(dedupe_key) DO NOTHING RETURNING ") +
            kColumns,
        user_id, type, message, *dedupe_key);
    if (!rows.empty()) return recordFromRow(rows[0]);
    const auto existing = client->execSqlSync(
        std::string("SELECT ") + kColumns + " FROM notifications WHERE dedupe_key = ?",
        *dedupe_key);
    return recordFromRow(existing[0]);
}

std::vector<NotificationRecord> NotificationRepository::listForUser(
    std::int64_t user_id, std::int64_t page, std::int64_t page_size) const {
    const auto offset = (page - 1) * page_size;
    const auto rows = Database::instance().client()->execSqlSync(
        std::string("SELECT ") + kColumns +
            " FROM notifications WHERE user_id = ? ORDER BY created_at DESC, id DESC LIMIT ? OFFSET ?",
        user_id, page_size, offset);
    std::vector<NotificationRecord> records;
    records.reserve(rows.size());
    for (const auto& row : rows) records.push_back(recordFromRow(row));
    return records;
}

std::optional<NotificationRecord> NotificationRepository::markRead(
    std::int64_t user_id, std::int64_t notification_id) const {
    const auto rows = Database::instance().client()->execSqlSync(
        std::string("UPDATE notifications SET is_read = 1 WHERE id = ? AND user_id = ? RETURNING ") +
            kColumns,
        notification_id, user_id);
    if (rows.empty()) return std::nullopt;
    return recordFromRow(rows[0]);
}

bool NotificationRepository::hasDedupeKey(const std::string& dedupe_key) const {
    const auto rows = Database::instance().client()->execSqlSync(
        "SELECT 1 FROM notifications WHERE dedupe_key = ? LIMIT 1", dedupe_key);
    return !rows.empty();
}

}  // namespace moneymate
