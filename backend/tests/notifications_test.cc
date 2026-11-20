#include "moneymate/Database.h"
#include "moneymate/Errors.h"
#include "moneymate/NotificationRepository.h"
#include "moneymate/NotificationService.h"

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

#include <unistd.h>

namespace {
void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}
void insertUser(std::int64_t id) {
    moneymate::Database::instance().client()->execSqlSync(
        "INSERT INTO users(id, name, email, username, password_hash, preferences, created_at) "
        "VALUES (?, 'User', ?, ?, 'unused', '{}', strftime('%Y-%m-%dT%H:%M:%SZ', 'now'))",
        id, "notify" + std::to_string(id) + "@example.com", "notify_" + std::to_string(id));
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-notifications-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    try {
        moneymate::Database::instance().initialize(directory / "test.sqlite3", argv[1]);
        insertUser(1);
        insertUser(2);
        moneymate::NotificationService service;
        const auto first = service.createForUser(1, "group_invite", "Join Apartment");
        const auto deduped = service.createForUser(1, "budget_80_percent", "First", "same-key");
        const auto same = service.createForUser(1, "budget_80_percent", "Second", "same-key");
        service.createForUser(2, "group_invite", "Private");
        require(deduped["id"] == same["id"] && same["message"].asString() == "First",
                "dedupe key created a duplicate");
        const auto page = service.list(1, 1, 1);
        require(page["items"].size() == 1 && page["items"][0]["id"] == deduped["id"],
                "notification pagination or ordering failed");
        require(service.list(2, 1, 50)["items"].size() == 1, "notifications leaked users");
        const auto read = service.markRead(1, first["id"].asInt64());
        require(read["is_read"].asBool(), "mark read failed");
        require(service.markRead(1, first["id"].asInt64())["is_read"].asBool(),
                "mark read is not idempotent");
        try {
            service.markRead(2, first["id"].asInt64());
            throw std::runtime_error("another user marked a notification read");
        } catch (const moneymate::DomainError& error) {
            require(error.status() == drogon::k404NotFound && error.code() == "notification_not_found",
                    "wrong ownership error");
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        std::filesystem::remove_all(directory);
        return 1;
    }
    std::filesystem::remove_all(directory);
    return 0;
}
