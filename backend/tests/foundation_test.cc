/*
Test file checks the following core functions

- database migrations and foreign key enforcement
- validation of integer amounts in cents
- bcrypt password verification
- JWT creation and verification

Uses temporary SQLite databse to do so
*/

#include "moneymate/Database.h"
#include "moneymate/Password.h"
#include "moneymate/Token.h"
#include "moneymate/Validation.h"

#include <filesystem>
#include <iostream>
#include <stdexcept>

#include <unistd.h>

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-foundation-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    try
    {
        const auto db_path = directory / "test.sqlite3";
        auto &db = moneymate::Database::instance();
        db.initialize(db_path, argv[1]);
        const auto pragma = db.client()->execSqlSync("PRAGMA foreign_keys");
        if (pragma.empty() || pragma[0][0].as<int>() != 1)
            throw std::runtime_error("foreign keys off");
        bool foreign_key_failed = false;
        try
        {
            db.client()->execSqlSync("INSERT INTO group_members(group_id, user_id) VALUES (999, 999)");
        }
        catch (const std::exception &)
        {
            foreign_key_failed = true;
        }
        if (!foreign_key_failed)
            throw std::runtime_error("foreign key was not enforced");
        if (moneymate::positiveCents(Json::Value(Json::Int64(42)), "amount_cents") != 42)
        {
            throw std::runtime_error("integer cents failed");
        }
        bool fractional_failed = false;
        try
        {
            moneymate::positiveCents(Json::Value(1.5), "amount_cents");
        }
        catch (const std::exception &)
        {
            fractional_failed = true;
        }
        if (!fractional_failed)
            throw std::runtime_error("fractional money accepted");
        bool overflowing_failed = false;
        try
        {
            moneymate::positiveCents(Json::Value(Json::UInt64{9223372036854775808ULL}), "amount_cents");
        }
        catch (const std::exception &)
        {
            overflowing_failed = true;
        }
        if (!overflowing_failed)
            throw std::runtime_error("overflowing money accepted");
        if (moneymate::validateUsername(" Taylor_7 ") != "taylor_7")
            throw std::runtime_error("username normalization failed");
        bool reserved_username_failed = false;
        try
        {
            moneymate::validateUsername("user_42");
        }
        catch (const std::exception &)
        {
            reserved_username_failed = true;
        }
        if (!reserved_username_failed || moneymate::validateUsername("user_42", true) != "user_42")
            throw std::runtime_error("generated username reservation failed");
        const auto hash = moneymate::hashPassword("a strong test password");
        if (!moneymate::verifyPassword("a strong test password", hash) ||
            moneymate::verifyPassword("the wrong password", hash))
        {
            throw std::runtime_error("bcrypt verification failed");
        }
        auto &tokens = moneymate::TokenService::instance();
        tokens.initialize("0123456789abcdef0123456789abcdef");
        if (tokens.verify(tokens.issue(42)) != 42)
            throw std::runtime_error("JWT round trip failed");
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        std::filesystem::remove_all(directory);
        return 1;
    }
    std::filesystem::remove_all(directory);
    return 0;
}
