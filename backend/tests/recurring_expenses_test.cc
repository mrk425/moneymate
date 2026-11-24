#include "moneymate/Database.h"
#include "moneymate/Errors.h"
#include "moneymate/RecurringExpenseService.h"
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
        json["title"] = " Rent ";
        json["category"] = " Housing ";
        json["amount_cents"] = Json::Int64(90000);
        json["frequency"] = "monthly";
        json["start_date"] = "2026-09-01";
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
        expectError([&] { moneymate::validateRecurringExpense(body); }, drogon::k400BadRequest, code);
    }

    void expectDue(const std::string &start, const std::string &frequency, const std::string &today,
                   const std::string &expected)
    {
        const auto actual = moneymate::nextDueDate(start, frequency, today);
        require(actual == expected, frequency + " from " + start + " on " + today + ": expected " + expected +
                                        " but got " + actual);
    }

    moneymate::RecurringExpenseInput bill(const std::string &title, const std::string &frequency,
                                          const std::string &start_date)
    {
        return {title, "utilities", 1000, frequency, start_date};
    }
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-recurring-expenses-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    try
    {
        const auto input = moneymate::validateRecurringExpense(validBody());
        require(input.title == "Rent" && input.category == "housing" && input.amount_cents == 90000 &&
                    input.frequency == "monthly" && input.start_date == "2026-09-01",
                "valid input was not normalized");
        for (const auto *frequency : {"weekly", "biweekly", "monthly", "yearly"})
        {
            auto body = validBody();
            body["frequency"] = frequency;
            moneymate::validateRecurringExpense(body);
        }

        expectInvalid("title", Json::Value(), "invalid_title");
        expectInvalid("title", "   ", "invalid_title");
        expectInvalid("title", std::string(101, 'x'), "invalid_title");
        expectInvalid("category", Json::Value(), "invalid_category");
        expectInvalid("category", "income", "invalid_category");
        expectInvalid("amount_cents", Json::Value(), "invalid_money");
        for (const Json::Value amount : {Json::Value(0), Json::Value(-1), Json::Value(1.5), Json::Value("900")})
            expectInvalid("amount_cents", amount, "invalid_money");
        expectInvalid("frequency", Json::Value(), "invalid_frequency");
        for (const Json::Value frequency : {Json::Value("daily"), Json::Value("Monthly"), Json::Value(1)})
            expectInvalid("frequency", frequency, "invalid_frequency");
        expectInvalid("start_date", Json::Value(), "invalid_date");
        for (const char *date : {"2026-02-29", "2026-13-01", "2026-9-01", "09/01/2026", "2026-09-01T00:00:00Z"})
            expectInvalid("start_date", date, "invalid_date");
        auto extra = validBody();
        extra["next_due_date"] = "2026-10-01";
        expectError([&] { moneymate::validateRecurringExpense(extra); }, drogon::k400BadRequest, "unknown_field");

        // A start date today or later is itself the next due date.
        expectDue("2026-12-01", "monthly", "2026-11-23", "2026-12-01");
        expectDue("2026-11-23", "weekly", "2026-11-23", "2026-11-23");
        // Weekly and every-two-weeks schedules step by whole days, including across years.
        expectDue("2026-11-02", "weekly", "2026-11-23", "2026-11-23");
        expectDue("2026-11-02", "weekly", "2026-11-24", "2026-11-30");
        expectDue("2026-11-06", "biweekly", "2026-11-23", "2026-12-04");
        expectDue("2026-12-25", "weekly", "2027-01-02", "2027-01-08");
        // Monthly keeps the start day, falling back to the month's last day when it is shorter.
        expectDue("2026-09-01", "monthly", "2026-11-23", "2026-12-01");
        expectDue("2026-09-23", "monthly", "2026-11-23", "2026-11-23");
        expectDue("2026-01-31", "monthly", "2026-02-10", "2026-02-28");
        expectDue("2026-01-31", "monthly", "2026-03-01", "2026-03-31");
        expectDue("2026-01-31", "monthly", "2028-02-01", "2028-02-29");
        expectDue("2026-10-15", "monthly", "2026-12-20", "2027-01-15");
        // Yearly, including a February 29 start in years without one.
        expectDue("2025-03-10", "yearly", "2026-11-23", "2027-03-10");
        expectDue("2024-02-29", "yearly", "2025-01-01", "2025-02-28");
        expectDue("2024-02-29", "yearly", "2027-12-31", "2028-02-29");

        auto &database = moneymate::Database::instance();
        database.initialize(directory / "test.sqlite3", argv[1]);
        insertUser(1);
        insertUser(2);
        const moneymate::RecurringExpenseService service("2026-11-23");

        // Create returns the stored fields plus the computed next due date.
        const auto rent = service.create(1, input);
        require(rent["id"].asInt64() > 0 && rent["title"].asString() == "Rent" &&
                    rent["category"].asString() == "housing" && rent["amount_cents"].asInt64() == 90000 &&
                    rent["frequency"].asString() == "monthly" && rent["start_date"].asString() == "2026-09-01" &&
                    rent["next_due_date"].asString() == "2026-12-01" && rent["created_at"].isString(),
                "created recurring expense has wrong fields");
        const auto phone = service.create(1, bill("Phone", "monthly", "2026-10-25"));
        service.create(1, bill("Spotify", "yearly", "2026-03-10"));
        const auto stranger = service.create(2, bill("Not yours", "weekly", "2026-11-01"));

        // List: only the requester's own, soonest next due date first.
        const auto listed = service.list(1);
        require(listed["items"].size() == 3, "list should only include the requester's recurring expenses");
        require(listed["items"][0]["title"].asString() == "Phone" &&
                    listed["items"][0]["next_due_date"].asString() == "2026-11-25" &&
                    listed["items"][1]["title"].asString() == "Rent" &&
                    listed["items"][2]["title"].asString() == "Spotify" &&
                    listed["items"][2]["next_due_date"].asString() == "2027-03-10",
                "list is not ordered by next due date");
        require(service.list(2)["items"].size() == 1, "user 2 should only see their own");

        // Edit replaces every field and recomputes the next due date.
        auto weekly = input;
        weekly.title = "Rent (weekly)";
        weekly.frequency = "weekly";
        weekly.start_date = "2026-11-02";
        const auto edited = service.update(1, rent["id"].asInt64(), weekly);
        require(edited["id"].asInt64() == rent["id"].asInt64() && edited["title"].asString() == "Rent (weekly)" &&
                    edited["frequency"].asString() == "weekly" && edited["next_due_date"].asString() == "2026-11-23",
                "edit did not change the recurring expense");
        require(edited["created_at"].asString() == rent["created_at"].asString(), "edit changed created_at");
        expectError([&] { service.update(2, rent["id"].asInt64(), weekly); },
                    drogon::k404NotFound, "recurring_expense_not_found");
        expectError([&] { service.update(1, stranger["id"].asInt64(), weekly); },
                    drogon::k404NotFound, "recurring_expense_not_found");
        expectError([&] { service.update(1, 999999, weekly); }, drogon::k404NotFound, "recurring_expense_not_found");

        // Delete: only the owner can, and it is gone afterwards.
        expectError([&] { service.remove(2, phone["id"].asInt64()); },
                    drogon::k404NotFound, "recurring_expense_not_found");
        service.remove(1, phone["id"].asInt64());
        expectError([&] { service.remove(1, phone["id"].asInt64()); },
                    drogon::k404NotFound, "recurring_expense_not_found");
        require(service.list(1)["items"].size() == 2, "deleted recurring expense is still listed");
        require(service.list(2)["items"].size() == 1, "delete touched another user's recurring expenses");

        // The database enforces its own rules too.
        bool rejected = false;
        try
        {
            database.client()->execSqlSync(
                "INSERT INTO recurring_expenses(user_id, title, category, amount_cents, frequency, start_date, "
                "created_at) VALUES (1, 'Bad', 'other', 100, 'daily', '2026-11-01', '2026-11-01T00:00:00Z')");
        }
        catch (const std::exception &)
        {
            rejected = true;
        }
        require(rejected, "database accepted an unknown frequency");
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
