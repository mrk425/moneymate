#include "moneymate/BalanceService.h"
#include "moneymate/Database.h"
#include "moneymate/Errors.h"
#include "moneymate/ExpenseService.h"
#include "moneymate/GroupRepository.h"
#include "moneymate/GroupService.h"
#include "moneymate/SettlementService.h"
#include "moneymate/Validation.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include <unistd.h>

namespace
{
    void require(bool condition, const std::string &message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    void insertUser(std::int64_t id, const std::string &name)
    {
        moneymate::Database::instance().client()->execSqlSync(
            "INSERT INTO users(id, name, email, username, password_hash, preferences, created_at) "
            "VALUES (?, ?, ?, ?, 'unused', '{}', strftime('%Y-%m-%dT%H:%M:%SZ', 'now'))",
            id, name, "user" + std::to_string(id) + "@example.com", "person_" + std::to_string(id));
    }

    void expectError(const std::function<void()> &operation,
                     drogon::HttpStatusCode status,
                     const std::string &code)
    {
        try
        {
            operation();
        }
        catch (const moneymate::DomainError &error)
        {
            require(error.status() == status, "unexpected error status for " + code);
            require(error.code() == code, "unexpected error code: " + error.code());
            return;
        }
        throw std::runtime_error("expected error was not thrown: " + code);
    }

    Json::Value nameJson(const std::string &name)
    {
        Json::Value json(Json::objectValue);
        json["name"] = name;
        return json;
    }

    std::vector<std::int64_t> memberIds(std::int64_t group_id)
    {
        std::vector<std::int64_t> ids;
        for (const auto &member : moneymate::GroupRepository().listMembers(group_id))
            ids.push_back(member.id);
        return ids;
    }

    // Net balance per current member, after checking that they sum to zero.
    std::map<std::int64_t, std::int64_t> balances(std::int64_t requester, std::int64_t group_id)
    {
        std::map<std::int64_t, std::int64_t> result;
        std::int64_t total = 0;
        // Keep the response alive: in C++20 a range-for over a member of a temporary dangles.
        const auto response = moneymate::BalanceService().list(requester, group_id);
        for (const auto &item : response["items"])
        {
            result[item["user_id"].asInt64()] = item["net_cents"].asInt64();
            total += item["net_cents"].asInt64();
        }
        require(total == 0, "group balances do not sum to zero");
        return result;
    }

    void settle(std::int64_t group_id, std::int64_t from, std::int64_t to, std::int64_t amount)
    {
        moneymate::SettlementService().create(from, group_id,
                                              moneymate::SettlementCreateInput{from, to, amount});
    }
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-group-leave-rename-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    try
    {
        moneymate::Database::instance().initialize(directory / "test.sqlite3", argv[1]);
        for (std::int64_t id = 1; id <= 6; ++id)
            insertUser(id, "Person " + std::to_string(id));

        // Owner 1 adds members in the order 4, 2, 3, so join order differs from user_id order.
        moneymate::GroupRepository groups;
        const auto group = groups.create("Cabin Trip", 1);
        groups.addMember(group.id, 4);
        groups.addMember(group.id, 2);
        groups.addMember(group.id, 3);
        moneymate::GroupService service;

        // ---- Rename -------------------------------------------------------------------------
        // Any member can rename, not just the owner; the name is trimmed like on create.
        auto renamed = service.rename(2, group.id, moneymate::validateGroupCreate(nameJson("  Ski Trip  ")));
        require(renamed["id"].asInt64() == group.id && renamed["name"].asString() == "Ski Trip",
                "rename response is wrong");
        require(renamed["created_by_user_id"].asInt64() == 1, "rename changed the owner");
        require(renamed["created_at"].asString() == group.created_at, "rename changed created_at");
        require(groups.findById(group.id)->name == "Ski Trip", "rename was not stored");
        require(service.get(3, group.id)["name"].asString() == "Ski Trip",
                "other members do not see the new name");

        expectError([] { moneymate::validateGroupCreate(nameJson("   ")); },
                    drogon::k400BadRequest, "invalid_name");
        expectError([] { moneymate::validateGroupCreate(nameJson(std::string(101, 'x'))); },
                    drogon::k400BadRequest, "invalid_name");
        expectError([&] { service.rename(5, group.id, {"Hijacked"}); },
                    drogon::k403Forbidden, "not_group_member");
        expectError([&] { service.rename(1, 999999, {"Nowhere"}); },
                    drogon::k404NotFound, "group_not_found");
        require(groups.findById(group.id)->name == "Ski Trip", "a rejected rename was stored");

        // ---- Leaving needs a zero balance ---------------------------------------------------
        // Owner 1 pays 4.00 split four ways: 1 is owed 3.00, everyone else owes 1.00.
        const auto expense = moneymate::ExpenseService().create(
            1, group.id,
            moneymate::ExpenseCreateInput{"Groceries", "", 400, 1, {{1, 100}, {2, 100}, {3, 100}, {4, 100}}});
        const auto expense_id = expense["id"].asInt64();
        require(balances(1, group.id) == std::map<std::int64_t, std::int64_t>{{1, 300}, {2, -100}, {3, -100}, {4, -100}},
                "starting balances are wrong");

        expectError([&] { service.leave(2, group.id); }, drogon::k409Conflict, "balance_not_settled");
        expectError([&] { service.leave(1, group.id); }, drogon::k409Conflict, "balance_not_settled");
        require(memberIds(group.id).size() == 4, "a refused leave removed a member");

        // Member 2 settles up, then leaves. Not the owner, so ownership stays with 1.
        settle(group.id, 2, 1, 100);
        auto left = service.leave(2, group.id);
        require(left["group_id"].asInt64() == group.id && left["user_id"].asInt64() == 2 &&
                    left["new_owner_user_id"].isNull(),
                "leave response is wrong");
        require(!groups.hasMember(group.id, 2), "member 2 is still in the group");
        require(groups.findById(group.id)->created_by_user_id == 1, "owner changed when a member left");
        require(balances(1, group.id) == std::map<std::int64_t, std::int64_t>{{1, 200}, {3, -100}, {4, -100}},
                "balances after leaving are wrong");

        // Someone who left loses access and can't leave twice.
        expectError([&] { service.get(2, group.id); }, drogon::k403Forbidden, "not_group_member");
        expectError([&] { service.leave(2, group.id); }, drogon::k403Forbidden, "not_group_member");
        expectError([&] { service.leave(5, group.id); }, drogon::k403Forbidden, "not_group_member");
        expectError([&] { service.leave(1, 999999); }, drogon::k404NotFound, "group_not_found");

        // ---- Old expenses that include someone who left can't be edited ----------------------
        // Dropping member 2 from this split would give them a balance that nobody could settle.
        expectError(
            [&]
            {
                moneymate::ExpenseService().update(
                    1, group.id, expense_id,
                    moneymate::ExpenseCreateInput{"Groceries", "", 400, 1, {{1, 200}, {3, 100}, {4, 100}}});
            },
            drogon::k409Conflict, "expense_has_former_member");
        // New expenses can't include them either (existing rule).
        expectError(
            [&]
            {
                moneymate::ExpenseService().create(
                    1, group.id, moneymate::ExpenseCreateInput{"Taxi", "", 200, 1, {{1, 100}, {2, 100}}});
            },
            drogon::k422UnprocessableEntity, "participant_not_group_member");
        // Expenses that only involve current members can still be edited.
        const auto taxi = moneymate::ExpenseService().create(
            3, group.id, moneymate::ExpenseCreateInput{"Taxi", "", 200, 3, {{3, 100}, {4, 100}}});
        moneymate::ExpenseService().update(
            3, group.id, taxi["id"].asInt64(),
            moneymate::ExpenseCreateInput{"Taxi home", "", 300, 3, {{3, 150}, {4, 150}}});
        require(balances(1, group.id) == std::map<std::int64_t, std::int64_t>{{1, 200}, {3, 50}, {4, -250}},
                "balances after editing are wrong");

        // ---- The owner leaving hands ownership to the earliest-joined member ----------------
        settle(group.id, 4, 1, 200);
        settle(group.id, 4, 3, 50);
        require(balances(1, group.id) == std::map<std::int64_t, std::int64_t>{{1, 0}, {3, 0}, {4, 0}},
                "everyone should be settled");
        left = service.leave(1, group.id);
        // 4 joined before 3, even though 3 has the lower user_id.
        require(left["new_owner_user_id"].asInt64() == 4, "ownership did not go to the earliest member");
        require(groups.findById(group.id)->created_by_user_id == 4, "new owner was not stored");
        require(memberIds(group.id) == std::vector<std::int64_t>{4, 3}, "members after owner left are wrong");
        // The new owner can do owner-only things; the old owner can't do anything.
        service.addMember(4, group.id, moneymate::validateMemberLookup([]
                                                                       {
                                                                           Json::Value json(Json::objectValue);
                                                                           json["username"] = "person_6";
                                                                           return json;
                                                                       }()));
        require(groups.hasMember(group.id, 6), "new owner could not add a member");
        expectError([&] { service.rename(1, group.id, {"Old owner"}); },
                    drogon::k403Forbidden, "not_group_member");
        require(balances(4, group.id) == std::map<std::int64_t, std::int64_t>{{3, 0}, {4, 0}, {6, 0}},
                "balances after owner left are wrong");

        // ---- The last member can't leave ---------------------------------------------------
        service.leave(6, group.id);
        service.leave(3, group.id);
        require(memberIds(group.id) == std::vector<std::int64_t>{4}, "only member 4 should remain");
        expectError([&] { service.leave(4, group.id); }, drogon::k409Conflict, "last_member_cannot_leave");
        require(groups.hasMember(group.id, 4), "the last member was removed");

        // ---- Someone who left can be added back with their old (zero) balance ---------------
        groups.addMember(group.id, 2);
        require(balances(4, group.id) == std::map<std::int64_t, std::int64_t>{{2, 0}, {4, 0}},
                "re-added member's balance is wrong");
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
