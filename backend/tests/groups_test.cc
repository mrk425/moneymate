/*
This file tests group repository behavior the tests include:
- creator membership
- duplicate group
- names
- pagination
- group isolation
- rollback when membership insertion fails
*/

#include "moneymate/Database.h"
#include "moneymate/GroupRepository.h"

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

#include <unistd.h>

namespace
{
    void require(bool condition, const std::string &message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    void insertUser(std::int64_t id, const std::string &name, const std::string &email,
                    const std::string &username)
    {
        moneymate::Database::instance().client()->execSqlSync(
            "INSERT INTO users(id, name, email, username, password_hash, preferences, created_at) "
            "VALUES (?, ?, ?, ?, 'unused', '{}', strftime('%Y-%m-%dT%H:%M:%SZ', 'now'))",
            id, name, email, username);
    }
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-groups-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    try
    {
        auto &database = moneymate::Database::instance();
        database.initialize(directory / "test.sqlite3", argv[1]);
        insertUser(1, "Owner", "owner@example.com", "owner");
        insertUser(2, "Other", "other@example.com", "other");
        insertUser(3, "Rollback", "rollback@example.com", "rollback");

        moneymate::GroupRepository groups;
        const auto first = groups.create("Shared", 1);
        const auto second = groups.create("Shared", 1);
        const auto unrelated = groups.create("Unrelated", 2);
        require(groups.hasMember(first.id, 1), "creator was not added as a member");
        require(first.name == second.name, "duplicate group names should be allowed");

        const auto page_one = groups.listForUser(1, 1, 1);
        const auto page_two = groups.listForUser(1, 2, 1);
        require(page_one.size() == 1 && page_one[0].id == second.id, "first page ordering failed");
        require(page_two.size() == 1 && page_two[0].id == first.id, "second page ordering failed");
        for (const auto &group : groups.listForUser(1, 1, 50))
            require(group.id != unrelated.id, "group list leaked an unrelated group");

        database.client()->execSqlSync(
            "CREATE TRIGGER fail_creator_membership BEFORE INSERT ON group_members "
            "WHEN NEW.user_id = 3 BEGIN SELECT RAISE(ABORT, 'forced membership failure'); END");
        bool creation_failed = false;
        try
        {
            groups.create("Must Roll Back", 3);
        }
        catch (const std::exception &)
        {
            creation_failed = true;
        }
        require(creation_failed, "forced membership insert did not fail");
        const auto rows = database.client()->execSqlSync(
            "SELECT count(*) AS count FROM groups WHERE name = 'Must Roll Back'");
        require(rows[0]["count"].as<int>() == 0, "failed creation left a group row behind");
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
