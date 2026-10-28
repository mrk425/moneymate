#include "moneymate/BalanceService.h"
#include "moneymate/Database.h"
#include "moneymate/Errors.h"
#include "moneymate/ExpenseService.h"
#include "moneymate/GroupRepository.h"
#include "moneymate/SettlementRepository.h"
#include "moneymate/SettlementService.h"
#include "moneymate/Validation.h"

#include <filesystem>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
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

    void insertUser(std::int64_t id, const std::string &name)
    {
        moneymate::Database::instance().client()->execSqlSync(
            "INSERT INTO users(id, name, email, username, password_hash, preferences, created_at) "
            "VALUES (?, ?, ?, ?, 'unused', '{}', strftime('%Y-%m-%dT%H:%M:%SZ', 'now'))",
            id, name, "user" + std::to_string(id) + "@example.com", "person_" + std::to_string(id));
    }

    Json::Value settlementJson(std::int64_t from, std::int64_t to, const Json::Value &amount)
    {
        Json::Value json(Json::objectValue);
        json["from_user_id"] = Json::Int64(from);
        json["to_user_id"] = Json::Int64(to);
        json["amount_cents"] = amount;
        return json;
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

    // Net balance per user, after checking that the group's balances sum to zero.
    std::map<std::int64_t, std::int64_t> balances(std::int64_t requester, std::int64_t group_id)
    {
        const auto response = moneymate::BalanceService().list(requester, group_id);
        std::map<std::int64_t, std::int64_t> result;
        std::int64_t total = 0;
        for (const auto &item : response["items"])
        {
            const auto net = item["net_cents"].asInt64();
            require(net == item["paid_cents"].asInt64() - item["share_cents"].asInt64() +
                               item["settlements_sent_cents"].asInt64() -
                               item["settlements_received_cents"].asInt64(),
                    "net balance does not match its components");
            result[item["user_id"].asInt64()] = net;
            total += net;
        }
        require(total == 0, "group balances do not sum to zero");
        return result;
    }

    // Every column of every expense and split row, used to prove settlements never touch them.
    std::string ledgerSnapshot()
    {
        const auto rows = moneymate::Database::instance().client()->execSqlSync(
            "SELECT "
            "(SELECT COALESCE(group_concat(r, ';'), '') FROM ("
            "  SELECT quote(id) || '|' || quote(group_id) || '|' || quote(paid_by) || '|' || "
            "  quote(title) || '|' || quote(description) || '|' || quote(amount_cents) || '|' || "
            "  quote(receipt_path) || '|' || quote(created_at) AS r FROM expenses ORDER BY id)) "
            "|| '#' || "
            "(SELECT COALESCE(group_concat(r, ';'), '') FROM ("
            "  SELECT quote(expense_id) || '|' || quote(user_id) || '|' || "
            "  quote(share_amount_cents) AS r FROM expense_splits ORDER BY expense_id, user_id)) "
            "AS snapshot");
        return rows[0]["snapshot"].as<std::string>();
    }
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-balances-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    try
    {
        auto &database = moneymate::Database::instance();
        database.initialize(directory / "test.sqlite3", argv[1]);
        for (std::int64_t id = 1; id <= 4; ++id)
            insertUser(id, "Person " + std::to_string(id));

        moneymate::GroupRepository groups;
        const auto group = groups.create("Shared", 1);
        groups.addMember(group.id, 2);
        groups.addMember(group.id, 3);
        const auto unrelated_group = groups.create("Unrelated", 4);

        // All member balances start at zero, one item per member.
        auto initial = moneymate::BalanceService().list(1, group.id);
        require(initial["group_id"].asInt64() == group.id, "balance group_id mismatch");
        require(initial["items"].size() == 3, "expected one balance item per member");
        for (const auto &item : initial["items"])
        {
            require(item["net_cents"].asInt64() == 0 && item["paid_cents"].asInt64() == 0 &&
                        item["share_cents"].asInt64() == 0,
                    "initial balances were not zero");
            require(item.isMember("username") && item.isMember("name"), "balance item lacks user details");
        }

        // User 1 pays 100 split 34/33/33; user 2 pays 60 split 30/30 with user 1.
        moneymate::ExpenseService().create(
            1, group.id, moneymate::ExpenseCreateInput{"Dinner", "", 100, 1, {{1, 34}, {2, 33}, {3, 33}}});
        moneymate::ExpenseService().create(
            2, group.id, moneymate::ExpenseCreateInput{"Taxi", "", 60, 2, {{1, 30}, {2, 30}}});
        auto net = balances(1, group.id);
        require(net[1] == 36 && net[2] == -3 && net[3] == -33, "expense balances are wrong");
        require(balances(2, group.id) == net, "members saw different balances");

        // Expenses in another group never leak into this group's balances.
        moneymate::ExpenseService().create(
            4, unrelated_group.id, moneymate::ExpenseCreateInput{"Solo", "", 500, 4, {{4, 500}}});
        require(balances(1, group.id) == net, "another group's expense changed balances");

        const auto before_settlement = ledgerSnapshot();

        // User 3 pays user 1 back 33: user 3 is settled, user 1 is owed 33 less.
        const auto settlement = moneymate::SettlementService().create(
            3, group.id, moneymate::validateSettlementCreate(settlementJson(3, 1, Json::Int64(33))));
        require(settlement["id"].asInt64() > 0 && settlement["group_id"].asInt64() == group.id &&
                    settlement["from_user_id"].asInt64() == 3 &&
                    settlement["to_user_id"].asInt64() == 1 &&
                    settlement["amount_cents"].asInt64() == 33 && settlement["created_at"].isString(),
                "settlement response is wrong");
        net = balances(1, group.id);
        require(net[1] == 3 && net[2] == -3 && net[3] == 0, "settlement moved balances the wrong way");

        const auto detail = moneymate::BalanceService().list(1, group.id);
        for (const auto &item : detail["items"])
        {
            const auto user_id = item["user_id"].asInt64();
            require(item["settlements_received_cents"].asInt64() == (user_id == 1 ? 33 : 0),
                    "settlements_received_cents is wrong");
            require(item["settlements_sent_cents"].asInt64() == (user_id == 3 ? 33 : 0),
                    "settlements_sent_cents is wrong");
        }

        // Overpaying is allowed and flips the direction of the balance.
        moneymate::SettlementService().create(
            2, group.id, moneymate::validateSettlementCreate(settlementJson(2, 1, Json::Int64(10))));
        net = balances(3, group.id);
        require(net[1] == -7 && net[2] == 7 && net[3] == 0, "overpayment balances are wrong");

        require(ledgerSnapshot() == before_settlement, "settlements modified expense or split rows");

        // Validation failures.
        expectError([] { moneymate::validateSettlementCreate(settlementJson(1, 1, Json::Int64(10))); },
                    drogon::k422UnprocessableEntity, "self_settlement");
        for (const Json::Value amount : {Json::Value(0), Json::Value(-1), Json::Value(1.5),
                                         Json::Value("10"), Json::Value(true)})
        {
            expectError([&] { moneymate::validateSettlementCreate(settlementJson(1, 2, amount)); },
                        drogon::k400BadRequest, "invalid_money");
        }
        auto invalid = settlementJson(1, 2, Json::Int64(10));
        invalid["from_user_id"] = "1";
        expectError([&] { moneymate::validateSettlementCreate(invalid); },
                    drogon::k400BadRequest, "invalid_user_id");
        invalid = settlementJson(1, 2, Json::Int64(10));
        invalid.removeMember("to_user_id");
        expectError([&] { moneymate::validateSettlementCreate(invalid); },
                    drogon::k400BadRequest, "invalid_user_id");
        invalid = settlementJson(1, 2, Json::Int64(10));
        invalid.removeMember("amount_cents");
        expectError([&] { moneymate::validateSettlementCreate(invalid); },
                    drogon::k400BadRequest, "invalid_money");
        invalid = settlementJson(1, 2, Json::Int64(10));
        invalid["note"] = "extra";
        expectError([&] { moneymate::validateSettlementCreate(invalid); },
                    drogon::k400BadRequest, "unknown_field");

        // Authorization and membership failures.
        const moneymate::SettlementCreateInput valid{1, 2, 10};
        expectError([&] { moneymate::SettlementService().create(4, group.id, {4, 1, 10}); },
                    drogon::k403Forbidden, "not_group_member");
        expectError([&] { moneymate::SettlementService().create(1, 999999, valid); },
                    drogon::k404NotFound, "group_not_found");
        expectError([&] { moneymate::SettlementService().create(1, group.id, {4, 1, 10}); },
                    drogon::k422UnprocessableEntity, "from_user_not_group_member");
        expectError([&] { moneymate::SettlementService().create(1, group.id, {1, 4, 10}); },
                    drogon::k422UnprocessableEntity, "to_user_not_group_member");
        expectError([&] { moneymate::SettlementService().create(1, group.id, {2, 3, 10}); },
                    drogon::k422UnprocessableEntity, "sender_mismatch");
        expectError([&] { moneymate::BalanceService().list(4, group.id); },
                    drogon::k403Forbidden, "not_group_member");
        expectError([&] { moneymate::BalanceService().list(1, 999999); },
                    drogon::k404NotFound, "group_not_found");

        const auto settlement_count = database.client()->execSqlSync(
            "SELECT count(*) AS count FROM settlements WHERE group_id = ?", group.id);
        require(settlement_count[0]["count"].as<int>() == 2, "rejected settlements were stored");
        require(ledgerSnapshot() == before_settlement, "rejected settlements modified ledger rows");

        // Net balance arithmetic refuses to overflow instead of wrapping.
        constexpr auto max = std::numeric_limits<std::int64_t>::max();
        bool overflowed = false;
        try
        {
            moneymate::netBalanceCents({1, "u", "U", max, 0, 0, 1});
        }
        catch (const std::overflow_error &)
        {
            overflowed = true;
        }
        require(overflowed, "net balance overflow was not detected");
        require(moneymate::netBalanceCents({1, "u", "U", max, max, 2, 5}) == 3,
                "large balances were not calculated exactly");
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
