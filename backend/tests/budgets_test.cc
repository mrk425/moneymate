#include "moneymate/BudgetRepository.h"
#include "moneymate/BudgetService.h"
#include "moneymate/Database.h"
#include "moneymate/Errors.h"
#include "moneymate/Validation.h"

#include <filesystem>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>

#include <unistd.h>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void insertUser(std::int64_t id) {
    moneymate::Database::instance().client()->execSqlSync(
        "INSERT INTO users(id, name, email, username, password_hash, preferences, created_at) "
        "VALUES (?, ?, ?, ?, 'unused', '{}', strftime('%Y-%m-%dT%H:%M:%SZ', 'now'))",
        id, "User " + std::to_string(id), "user" + std::to_string(id) + "@example.com",
        "budget_user_" + std::to_string(id));
}

Json::Value budgetJson(bool include_other = true) {
    Json::Value value(Json::objectValue);
    value["name"] = "Monthly plan";
    value["categories"] = Json::Value(Json::arrayValue);
    Json::Value dining(Json::objectValue);
    dining["category"] = " Dining ";
    dining["planned_amount_cents"] = Json::Int64(20000);
    value["categories"].append(dining);
    if (include_other) {
        Json::Value other(Json::objectValue);
        other["category"] = "OTHER";
        other["planned_amount_cents"] = Json::Int64(10000);
        value["categories"].append(other);
    }
    return value;
}

void expectError(const std::function<void()>& operation,
                 drogon::HttpStatusCode status,
                 const std::string& code) {
    try {
        operation();
    } catch (const moneymate::DomainError& error) {
        require(error.status() == status && error.code() == code, "unexpected error: " + error.code());
        return;
    }
    throw std::runtime_error("expected error: " + code);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-budgets-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    try {
        auto& database = moneymate::Database::instance();
        database.initialize(directory / "test.sqlite3", argv[1]);
        insertUser(1);
        insertUser(2);

        const auto input = moneymate::validateBudget(budgetJson());
        require(!input.frequency, "omitted frequency should use the monthly default");
        require(input.categories[0].category == "dining" && input.categories[1].category == "other",
                "categories were not normalized");
        expectError([&] { moneymate::validateBudget(budgetJson(false)); },
                    drogon::k422UnprocessableEntity, "missing_other_category");
        auto duplicate = budgetJson();
        duplicate["categories"].append(duplicate["categories"][0]);
        expectError([&] { moneymate::validateBudget(duplicate); },
                    drogon::k400BadRequest, "duplicate_category");
        for (const auto& invalid : {"daily", "Monthly", ""}) {
            auto bad = budgetJson();
            bad["frequency"] = invalid;
            expectError([&] { moneymate::validateBudget(bad); },
                        drogon::k400BadRequest, "invalid_frequency");
        }
        auto bad_type = budgetJson();
        bad_type["frequency"] = Json::nullValue;
        expectError([&] { moneymate::validateBudget(bad_type); },
                    drogon::k400BadRequest, "invalid_frequency");

        moneymate::BudgetRepository repository;
        const auto first = repository.create(1, input);
        require(first.frequency == "monthly", "new budget did not default to monthly");
        const auto second = repository.create(1, {"Second", {{"other", 5000}}});
        repository.create(2, {"Private", {{"other", 9999}}});
        require(repository.listForUser(1, 1, 1)[0].id == second.id, "budget ordering failed");
        require(repository.listForUser(1, 2, 1)[0].id == first.id, "budget pagination failed");
        require(!repository.findForUser(2, first.id), "budget ownership leaked");

        const auto weekly = repository.create(1, {"Weekly", {{"other", 3000}}, "weekly"});
        require(weekly.frequency == "weekly" &&
                    repository.findForUser(1, weekly.id)->frequency == "weekly",
                "weekly budget was not stored");
        require(repository.replace(1, weekly.id, {"Weekly edited", {{"other", 3500}}})
                    .second->frequency == "weekly",
                "omitted PUT frequency changed a weekly budget");
        require(repository.replace(1, weekly.id, {"Changed", {{"other", 3500}}, "monthly"})
                    .second->frequency == "monthly",
                "explicit frequency change failed");

        const auto [replace_result, replaced] = repository.replace(
            1, first.id, {"Updated", {{"groceries", 30000}, {"other", 12000}}});
        require(replace_result == moneymate::BudgetReplaceResult::Replaced &&
                    replaced->name == "Updated" && replaced->categories.size() == 2,
                "budget replacement failed");

        database.client()->execSqlSync(
            "INSERT INTO user_expenses(user_id, title, category, amount_cents, date, budget_id, created_at) "
            "VALUES (1, 'Food', 'groceries', 1000, '2026-11-01', ?, "
            "strftime('%Y-%m-%dT%H:%M:%SZ', 'now'))",
            first.id);
        require(repository.replace(1, first.id, {"No groceries", {{"other", 12000}}}).first ==
                    moneymate::BudgetReplaceResult::CategoryInUse,
                "linked category removal should fail");
        require(repository.remove(1, first.id) == moneymate::BudgetDeleteResult::InUse,
                "linked budget deletion should fail");
        require(repository.remove(2, second.id) == moneymate::BudgetDeleteResult::NotFound,
                "another user deleted a budget");
        require(repository.remove(1, second.id) == moneymate::BudgetDeleteResult::Deleted,
                "unused budget deletion failed");

        database.client()->execSqlSync(
            "CREATE TRIGGER fail_budget_category BEFORE INSERT ON budget_categories "
            "WHEN NEW.planned_amount_cents = 777 BEGIN SELECT RAISE(ABORT, 'forced'); END");
        bool failed = false;
        try {
            repository.create(1, {"Rollback", {{"other", 777}}});
        } catch (const std::exception&) {
            failed = true;
        }
        require(failed, "forced category failure did not fail");
        const auto rows = database.client()->execSqlSync(
            "SELECT count(*) AS count FROM budgets WHERE name = 'Rollback'");
        require(rows[0]["count"].as<int>() == 0, "failed create left a budget row");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        std::filesystem::remove_all(directory);
        return 1;
    }
    std::filesystem::remove_all(directory);
    return 0;
}
