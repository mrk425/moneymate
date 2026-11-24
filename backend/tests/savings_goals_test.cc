#include "moneymate/Database.h"
#include "moneymate/Errors.h"
#include "moneymate/SavingsGoalService.h"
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
        json["name"] = " New laptop ";
        json["target_amount_cents"] = Json::Int64(150000);
        json["target_date"] = "2027-04-30";
        return json;
    }

    void expectError(const std::function<void()> &operation, drogon::HttpStatusCode status, const std::string &code)
    {
        try
        {
            operation();
        }
        catch (const moneymate::DomainError &error)
        {
            require(error.status() == status, "unexpected error status for " + code);
            require(error.code() == code, "unexpected error code: " + error.code() + " (wanted " + code + ")");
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
        expectError([&] { moneymate::validateSavingsGoal(body); }, drogon::k400BadRequest, code);
    }

    moneymate::SavingsGoalInput goal(const std::string &name, std::int64_t target, const std::string &date)
    {
        return {name, target, date};
    }
} // namespace

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-savings-goals-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    try
    {
        // Validation.
        const auto input = moneymate::validateSavingsGoal(validBody());
        require(input.name == "New laptop" && input.target_amount_cents == 150000 && input.target_date == "2027-04-30",
                "valid input was not normalized");
        expectInvalid("name", Json::Value(), "invalid_name");
        expectInvalid("name", "   ", "invalid_name");
        expectInvalid("name", std::string(101, 'x'), "invalid_name");
        expectInvalid("name", 42, "invalid_name");
        expectInvalid("target_amount_cents", Json::Value(), "invalid_money");
        for (const Json::Value amount : {Json::Value(0), Json::Value(-1), Json::Value(1.5), Json::Value("1000")})
            expectInvalid("target_amount_cents", amount, "invalid_money");
        expectInvalid("target_date", Json::Value(), "invalid_date");
        for (const char *date : {"2027-02-29", "2027-13-01", "2027-4-30", "04/30/2027", "2027-04-30T00:00:00Z"})
            expectInvalid("target_date", date, "invalid_date");
        auto extra = validBody();
        extra["saved_cents"] = 0;
        expectError([&] { moneymate::validateSavingsGoal(extra); }, drogon::k400BadRequest, "unknown_field");

        auto &database = moneymate::Database::instance();
        database.initialize(directory / "test.sqlite3", argv[1]);
        insertUser(1);
        insertUser(2);
        const moneymate::SavingsGoalService service("2026-11-24");

        // Create: the target date must be today or later.
        const auto laptop = service.create(1, input);
        require(laptop["id"].asInt64() > 0 && laptop["name"].asString() == "New laptop" &&
                    laptop["target_amount_cents"].asInt64() == 150000 &&
                    laptop["target_date"].asString() == "2027-04-30" && laptop["created_at"].isString() &&
                    laptop.size() == 12,
                "created goal has wrong fields: " + laptop.toStyledString());
        // A new goal starts with nothing saved: 157 days left means 23 weeks, so 150000 / 23 rounded up.
        require(laptop["saved_cents"].asInt64() == 0 && laptop["remaining_cents"].asInt64() == 150000 &&
                    laptop["percent_complete"].asInt64() == 0 && !laptop["is_complete"].asBool() &&
                    laptop["contribution_count"].asInt64() == 0 && laptop["days_left"].asInt64() == 157 &&
                    laptop["weekly_needed_cents"].asInt64() == 6522,
                "new goal progress is wrong: " + laptop.toStyledString());
        require(moneymate::daysBetween("2026-11-24", "2027-04-30") == 157 &&
                    moneymate::daysBetween("2026-11-24", "2026-11-24") == 0 &&
                    moneymate::daysBetween("2026-11-24", "2026-11-23") == -1 &&
                    moneymate::daysBetween("2028-02-28", "2028-03-01") == 2,
                "daysBetween is wrong");
        const auto today_goal = service.create(1, goal("Concert", 8000, "2026-11-24"));
        require(today_goal["days_left"].asInt64() == 0 && today_goal["weekly_needed_cents"].asInt64() == 8000,
                "a goal due today needs everything now");
        expectError([&] { service.create(1, goal("Too late", 8000, "2026-11-23")); },
                    drogon::k422UnprocessableEntity, "target_date_in_past");
        const auto trip = service.create(1, goal("Trip", 60000, "2026-12-20"));
        const auto stranger = service.create(2, goal("Not yours", 1000, "2027-01-01"));

        // List: only the requester's own, soonest target date first.
        const auto listed = service.list(1)["items"];
        require(listed.size() == 3, "list should only include the requester's goals");
        require(listed[0]["name"].asString() == "Concert" && listed[1]["name"].asString() == "Trip" &&
                    listed[2]["name"].asString() == "New laptop",
                "list is not ordered by target date");
        require(service.list(2)["items"].size() == 1, "user 2 should only see their own");

        // Get one.
        require(service.get(1, trip["id"].asInt64()) == trip, "get returned a different goal");
        expectError([&] { service.get(2, trip["id"].asInt64()); }, drogon::k404NotFound, "goal_not_found");
        expectError([&] { service.get(1, stranger["id"].asInt64()); }, drogon::k404NotFound, "goal_not_found");
        expectError([&] { service.get(1, 999999); }, drogon::k404NotFound, "goal_not_found");

        // Edit replaces every field; an old date is allowed so existing goals stay editable.
        const auto edited = service.update(1, trip["id"].asInt64(), goal("Trip to Montreal", 75000, "2026-01-15"));
        require(edited["id"] == trip["id"] && edited["name"].asString() == "Trip to Montreal" &&
                    edited["target_amount_cents"].asInt64() == 75000 &&
                    edited["target_date"].asString() == "2026-01-15" && edited["created_at"] == trip["created_at"],
                "edit did not replace the goal correctly");
        expectError([&] { service.update(2, trip["id"].asInt64(), input); }, drogon::k404NotFound, "goal_not_found");
        expectError([&] { service.update(1, 999999, input); }, drogon::k404NotFound, "goal_not_found");
        require(service.list(1)["items"][0]["name"].asString() == "Trip to Montreal", "edited goal was not re-sorted");

        // Delete: only the owner can, and it is gone afterwards.
        expectError([&] { service.remove(2, today_goal["id"].asInt64()); }, drogon::k404NotFound, "goal_not_found");
        service.remove(1, today_goal["id"].asInt64());
        expectError([&] { service.remove(1, today_goal["id"].asInt64()); }, drogon::k404NotFound, "goal_not_found");
        expectError([&] { service.get(1, today_goal["id"].asInt64()); }, drogon::k404NotFound, "goal_not_found");
        require(service.list(1)["items"].size() == 2, "deleted goal is still listed");
        require(service.list(2)["items"].size() == 1, "delete touched another user's goals");

        // The database enforces its own rules too.
        bool rejected = false;
        try
        {
            database.client()->execSqlSync(
                "INSERT INTO savings_goals(user_id, name, target_amount_cents, target_date, created_at) "
                "VALUES (1, 'Bad', 0, '2027-01-01', '2026-11-24T00:00:00Z')");
        }
        catch (const std::exception &)
        {
            rejected = true;
        }
        require(rejected, "database accepted a zero target amount");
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
