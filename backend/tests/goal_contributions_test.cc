#include "moneymate/Database.h"
#include "moneymate/Errors.h"
#include "moneymate/GoalContributionService.h"
#include "moneymate/SavingsGoalService.h"
#include "moneymate/Validation.h"

#include <filesystem>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include <unistd.h>

namespace
{
    const std::string kToday = "2026-11-24";

    void require(bool condition, const std::string &message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    void insertUser(std::int64_t id, const std::string &preferences = "{}")
    {
        moneymate::Database::instance().client()->execSqlSync(
            "INSERT INTO users(id, name, email, username, password_hash, preferences, created_at) "
            "VALUES (?, ?, ?, ?, 'unused', ?, strftime('%Y-%m-%dT%H:%M:%SZ', 'now'))",
            id, "Person " + std::to_string(id), "user" + std::to_string(id) + "@example.com",
            "person_" + std::to_string(id), preferences);
    }

    Json::Value validBody()
    {
        Json::Value json(Json::objectValue);
        json["amount_cents"] = Json::Int64(25000);
        json["date"] = kToday;
        json["note"] = " Birthday money ";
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
        expectError([&] { moneymate::validateGoalContribution(body); }, drogon::k400BadRequest, code);
    }

    // The notification types a user has, oldest first.
    std::vector<std::string> alerts(std::int64_t user_id)
    {
        std::vector<std::string> types;
        for (const auto &row : moneymate::Database::instance().client()->execSqlSync(
                 "SELECT type FROM notifications WHERE user_id = ? ORDER BY id", user_id))
            types.push_back(row["type"].as<std::string>());
        return types;
    }

    std::string join(const std::vector<std::string> &values)
    {
        std::string text;
        for (const auto &value : values)
            text += value + " ";
        return text;
    }

    moneymate::GoalContributionInput money(std::int64_t cents, const std::string &date = kToday)
    {
        return {cents, date, std::nullopt};
    }

    std::int64_t newGoal(std::int64_t user_id, const std::string &name, std::int64_t target)
    {
        return moneymate::SavingsGoalService(kToday).create(user_id, {name, target, "2026-12-24"})["id"].asInt64();
    }
} // namespace

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-goal-contributions-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    try
    {
        // Validation.
        const auto input = moneymate::validateGoalContribution(validBody());
        require(input.amount_cents == 25000 && input.date == kToday && input.note == "Birthday money",
                "valid input was not normalized");
        for (const Json::Value note : {Json::Value(""), Json::Value("   "), Json::Value(Json::nullValue)})
        {
            auto body = validBody();
            body["note"] = note;
            require(!moneymate::validateGoalContribution(body).note, "an empty note should mean no note");
        }
        auto no_note = validBody();
        no_note.removeMember("note");
        require(!moneymate::validateGoalContribution(no_note).note, "a missing note should mean no note");
        expectInvalid("note", std::string(201, 'x'), "invalid_note");
        expectInvalid("note", 5, "invalid_note");
        expectInvalid("amount_cents", Json::Value(), "invalid_money");
        for (const Json::Value amount : {Json::Value(0), Json::Value(-500), Json::Value(2.5), Json::Value("100")})
            expectInvalid("amount_cents", amount, "invalid_money");
        expectInvalid("date", Json::Value(), "invalid_date");
        expectInvalid("date", "2026-11-31", "invalid_date");
        auto extra = validBody();
        extra["goal_id"] = 1;
        expectError([&] { moneymate::validateGoalContribution(extra); }, drogon::k400BadRequest, "unknown_field");

        auto &database = moneymate::Database::instance();
        database.initialize(directory / "test.sqlite3", argv[1]);
        insertUser(1);
        insertUser(2, R"({"goal_alerts": false})");
        const moneymate::GoalContributionService service(kToday);
        const moneymate::SavingsGoalService goals(kToday);

        // Adding returns the contribution and the goal's new progress; 50% sends nothing.
        const auto laptop = newGoal(1, "Laptop", 10000);
        const auto first = service.add(1, laptop, {5000, "2026-11-10", std::string("Birthday money")});
        require(first["contribution"]["goal_id"].asInt64() == laptop &&
                    first["contribution"]["amount_cents"].asInt64() == 5000 &&
                    first["contribution"]["date"].asString() == "2026-11-10" &&
                    first["contribution"]["note"].asString() == "Birthday money" &&
                    first["contribution"]["created_at"].isString() && first["contribution"].size() == 6,
                "contribution has wrong fields: " + first.toStyledString());
        const auto &progress = first["goal"];
        require(progress["saved_cents"].asInt64() == 5000 && progress["remaining_cents"].asInt64() == 5000 &&
                    progress["percent_complete"].asInt64() == 50 && !progress["is_complete"].asBool() &&
                    progress["contribution_count"].asInt64() == 1 && progress["days_left"].asInt64() == 30 &&
                    progress["weekly_needed_cents"].asInt64() == 1000,
                "goal progress is wrong: " + progress.toStyledString());
        require(alerts(1).empty(), "50% should not notify");

        // Rules: no future dates, only your own goals.
        expectError([&] { service.add(1, laptop, money(100, "2026-11-25")); },
                    drogon::k422UnprocessableEntity, "contribution_date_in_future");
        expectError([&] { service.add(2, laptop, money(100)); }, drogon::k404NotFound, "goal_not_found");
        expectError([&] { service.add(1, 999999, money(100)); }, drogon::k404NotFound, "goal_not_found");
        require(goals.get(1, laptop)["saved_cents"].asInt64() == 5000, "rejected contributions were saved");

        // 80% sends one alert; more progress below 100% does not repeat it.
        const auto at_eighty = service.add(1, laptop, money(3000, "2026-11-20"));
        require(at_eighty["goal"]["percent_complete"].asInt64() == 80, "should be at 80%");
        require(alerts(1) == std::vector<std::string>{"goal_80_percent"}, "80% should notify once: " + join(alerts(1)));
        const auto ninety = service.add(1, laptop, money(1000, "2026-11-01"));
        require(ninety["goal"]["percent_complete"].asInt64() == 90 && alerts(1).size() == 1, "90% should not notify again");
        // 99.99% still rounds down, so it never shows 100 before the goal is complete.
        const auto almost = service.add(1, laptop, money(999));
        require(almost["goal"]["percent_complete"].asInt64() == 99 && !almost["goal"]["is_complete"].asBool() &&
                    alerts(1).size() == 1,
                "99.99% is not complete");

        // 100% sends the second alert; saving more than the target goes above 100% without new alerts.
        const auto done = service.add(1, laptop, money(1));
        require(done["goal"]["is_complete"].asBool() && done["goal"]["percent_complete"].asInt64() == 100 &&
                    done["goal"]["remaining_cents"].asInt64() == 0 && done["goal"]["weekly_needed_cents"].asInt64() == 0,
                "goal should be complete: " + done["goal"].toStyledString());
        require(alerts(1) == std::vector<std::string>{"goal_80_percent", "goal_100_percent"},
                "100% should notify: " + join(alerts(1)));
        const auto extra_saved = service.add(1, laptop, money(500));
        require(extra_saved["goal"]["percent_complete"].asInt64() == 105 && alerts(1).size() == 2,
                "saving extra should go above 100% without notifying");

        // List: newest date first, then newest added first.
        const auto listed = service.list(1, laptop)["items"];
        require(listed.size() == 6, "expected six contributions");
        const std::vector<std::string> dates = {kToday, kToday, kToday, "2026-11-20", "2026-11-10", "2026-11-01"};
        for (Json::ArrayIndex index = 0; index < listed.size(); ++index)
            require(listed[index]["date"].asString() == dates[index], "contributions are not newest first");
        require(listed[0]["amount_cents"].asInt64() == 500 && listed[0]["note"].isNull(), "newest contribution first");
        expectError([&] { service.list(2, laptop); }, drogon::k404NotFound, "goal_not_found");

        // Delete: progress goes down, old alerts stay, and reaching 100% again does not repeat them.
        const auto other_goal = newGoal(1, "Trip", 50000);
        expectError([&] { service.remove(2, laptop, listed[0]["id"].asInt64()); }, drogon::k404NotFound,
                    "goal_not_found");
        expectError([&] { service.remove(1, other_goal, listed[0]["id"].asInt64()); }, drogon::k404NotFound,
                    "contribution_not_found");
        expectError([&] { service.remove(1, laptop, 999999); }, drogon::k404NotFound, "contribution_not_found");
        service.remove(1, laptop, listed[0]["id"].asInt64());
        service.remove(1, laptop, listed[1]["id"].asInt64());
        require(goals.get(1, laptop)["saved_cents"].asInt64() == 9999 && alerts(1).size() == 2,
                "delete should lower progress and keep alerts");
        service.add(1, laptop, money(1));
        require(alerts(1).size() == 2, "reaching 100% again should not notify again");

        // A jump straight to 100% sends only the 100% alert.
        const auto quick = newGoal(1, "Concert", 1000);
        service.add(1, quick, money(1000));
        require(alerts(1).size() == 3 && alerts(1).back() == "goal_100_percent", "a jump should send only 100%");

        // Raising the target lets the alerts fire again for the new amount.
        const auto raised = goals.update(1, laptop, {"Laptop", 20000, "2026-12-24"});
        require(raised["percent_complete"].asInt64() == 50 && !raised["is_complete"].asBool() && alerts(1).size() == 3,
                "raising the target should lower progress without notifying");
        service.add(1, laptop, money(6000));
        require(alerts(1).size() == 4 && alerts(1).back() == "goal_80_percent", "80% of the new target should notify");

        // Lowering the target in an edit can reach a threshold too.
        const auto bike = newGoal(1, "Bike", 10000);
        service.add(1, bike, money(5000));
        goals.update(1, bike, {"Bike", 6000, "2026-12-24"});
        require(alerts(1).size() == 5 && alerts(1).back() == "goal_80_percent", "editing the target should notify");

        // Users who turned goal alerts off get none.
        const auto quiet = newGoal(2, "Phone", 1000);
        service.add(2, quiet, money(1000));
        require(alerts(2).empty(), "goal_alerts false should stop notifications");

        // Deleting a goal deletes its contributions.
        goals.remove(1, quick);
        require(database.client()->execSqlSync("SELECT 1 FROM goal_contributions WHERE goal_id = ?", quick).empty(),
                "contributions should be deleted with their goal");
        require(alerts(1).size() == 5, "deleting a goal keeps its notifications");

        // Contributions are not spending.
        require(database.client()->execSqlSync("SELECT 1 FROM user_expenses").empty(),
                "contributions should not create transactions");

        // The database enforces its own rules too.
        bool rejected = false;
        try
        {
            database.client()->execSqlSync(
                "INSERT INTO goal_contributions(goal_id, amount_cents, date, created_at) VALUES (?, 0, ?, 't')",
                laptop, kToday);
        }
        catch (const std::exception &)
        {
            rejected = true;
        }
        require(rejected, "database accepted a zero contribution");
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
