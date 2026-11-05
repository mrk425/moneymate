#include "moneymate/Database.h"
#include "moneymate/Errors.h"
#include "moneymate/ExpenseRepository.h"
#include "moneymate/ExpenseService.h"
#include "moneymate/GroupRepository.h"
#include "moneymate/Validation.h"

#include <filesystem>
#include <functional>
#include <iostream>
#include <limits>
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

    Json::Value validExpense()
    {
        Json::Value json(Json::objectValue);
        json["title"] = " Dinner ";
        json["amount_cents"] = Json::Int64(100);
        json["paid_by_user_id"] = Json::Int64(1);
        json["splits"] = Json::Value(Json::arrayValue);
        for (const auto &[user_id, share] :
             {std::pair<std::int64_t, std::int64_t>{3, 33}, {1, 34}, {2, 33}})
        {
            Json::Value split(Json::objectValue);
            split["user_id"] = Json::Int64(user_id);
            split["share_amount_cents"] = Json::Int64(share);
            json["splits"].append(std::move(split));
        }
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
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-expenses-" + std::to_string(getpid()));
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

        const auto uneven = moneymate::validateExpenseCreate(validExpense());
        require(uneven.title == "Dinner" && uneven.description.empty(),
                "expense text was not normalized");
        const auto uneven_json = moneymate::ExpenseService().create(1, group.id, uneven);
        require(uneven_json["amount_cents"].asInt64() == 100, "uneven expense amount changed");
        require(uneven_json["splits"][0]["user_id"].asInt64() == 1 &&
                    uneven_json["splits"][2]["user_id"].asInt64() == 3,
                "created splits were not sorted");

        auto equal_json = validExpense();
        equal_json["title"] = " Equal ";
        equal_json["description"] = " shared equally ";
        equal_json["amount_cents"] = Json::Int64(200);
        equal_json["splits"].resize(2);
        equal_json["splits"][0]["user_id"] = Json::Int64(2);
        equal_json["splits"][0]["share_amount_cents"] = Json::Int64(100);
        equal_json["splits"][1]["user_id"] = Json::Int64(3);
        equal_json["splits"][1]["share_amount_cents"] = Json::Int64(100);
        const auto equal = moneymate::validateExpenseCreate(equal_json);
        require(equal.description == "shared equally", "description was not trimmed");
        moneymate::ExpenseService().create(1, group.id, equal);

        const auto first_page = moneymate::ExpenseRepository().listForGroup(group.id, 1, 1);
        const auto second_page = moneymate::ExpenseRepository().listForGroup(group.id, 2, 1);
        require(first_page.size() == 1 && first_page[0].title == "Equal", "expense ordering failed");
        require(second_page.size() == 1 && second_page[0].title == "Dinner", "expense pagination failed");
        require(first_page[0].splits[0].user_id == 2 && first_page[0].splits[1].user_id == 3,
                "listed splits were not sorted");
        require(moneymate::ExpenseRepository().listForGroup(unrelated_group.id, 1, 50).empty(),
                "expense list leaked into another group");

        auto invalid = validExpense();
        invalid["title"] = "   ";
        expectError([&] { moneymate::validateExpenseCreate(invalid); },
                    drogon::k400BadRequest, "invalid_title");
        invalid = validExpense();
        invalid["title"] = std::string(101, 'x');
        expectError([&] { moneymate::validateExpenseCreate(invalid); },
                    drogon::k400BadRequest, "invalid_title");
        invalid = validExpense();
        invalid["description"] = std::string(1001, 'x');
        expectError([&] { moneymate::validateExpenseCreate(invalid); },
                    drogon::k400BadRequest, "invalid_description");
        for (const Json::Value amount : {Json::Value(0), Json::Value(-1), Json::Value(1.5), Json::Value("100")})
        {
            invalid = validExpense();
            invalid["amount_cents"] = amount;
            expectError([&] { moneymate::validateExpenseCreate(invalid); },
                        drogon::k400BadRequest, "invalid_money");
        }
        invalid = validExpense();
        invalid["amount_cents"] = Json::Value(Json::UInt64{9223372036854775808ULL});
        expectError([&] { moneymate::validateExpenseCreate(invalid); },
                    drogon::k400BadRequest, "invalid_money");
        invalid = validExpense();
        invalid["paid_by_user_id"] = 1.5;
        expectError([&] { moneymate::validateExpenseCreate(invalid); },
                    drogon::k400BadRequest, "invalid_user_id");
        for (const Json::Value user_id : {Json::Value(0), Json::Value(-1),
                                          Json::Value(true), Json::Value("1")})
        {
            invalid = validExpense();
            invalid["paid_by_user_id"] = user_id;
            expectError([&] { moneymate::validateExpenseCreate(invalid); },
                        drogon::k400BadRequest, "invalid_user_id");
        }
        for (const Json::Value share : {Json::Value(0), Json::Value(-1),
                                        Json::Value(1.5), Json::Value("34")})
        {
            invalid = validExpense();
            invalid["splits"][0]["share_amount_cents"] = share;
            expectError([&] { moneymate::validateExpenseCreate(invalid); },
                        drogon::k400BadRequest, "invalid_money");
        }
        invalid = validExpense();
        invalid["splits"] = Json::Value(Json::arrayValue);
        expectError([&] { moneymate::validateExpenseCreate(invalid); },
                    drogon::k400BadRequest, "invalid_splits");
        invalid = validExpense();
        invalid["splits"][1]["user_id"] = Json::Int64(3);
        expectError([&] { moneymate::validateExpenseCreate(invalid); },
                    drogon::k422UnprocessableEntity, "duplicate_split_participant");
        invalid = validExpense();
        invalid["splits"][0]["share_amount_cents"] = Json::Int64(34);
        expectError([&] { moneymate::validateExpenseCreate(invalid); },
                    drogon::k422UnprocessableEntity, "split_total_mismatch");
        invalid = validExpense();
        invalid["amount_cents"] = Json::Int64(std::numeric_limits<std::int64_t>::max());
        invalid["splits"].resize(2);
        invalid["splits"][0]["user_id"] = Json::Int64(1);
        invalid["splits"][0]["share_amount_cents"] = Json::Int64(std::numeric_limits<std::int64_t>::max());
        invalid["splits"][1]["user_id"] = Json::Int64(2);
        invalid["splits"][1]["share_amount_cents"] = Json::Int64(1);
        expectError([&] { moneymate::validateExpenseCreate(invalid); },
                    drogon::k422UnprocessableEntity, "split_total_overflow");

        auto non_member_payer = uneven;
        non_member_payer.paid_by_user_id = 4;
        expectError([&] { moneymate::ExpenseService().create(1, group.id, non_member_payer); },
                    drogon::k422UnprocessableEntity, "payer_not_group_member");
        auto non_member_participant = uneven;
        non_member_participant.splits[0].user_id = 4;
        expectError([&] { moneymate::ExpenseService().create(1, group.id, non_member_participant); },
                    drogon::k422UnprocessableEntity, "participant_not_group_member");
        auto payer_mismatch = uneven;
        payer_mismatch.paid_by_user_id = 2;
        expectError([&] { moneymate::ExpenseService().create(1, group.id, payer_mismatch); },
                    drogon::k422UnprocessableEntity, "payer_mismatch");
        expectError([&] { moneymate::ExpenseService().list(4, group.id, 1, 50); },
                    drogon::k403Forbidden, "not_group_member");

        // Editing: the payer replaces the title, amount, and splits; created_at stays.
        const auto expense_id = uneven_json["id"].asInt64();
        const moneymate::ExpenseCreateInput edited{"Dinner (fixed)", "typo", 90, 1, {{2, 45}, {1, 45}}};
        const auto edited_json = moneymate::ExpenseService().update(1, group.id, expense_id, edited);
        require(edited_json["id"].asInt64() == expense_id, "edit changed the expense id");
        require(edited_json["title"].asString() == "Dinner (fixed)" &&
                    edited_json["description"].asString() == "typo" &&
                    edited_json["amount_cents"].asInt64() == 90,
                "edit did not change the expense fields");
        require(edited_json["created_at"].asString() == uneven_json["created_at"].asString(),
                "edit changed created_at");
        require(edited_json["splits"].size() == 2 &&
                    edited_json["splits"][0]["user_id"].asInt64() == 1 &&
                    edited_json["splits"][1]["user_id"].asInt64() == 2,
                "edited splits were not replaced and sorted");
        const auto stored_splits = database.client()->execSqlSync(
            "SELECT count(*) AS count, sum(share_amount_cents) AS total FROM expense_splits "
            "WHERE expense_id = ?", expense_id);
        require(stored_splits[0]["count"].as<int>() == 2 && stored_splits[0]["total"].as<int>() == 90,
                "old split rows were not removed");

        auto edited_by_other = edited;
        edited_by_other.paid_by_user_id = 2;
        expectError([&] { moneymate::ExpenseService().update(2, group.id, expense_id, edited_by_other); },
                    drogon::k403Forbidden, "not_expense_payer");
        expectError([&] { moneymate::ExpenseService().update(4, group.id, expense_id, edited); },
                    drogon::k403Forbidden, "not_group_member");
        expectError([&] { moneymate::ExpenseService().update(1, group.id, 999999, edited); },
                    drogon::k404NotFound, "expense_not_found");
        expectError([&] { moneymate::ExpenseService().update(4, unrelated_group.id, expense_id, edited); },
                    drogon::k404NotFound, "expense_not_found");
        expectError([&] { moneymate::ExpenseService().update(1, group.id, expense_id, edited_by_other); },
                    drogon::k422UnprocessableEntity, "payer_mismatch");
        auto edited_with_outsider = edited;
        edited_with_outsider.splits[0].user_id = 4;
        expectError([&] { moneymate::ExpenseService().update(1, group.id, expense_id, edited_with_outsider); },
                    drogon::k422UnprocessableEntity, "participant_not_group_member");

        database.client()->execSqlSync(
            "CREATE TRIGGER fail_second_split BEFORE INSERT ON expense_splits "
            "WHEN NEW.user_id = 2 BEGIN SELECT RAISE(ABORT, 'forced split failure'); END");
        const moneymate::ExpenseCreateInput rollback_input{
            "Must Roll Back", "", 100, 1, {{1, 50}, {2, 50}}};
        bool creation_failed = false;
        try
        {
            moneymate::ExpenseRepository().create(group.id, rollback_input);
        }
        catch (const std::exception &)
        {
            creation_failed = true;
        }
        require(creation_failed, "forced split insert did not fail");
        const auto expense_count = database.client()->execSqlSync(
            "SELECT count(*) AS count FROM expenses WHERE title = 'Must Roll Back'");
        require(expense_count[0]["count"].as<int>() == 0, "failed write left an expense row");
        const auto orphan_count = database.client()->execSqlSync(
            "SELECT count(*) AS count FROM expense_splits es "
            "LEFT JOIN expenses e ON e.id = es.expense_id WHERE e.id IS NULL");
        require(orphan_count[0]["count"].as<int>() == 0, "failed write left split rows");

        // A failed edit must leave the previous version untouched.
        const moneymate::ExpenseCreateInput failing_edit{"Must Not Stick", "", 100, 1, {{1, 50}, {2, 50}}};
        bool edit_failed = false;
        try
        {
            moneymate::ExpenseRepository().update(group.id, expense_id, failing_edit);
        }
        catch (const std::exception &)
        {
            edit_failed = true;
        }
        require(edit_failed, "forced split insert during edit did not fail");
        const auto after_failed_edit = database.client()->execSqlSync(
            "SELECT e.title, e.amount_cents, "
            "(SELECT count(*) FROM expense_splits WHERE expense_id = e.id) AS split_count "
            "FROM expenses e WHERE e.id = ?", expense_id);
        require(after_failed_edit[0]["title"].as<std::string>() == "Dinner (fixed)" &&
                    after_failed_edit[0]["amount_cents"].as<int>() == 90 &&
                    after_failed_edit[0]["split_count"].as<int>() == 2,
                "failed edit was not rolled back");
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
