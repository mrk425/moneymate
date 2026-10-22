/*
This file Reads, creates, and updates users in SQLite

It converts stored preferences to and from JSON and builds API user objects without password hashes
*/

#include "moneymate/UserRepository.h"

#include "moneymate/Database.h"

#include <drogon/orm/Result.h>

#include <sstream>
#include <stdexcept>

namespace moneymate
{
    namespace
    {

        UserRecord fromRow(const drogon::orm::Row &row)
        {
            // Preferences are stored as JSON text in SQLite but exposed as a JSON object.
            Json::CharReaderBuilder reader;
            Json::Value preferences;
            std::string errors;
            const std::string raw = row["preferences"].as<std::string>();
            std::istringstream input(raw);
            if (!Json::parseFromStream(reader, input, &preferences, &errors) || !preferences.isObject())
            {
                throw std::runtime_error("Stored preferences are invalid JSON");
            }
            return {row["id"].as<std::int64_t>(),
                    row["name"].as<std::string>(),
                    row["email"].as<std::string>(),
                    row["username"].as<std::string>(),
                    row["password_hash"].as<std::string>(),
                    preferences,
                    row["created_at"].as<std::string>()};
        }

        std::string serialize(const Json::Value &value)
        {
            Json::StreamWriterBuilder writer;
            writer["indentation"] = "";
            return Json::writeString(writer, value);
        }

    } // namespace

    std::optional<UserRecord> UserRepository::findByEmail(const std::string &email) const
    {
        const auto rows = Database::instance().client()->execSqlSync(
            "SELECT id, name, email, username, password_hash, preferences, created_at FROM users WHERE email = ?", email);
        if (rows.empty())
            return std::nullopt;
        return fromRow(rows[0]);
    }

    std::optional<UserRecord> UserRepository::findByUsername(const std::string &username) const
    {
        const auto rows = Database::instance().client()->execSqlSync(
            "SELECT id, name, email, username, password_hash, preferences, created_at "
            "FROM users WHERE username = ? COLLATE NOCASE",
            username);
        if (rows.empty())
            return std::nullopt;
        return fromRow(rows[0]);
    }

    std::optional<UserRecord> UserRepository::findById(std::int64_t id) const
    {
        const auto rows = Database::instance().client()->execSqlSync(
            "SELECT id, name, email, username, password_hash, preferences, created_at FROM users WHERE id = ?", id);
        if (rows.empty())
            return std::nullopt;
        return fromRow(rows[0]);
    }

    UserRecord UserRepository::create(const std::string &name, const std::string &email,
                                      const std::string &password_hash,
                                      const std::optional<std::string> &username) const
    {
        auto transaction = Database::instance().transaction();
        try
        {
            const auto next = transaction->execSqlSync("SELECT COALESCE(MAX(id), 0) + 1 AS id FROM users");
            const auto id = next[0]["id"].as<std::int64_t>();
            const std::string effective_username = username ? *username : "user_" + std::to_string(id);
            transaction->execSqlSync(
                "INSERT INTO users(id, name, email, username, password_hash, preferences, created_at) "
                "VALUES (?, ?, ?, ?, ?, '{}', strftime('%Y-%m-%dT%H:%M:%SZ', 'now'))",
                id, name, email, effective_username, password_hash);
            const auto rows = transaction->execSqlSync(
                "SELECT id, name, email, username, password_hash, preferences, created_at FROM users WHERE id = ?", id);
            return fromRow(rows[0]);
        }
        catch (...)
        {
            transaction->rollback();
            throw;
        }
    }

    UserRecord UserRepository::updateProfile(std::int64_t id, const std::string &name,
                                             const std::string &username,
                                             const Json::Value &preferences) const
    {
        Database::instance().client()->execSqlSync(
            "UPDATE users SET name = ?, username = ?, preferences = ? WHERE id = ?",
            name, username, serialize(preferences), id);
        return *findById(id);
    }

    Json::Value publicUser(const UserRecord &user)
    {
        // Centralize the public shape so password_hash never enters an API response.
        Json::Value value(Json::objectValue);
        value["id"] = Json::Int64(user.id);
        value["name"] = user.name;
        value["email"] = user.email;
        value["username"] = user.username;
        value["preferences"] = user.preferences;
        value["created_at"] = user.created_at;
        return value;
    }

} // namespace moneymate
