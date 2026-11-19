#include "moneymate/Database.h"
#include "moneymate/Errors.h"
#include "moneymate/PersonalExpenseRepository.h"
#include "moneymate/PersonalExpenseService.h"
#include "moneymate/Validation.h"

#include <filesystem>
#include <functional>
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

    void insertUser(std::int64_t id)
    {
        moneymate::Database::instance().client()->execSqlSync(
            "INSERT INTO users(id, name, email, username, password_hash, preferences, created_at) "
            "VALUES (?, ?, ?, ?, 'unused', '{}', strftime('%Y-%m-%dT%H:%M:%SZ', 'now'))",
            id, "Person " + std::to_string(id), "user" + std::to_string(id) + "@example.com",
            "person_" + std::to_string(id));
    }

    Json::Value validBody()
    {
        Json::Value json(Json::objectValue);
        json["title"] = " Lunch ";
        json["category"] = " Dining ";
        json["amount_cents"] = Json::Int64(1200);
        json["date"] = "2026-11-05";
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

    void expectInvalid(const std::string &field, const Json::Value &value, const std::string &code)
    {
        auto body = validBody();
        if (value.isNull())
            body.removeMember(field);
        else
            body[field] = value;
        expectError([&] { moneymate::validatePersonalExpense(body); }, drogon::k400BadRequest, code);
    }
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-personal-expenses-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    try
    {
        auto &database = moneymate::Database::instance();
        database.initialize(directory / "test.sqlite3", argv[1]);
        insertUser(1);
        insertUser(2);

        // Validation normalizes text and accepts a well-formed body.
        const auto input = moneymate::validatePersonalExpense(validBody());
        require(input.title == "Lunch" && input.category == "dining" &&
                    input.amount_cents == 1200 && input.date == "2026-11-05",
                "valid input was not normalized");
        auto leap_day = validBody();
        leap_day["date"] = "2028-02-29";
        moneymate::validatePersonalExpense(leap_day);

        expectInvalid("title", Json::Value(), "invalid_title");
        expectInvalid("title", "   ", "invalid_title");
        expectInvalid("title", std::string(101, 'x'), "invalid_title");
        expectInvalid("category", Json::Value(), "invalid_category");
        expectInvalid("category", "income", "invalid_category");
        expectInvalid("category", "snacks", "invalid_category");
        expectInvalid("amount_cents", Json::Value(), "invalid_money");
        for (const Json::Value amount : {Json::Value(0), Json::Value(-1), Json::Value(1.5), Json::Value("12")})
            expectInvalid("amount_cents", amount, "invalid_money");
        expectInvalid("date", Json::Value(), "invalid_date");
        for (const char *date : {"2026-13-01", "2026-02-29", "2026-04-31", "2026-00-10",
                                 "2026-1-05", "05/11/2026", "2026-11-05T00:00:00Z", "abcd-ef-gh"})
            expectInvalid("date", date, "invalid_date");
        auto extra = validBody();
        extra["unexpected"] = 1;
        expectError([&] { moneymate::validatePersonalExpense(extra); },
                    drogon::k400BadRequest, "unknown_field");

        // Income: type defaults to expense, and income has its own categories.
        require(input.type == "expense", "type should default to expense");
        auto pay = validBody();
        pay["type"] = "income";
        pay["title"] = "Part-time job";
        pay["category"] = " Income ";
        const auto income_input = moneymate::validatePersonalExpense(pay);
        require(income_input.type == "income" && income_input.category == "income", "income was not accepted");
        pay["category"] = "other";
        moneymate::validatePersonalExpense(pay);
        pay["category"] = "dining";
        expectError([&] { moneymate::validatePersonalExpense(pay); }, drogon::k400BadRequest, "invalid_category");
        for (const Json::Value type : {Json::Value("gift"), Json::Value("Income"), Json::Value(1), Json::Value()})
        {
            auto body = validBody();
            body["type"] = type;
            expectError([&] { moneymate::validatePersonalExpense(body); }, drogon::k400BadRequest, "invalid_type");
        }

        // Create and list: newest date first, and each user only sees their own.
        moneymate::PersonalExpenseService service;
        const auto lunch = service.create(1, input);
        require(lunch["title"].asString() == "Lunch" && lunch["category"].asString() == "dining" &&
                    lunch["amount_cents"].asInt64() == 1200 && lunch["date"].asString() == "2026-11-05" &&
                    lunch["type"].asString() == "expense" && lunch["budget_id"].isNull() &&
                    lunch["source_type"].asString() == "personal",
                "created expense has wrong fields");
        auto older = input;
        older.title = "Bus pass";
        older.category = "transportation";
        older.date = "2026-10-01";
        service.create(1, older);
        auto other_user = input;
        other_user.title = "Not yours";
        const auto stranger = service.create(2, other_user);

        const auto listed = service.list(1, 1, 50);
        require(listed["items"].size() == 2, "list should only include the requester's expenses");
        require(listed["items"][0]["title"].asString() == "Lunch" &&
                    listed["items"][1]["title"].asString() == "Bus pass",
                "list is not newest date first");
        const auto second_page = service.list(1, 2, 1);
        require(second_page["items"].size() == 1 && second_page["items"][0]["title"].asString() == "Bus pass",
                "pagination failed");

        // Edit replaces every field; another user's expense looks like it does not exist.
        const auto lunch_id = lunch["id"].asInt64();
        auto fixed = input;
        fixed.title = "Lunch with team";
        fixed.amount_cents = 2500;
        fixed.date = "2026-11-04";
        const auto edited = service.update(1, lunch_id, fixed);
        require(edited["id"].asInt64() == lunch_id && edited["title"].asString() == "Lunch with team" &&
                    edited["amount_cents"].asInt64() == 2500 && edited["date"].asString() == "2026-11-04",
                "edit did not change the expense");
        require(edited["created_at"].asString() == lunch["created_at"].asString(), "edit changed created_at");
        expectError([&] { service.update(2, lunch_id, fixed); }, drogon::k404NotFound, "expense_not_found");
        expectError([&] { service.update(1, stranger["id"].asInt64(), fixed); },
                    drogon::k404NotFound, "expense_not_found");
        expectError([&] { service.update(1, 999999, fixed); }, drogon::k404NotFound, "expense_not_found");

        // Delete: only the owner can, and it is gone afterwards.
        expectError([&] { service.remove(2, lunch_id); }, drogon::k404NotFound, "expense_not_found");
        service.remove(1, lunch_id);
        expectError([&] { service.remove(1, lunch_id); }, drogon::k404NotFound, "expense_not_found");
        const auto after_delete = service.list(1, 1, 50);
        require(after_delete["items"].size() == 1 && after_delete["items"][0]["title"].asString() == "Bus pass",
                "deleted expense is still listed");
        require(service.list(2, 1, 50)["items"].size() == 1, "delete touched another user's expenses");

        // Income is stored and listed like an expense, and an edit can change the type.
        const auto salary = service.create(1, income_input);
        require(salary["type"].asString() == "income" && salary["category"].asString() == "income",
                "created income has wrong fields");
        auto as_expense = income_input;
        as_expense.type = "expense";
        as_expense.category = "other";
        require(service.update(1, salary["id"].asInt64(), as_expense)["type"].asString() == "expense",
                "edit did not change the type");

        // The migrated table no longer requires a budget, and the database still enforces its rules.
        const auto budget_column = database.client()->execSqlSync(
            "SELECT \"notnull\" AS required FROM pragma_table_info('user_expenses') WHERE name = 'budget_id'");
        require(budget_column.size() == 1 && budget_column[0]["required"].as<int>() == 0,
                "budget_id should be optional");
        bool rejected = false;
        try
        {
            database.client()->execSqlSync(
                "INSERT INTO user_expenses(user_id, title, category, amount_cents, date, created_at) "
                "VALUES (1, 'Bad', 'dining', 0, '2026-11-05', '2026-11-05T00:00:00Z')");
        }
        catch (const std::exception &)
        {
            rejected = true;
        }
        require(rejected, "database accepted a zero amount");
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
