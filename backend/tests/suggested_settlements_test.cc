#include "moneymate/BalanceService.h"
#include "moneymate/Database.h"
#include "moneymate/Errors.h"
#include "moneymate/ExpenseService.h"
#include "moneymate/GroupRepository.h"
#include "moneymate/SettlementService.h"
#include "moneymate/Validation.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include <unistd.h>

namespace
{
    using moneymate::MemberNetBalance;
    using moneymate::SuggestedPayment;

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

    bool samePayments(const std::vector<SuggestedPayment> &actual,
                      const std::vector<SuggestedPayment> &expected)
    {
        if (actual.size() != expected.size())
            return false;
        for (std::size_t i = 0; i < actual.size(); ++i)
        {
            if (actual[i].from_user_id != expected[i].from_user_id ||
                actual[i].to_user_id != expected[i].to_user_id ||
                actual[i].amount_cents != expected[i].amount_cents)
                return false;
        }
        return true;
    }

    // The rules every plan must follow, whatever the balances are.
    void requireValidPlan(const std::vector<MemberNetBalance> &balances,
                          const std::vector<SuggestedPayment> &payments,
                          const std::string &label)
    {
        std::map<std::int64_t, std::int64_t> remaining;
        std::size_t non_zero = 0;
        for (const auto &balance : balances)
        {
            remaining[balance.user_id] = balance.net_cents;
            if (balance.net_cents != 0)
                ++non_zero;
        }
        for (const auto &payment : payments)
        {
            require(payment.amount_cents > 0, label + ": payment amount is not positive");
            require(payment.from_user_id != payment.to_user_id, label + ": member pays themself");
            require(remaining.at(payment.from_user_id) < 0, label + ": payer does not owe money");
            require(remaining.at(payment.to_user_id) > 0, label + ": recipient is not owed money");
            // A payment never pushes anyone past zero.
            require(-remaining.at(payment.from_user_id) >= payment.amount_cents,
                    label + ": payer pays more than they owe");
            require(remaining.at(payment.to_user_id) >= payment.amount_cents,
                    label + ": recipient gets more than they are owed");
            // Paying a debt raises the sender's balance and lowers the recipient's.
            remaining[payment.from_user_id] += payment.amount_cents;
            remaining[payment.to_user_id] -= payment.amount_cents;
        }
        for (const auto &[user_id, net] : remaining)
            require(net == 0, label + ": member " + std::to_string(user_id) + " is not settled");
        require(non_zero == 0 || payments.size() <= non_zero - 1,
                label + ": plan uses more payments than members - 1");
    }

    void algorithmTests()
    {
        // Nothing to do when there are no members or everyone is already even.
        require(moneymate::suggestPayments({}).empty(), "empty group produced payments");
        require(moneymate::suggestPayments({{1, 0}, {2, 0}, {3, 0}}).empty(),
                "settled group produced payments");

        // Two people: the debtor pays the creditor exactly.
        require(samePayments(moneymate::suggestPayments({{1, 500}, {2, -500}}), {{2, 1, 500}}),
                "two-person plan is wrong");

        // Alice +17.00, Bob -4.00, Carol -13.00: the biggest debt is paid first.
        require(samePayments(moneymate::suggestPayments({{1, 1700}, {2, -400}, {3, -1300}}),
                             {{3, 1, 1300}, {2, 1, 400}}),
                "three-person plan is wrong");

        // One debtor, several creditors: the debtor splits the payment.
        require(samePayments(moneymate::suggestPayments({{1, -900}, {2, 600}, {3, 300}}),
                             {{1, 2, 600}, {1, 3, 300}}),
                "one-debtor plan is wrong");

        // Two creditors and two debtors.
        const std::vector<MemberNetBalance> four{{1, 3000}, {2, -2500}, {3, -1500}, {4, 1000}};
        const auto four_plan = moneymate::suggestPayments(four);
        require(samePayments(four_plan, {{2, 1, 2500}, {3, 4, 1000}, {3, 1, 500}}),
                "four-person plan is wrong");
        requireValidPlan(four, four_plan, "four-person");

        // Equal debts and credits are paired off one to one.
        require(samePayments(moneymate::suggestPayments({{1, 100}, {2, 100}, {3, -100}, {4, -100}}),
                             {{3, 1, 100}, {4, 2, 100}}),
                "matching amounts were not paired directly");

        // Ties are broken by user_id, and input order does not change the plan.
        const auto forward = moneymate::suggestPayments({{1, 50}, {2, 50}, {3, -50}, {4, -50}});
        const auto reversed = moneymate::suggestPayments({{4, -50}, {3, -50}, {2, 50}, {1, 50}});
        require(samePayments(forward, reversed), "plan depends on input order");

        // Many pseudo-random groups (fixed seed, so failures are reproducible).
        std::uint64_t seed = 376;
        const auto next = [&seed]
        {
            seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
            return seed >> 33;
        };
        for (int round = 0; round < 500; ++round)
        {
            const auto size = 2 + static_cast<int>(next() % 9);
            std::vector<MemberNetBalance> balances;
            std::int64_t total = 0;
            for (int i = 1; i < size; ++i)
            {
                const auto net = static_cast<std::int64_t>(next() % 20001) - 10000;
                balances.push_back({i, net});
                total += net;
            }
            balances.push_back({size, -total});
            requireValidPlan(balances, moneymate::suggestPayments(balances),
                             "random round " + std::to_string(round));
        }

        // Very large balances are handled exactly; one that cannot be negated is refused.
        constexpr auto max = std::numeric_limits<std::int64_t>::max();
        require(samePayments(moneymate::suggestPayments({{1, max}, {2, -max}}), {{2, 1, max}}),
                "largest balance was not handled exactly");
        bool overflowed = false;
        try
        {
            moneymate::suggestPayments({{1, std::numeric_limits<std::int64_t>::min()}});
        }
        catch (const std::overflow_error &)
        {
            overflowed = true;
        }
        require(overflowed, "unrepresentable debt was not detected");
    }

    void serviceTests()
    {
        for (std::int64_t id = 1; id <= 5; ++id)
            insertUser(id, "Person " + std::to_string(id));

        moneymate::GroupRepository groups;
        const auto group = groups.create("Shared", 1);
        groups.addMember(group.id, 2);
        groups.addMember(group.id, 3);
        groups.addMember(group.id, 4);
        const auto other_group = groups.create("Other", 5);

        // No expenses yet: nothing to settle.
        auto plan = moneymate::BalanceService().suggestedSettlements(1, group.id);
        require(plan["group_id"].asInt64() == group.id, "plan group_id mismatch");
        require(plan["items"].isArray() && plan["items"].empty(), "new group has suggestions");

        // User 1 pays 30.00 split four ways (7.50 each); user 4 pays 10.00 split with user 3.
        // Balances: 1 +22.50, 2 -7.50, 3 -12.50, 4 -2.50.
        moneymate::ExpenseService().create(
            1, group.id,
            moneymate::ExpenseCreateInput{"Dinner", "", 3000, 1, {{1, 750}, {2, 750}, {3, 750}, {4, 750}}});
        moneymate::ExpenseService().create(
            4, group.id, moneymate::ExpenseCreateInput{"Taxi", "", 1000, 4, {{3, 500}, {4, 500}}});
        // Another group's expense never shows up in this group's plan.
        moneymate::ExpenseService().create(
            5, other_group.id, moneymate::ExpenseCreateInput{"Solo", "", 999, 5, {{5, 999}}});

        plan = moneymate::BalanceService().suggestedSettlements(2, group.id);
        const auto &items = plan["items"];
        require(items.size() == 3, "expected three suggested payments");
        const std::vector<std::vector<std::int64_t>> expected{{3, 1, 1250}, {2, 1, 750}, {4, 1, 250}};
        for (Json::ArrayIndex i = 0; i < items.size(); ++i)
        {
            const auto &item = items[i];
            require(item.size() == 7, "suggestion has unexpected fields");
            require(item["from_user_id"].asInt64() == expected[i][0] &&
                        item["to_user_id"].asInt64() == expected[i][1] &&
                        item["amount_cents"].asInt64() == expected[i][2],
                    "suggestion " + std::to_string(i) + " is wrong");
            require(item["from_name"].asString() == "Person " + std::to_string(expected[i][0]) &&
                        item["from_username"].asString() == "person_" + std::to_string(expected[i][0]) &&
                        item["to_name"].asString() == "Person " + std::to_string(expected[i][1]) &&
                        item["to_username"].asString() == "person_" + std::to_string(expected[i][1]),
                    "suggestion " + std::to_string(i) + " has the wrong names");
        }
        require(moneymate::BalanceService().suggestedSettlements(1, group.id) == plan,
                "members saw different plans");

        // Recording one suggested payment removes it from the plan and leaves the rest.
        moneymate::SettlementService().create(2, group.id, moneymate::SettlementCreateInput{2, 1, 750});
        plan = moneymate::BalanceService().suggestedSettlements(1, group.id);
        require(plan["items"].size() == 2 && plan["items"][0]["from_user_id"].asInt64() == 3 &&
                    plan["items"][1]["from_user_id"].asInt64() == 4,
                "plan did not follow a recorded settlement");

        // Recording the rest settles the group completely.
        for (const auto &item : plan["items"])
        {
            const auto from = item["from_user_id"].asInt64();
            moneymate::SettlementService().create(
                from, group.id,
                moneymate::SettlementCreateInput{from, item["to_user_id"].asInt64(),
                                                 item["amount_cents"].asInt64()});
        }
        require(moneymate::BalanceService().suggestedSettlements(3, group.id)["items"].empty(),
                "settled group still has suggestions");
        // Keep the response alive: in C++20 a range-for over a member of a temporary dangles.
        const auto response = moneymate::BalanceService().list(1, group.id);
        for (const auto &item : response["items"])
            require(item["net_cents"].asInt64() == 0, "following the plan did not settle everyone");

        // Same access rules as the balances route.
        expectError([&] { moneymate::BalanceService().suggestedSettlements(5, group.id); },
                    drogon::k403Forbidden, "not_group_member");
        expectError([&] { moneymate::BalanceService().suggestedSettlements(1, 999999); },
                    drogon::k404NotFound, "group_not_found");
    }
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-suggested-settlements-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    try
    {
        algorithmTests();
        moneymate::Database::instance().initialize(directory / "test.sqlite3", argv[1]);
        serviceTests();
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
