// Manage categories (CategoryService) and Import transactions (TransactionImportService).

#include "moneymate/BudgetRepository.h"
#include "moneymate/BudgetService.h"
#include "moneymate/CategoryService.h"
#include "moneymate/Database.h"
#include "moneymate/Errors.h"
#include "moneymate/PersonalExpenseRepository.h"
#include "moneymate/PersonalExpenseService.h"
#include "moneymate/RecurringExpenseService.h"
#include "moneymate/TransactionImportService.h"
#include "moneymate/Validation.h"

#include <filesystem>
#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

#include <unistd.h>

namespace {
using namespace moneymate;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void expectError(const std::function<void()>& action, const std::string& code, const std::string& message) {
    try {
        action();
    } catch (const DomainError& error) {
        require(error.code() == code, message + " (got " + error.code() + ")");
        return;
    }
    throw std::runtime_error(message + " (no error)");
}

Json::Value parse(const std::string& text) {
    Json::Value value;
    Json::CharReaderBuilder builder;
    std::string errors;
    std::istringstream stream(text);
    Json::parseFromStream(builder, stream, &value, &errors);
    return value;
}

void insertUser(std::int64_t id) {
    Database::instance().client()->execSqlSync(
        "INSERT INTO users(id,name,email,username,password_hash,preferences,created_at) "
        "VALUES(?,'User',?,?, 'unused','{}',strftime('%Y-%m-%dT%H:%M:%SZ','now'))",
        id, "cat" + std::to_string(id) + "@example.com", "cat_" + std::to_string(id));
}

std::string categoryOf(std::int64_t expense_id) {
    return Database::instance()
        .client()
        ->execSqlSync("SELECT category FROM user_expenses WHERE id = ?", expense_id)[0]["category"]
        .as<std::string>();
}

std::int64_t count(const std::string& sql, std::int64_t user_id) {
    return Database::instance().client()->execSqlSync(sql, user_id)[0][0].as<std::int64_t>();
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-categories-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    try {
        // CSV and amount parsing.
        auto records = TransactionImportService::parseCsv(
            "\xEF\xBB\xBF" "Date,Title,Amount\r\n2026-11-01,\"Coffee, large\",4.50\r\n\r\n"
            "2026-11-02,\"Say \"\"hi\"\"\",\"1,200.00\"\n2026-11-03,\"Two\nlines\",3");
        require(records.size() == 4 && records[0][0] == "Date", "BOM and header");
        require(records[1][1] == "Coffee, large" && records[2][1] == "Say \"hi\"" && records[2][2] == "1,200.00",
                "quoted fields");
        require(records[3][1] == "Two\nlines" && records[3][2] == "3", "line break inside quotes");
        expectError([] { TransactionImportService::parseCsv("a,b\n\"open"); }, "invalid_csv", "unclosed quote");
        using Import = TransactionImportService;
        require(Import::parseAmount("12.5") == 1250 && Import::parseAmount("$1,234.56") == 123456 &&
                    Import::parseAmount("-4") == 400 && Import::parseAmount("(4.00)") == 400 &&
                    Import::parseAmount("CA$3") == 300 && Import::parseAmount("USD 7.05") == 705 &&
                    Import::parseAmount("€9") == 900 && Import::parseAmount(".5") == 50,
                "amounts");
        require(!Import::parseAmount("") && !Import::parseAmount("abc") && !Import::parseAmount("1.234") &&
                    !Import::parseAmount("1.2.3") && !Import::parseAmount("12 apples") &&
                    !Import::parseAmount("9999999999999") && !Import::parseAmount("$"),
                "bad amounts");

        // Category input.
        const auto input = validateCategory(parse(R"({"name":"  Coffee  ","icon":"cup.and.saucer.fill","color":"teal"})"));
        require(input.name == "Coffee" && input.icon == "cup.and.saucer.fill" && input.color == "teal", "category input");
        require(validateCategory(parse(R"({"name":"Café"})")).icon == "tag.fill", "default icon");
        expectError([] { validateCategory(parse(R"({"name":""})")); }, "invalid_name", "empty name");
        expectError([] { validateCategory(parse(R"({"name":"1234567890123456789012345678901"})")); }, "invalid_name",
                    "long name");
        expectError([] { validateCategory(parse(R"({"name":"A","icon":"rm -rf"})")); }, "invalid_icon", "bad icon");
        expectError([] { validateCategory(parse(R"({"name":"A","color":"black"})")); }, "invalid_color", "bad color");
        expectError([] { validateCategory(parse(R"({"name":"A","extra":1})")); }, "unknown_field", "extra field");
        require(isCustomCategoryKey("custom_12") && !isCustomCategoryKey("custom_") && !isCustomCategoryKey("custom_0") &&
                    !isCustomCategoryKey("custom_1a") && !isCustomCategoryKey("dining"),
                "custom keys");

        Database::instance().initialize(directory / "test.sqlite3", argv[1]);
        insertUser(1);
        insertUser(2);
        CategoryService categories;

        const auto coffee = categories.create(1, input);
        const auto coffee_key = coffee["key"].asString();
        require(coffee_key == "custom_" + std::to_string(coffee["id"].asInt64()) && coffee["name"] == "Coffee",
                "created category");
        expectError([&] { categories.create(1, validateCategory(parse(R"({"name":"coffee"})"))); }, "category_exists",
                    "duplicate name, any case");
        expectError([&] { categories.create(1, validateCategory(parse(R"({"name":"Dining"})"))); }, "category_exists",
                    "built-in name");
        categories.create(2, validateCategory(parse(R"({"name":"Coffee"})")));  // another user may reuse it
        const auto pets = categories.create(1, validateCategory(parse(R"({"name":"Pets","color":"orange"})")));
        auto list = categories.list(1);
        require(list["items"].size() == 2 && list["items"][0]["name"] == "Coffee" && list["items"][1]["name"] == "Pets",
                "list sorted by name");
        expectError([&] { categories.update(1, pets["id"].asInt64(), validateCategory(parse(R"({"name":"COFFEE"})"))); },
                    "category_exists", "rename onto another");
        require(categories.update(1, pets["id"].asInt64(), validateCategory(parse(R"({"name":"Pet care"})")))["name"] ==
                    "Pet care",
                "rename");
        expectError([&] { categories.update(2, pets["id"].asInt64(), input); }, "category_not_found",
                    "other users can't rename it");
        expectError([&] { categories.remove(2, pets["id"].asInt64()); }, "category_not_found",
                    "other users can't delete it");

        // Using custom categories: only their owner can.
        const auto client = Database::instance().client();
        const auto mine = PersonalExpenseService().create(1, {"Latte", coffee_key, 500, "2026-11-10", "expense", {}});
        require(mine["category"] == coffee_key, "expense with custom category");
        expectError([&] { PersonalExpenseService().create(2, {"Latte", coffee_key, 500, "2026-11-10", "expense", {}}); },
                    "invalid_category", "someone else's category");
        expectError([&] { PersonalExpenseService().create(1, {"Latte", "custom_999", 500, "2026-11-10", "expense", {}}); },
                    "invalid_category", "missing category");
        expectError([&] { validatePersonalExpense(parse(R"({"title":"Pay","category":")" + coffee_key +
                                                        R"(","amount_cents":5,"date":"2026-11-10","type":"income"})")); },
                    "invalid_category", "income can't use a custom category");
        expectError([&] { validateExpenseCreate(parse(R"({"title":"Pizza","amount_cents":900,"paid_by_user_id":1,)"
                                                      R"("splits":[{"user_id":1,"share_amount_cents":900}],"category":")" +
                                                      coffee_key + "\"}")); },
                    "invalid_category", "group expenses keep the built-in list");
        const auto recurring = RecurringExpenseService("2026-11-01").create(
            1, {"Beans", coffee_key, 1500, "monthly", "2026-12-05"});
        require(recurring["category"] == coffee_key, "recurring bill with custom category");
        BudgetRepository budgets;
        const auto budget_json = BudgetService().create(
            1, validateBudget(parse(R"({"name":"Monthly","categories":[{"category":")" + coffee_key +
                                    R"(","planned_amount_cents":3000},{"category":"other","planned_amount_cents":1000}]})")));
        const auto budget_id = budget_json["id"].asInt64();
        expectError([&] { BudgetService().create(2, validateBudget(parse(
                              R"({"name":"Monthly","categories":[{"category":")" + coffee_key +
                              R"(","planned_amount_cents":3000},{"category":"other","planned_amount_cents":1000}]})"))); },
                    "invalid_category", "budget with someone else's category");
        const auto linked = PersonalExpenseService().create(1, {"Mocha", coffee_key, 650, "2026-11-11", "expense", budget_id});
        require(CategoryService::label(client, 1, coffee_key) == "Coffee" &&
                    CategoryService::label(client, 1, "dining") == "Dining" &&
                    CategoryService::label(client, 2, coffee_key) == "Other",
                "labels");
        require(CategoryService::resolve(client, 1, " coffee ") == coffee_key &&
                    CategoryService::resolve(client, 1, "Dining") == "dining" &&
                    CategoryService::resolve(client, 1, coffee_key) == coffee_key &&
                    CategoryService::resolve(client, 2, coffee_key).empty() &&
                    CategoryService::resolve(client, 1, "Snacks").empty(),
                "resolve");

        // Deleting a category moves everything that used it to "other".
        categories.remove(1, coffee["id"].asInt64());
        require(categoryOf(mine["id"].asInt64()) == "other" && categoryOf(linked["id"].asInt64()) == "other",
                "entries move to other");
        const auto budget = budgets.findForUser(1, budget_id);
        require(budget && budget->categories.size() == 1 && budget->categories[0].category == "other" &&
                    budget->categories[0].planned_amount_cents == 4000,
                "budget line merges into other");
        require(count("SELECT COUNT(*) FROM recurring_expenses WHERE user_id = ? AND category = 'other'", 1) == 1,
                "recurring bill moves to other");
        require(categories.list(1)["items"].size() == 1, "category deleted");
        const auto reused = categories.create(1, validateCategory(parse(R"({"name":"Coffee"})")));
        require(reused["key"] != coffee_key, "a deleted category's key is never reused");

        // Import: preview first, then save.
        const std::string csv =
            "Date,Title,Category,Type,Amount,Source\n"
            "2026-11-20,Groceries run,Groceries,Expense,45.10,Personal\n"
            "2026/11/21,Pay day,,Income,\"1,500.00\",Personal\n"
            "2026-11-22,Treats,Pet care,Expense,$12,Personal\n"
            "2026-11-22,Mystery,Snacks,,3.00,\n"
            "2026-11-31,Bad date,Dining,Expense,5,\n"
            "2026-11-23,Free thing,Dining,Expense,0,\n"
            "2026-11-23,,Dining,Expense,5,\n"
            "2026-11-23,Wrong type,Dining,Refund,5,\n"
            "2026-11-10,Latte,Coffee,Expense,5.00,Personal\n";
        const auto before = count("SELECT COUNT(*) FROM user_expenses WHERE user_id = ?", 1);
        auto preview = TransactionImportService().import(1, csv, true);
        require(count("SELECT COUNT(*) FROM user_expenses WHERE user_id = ?", 1) == before, "dry run saves nothing");
        require(preview["total_rows"] == 9 && preview["ready_count"] == 4 && preview["duplicate_count"] == 1 &&
                    preview["error_count"] == 4 && preview["imported_count"] == 0,
                "preview counts: " + preview.toStyledString());
        const auto& rows = preview["rows"];
        require(rows[0]["line"] == 2 && rows[0]["category"] == "groceries" && rows[0]["amount_cents"] == 4510,
                "groceries row");
        require(rows[1]["type"] == "income" && rows[1]["category"] == "income" && rows[1]["date"] == "2026-11-21" &&
                    rows[1]["amount_cents"] == 150000,
                "income row");
        require(rows[2]["category"] == pets["key"], "custom category by name");
        require(rows[3]["category"] == "other" && rows[3]["type"] == "expense" &&
                    rows[3]["message"].asString().find("Snacks") != std::string::npos,
                "unknown category goes to other");
        require(rows[4]["status"] == "error" && rows[5]["status"] == "error" && rows[6]["status"] == "error" &&
                    rows[7]["status"] == "error" && !rows[4].isMember("title"),
                "bad rows");
        require(rows[8]["status"] == "duplicate", "already-imported row");

        const auto saved = TransactionImportService().import(1, csv, false);
        require(saved["imported_count"] == 4 && saved["ready_count"] == 0 && saved["rows"][0]["status"] == "imported",
                "import counts");
        require(count("SELECT COUNT(*) FROM user_expenses WHERE user_id = ?", 1) == before + 4, "rows saved");
        const auto again = TransactionImportService().import(1, csv, false);
        require(again["imported_count"] == 0 && again["duplicate_count"] == 5, "importing twice adds nothing");
        // Two identical rows in a new file are both new.
        const auto twice = TransactionImportService().import(
            1, "date,title,amount\n2026-11-25,Gum,1\n2026-11-25,Gum,1\n", false);
        require(twice["imported_count"] == 2, "identical rows in one file both import");

        expectError([] { TransactionImportService().import(1, "", false); }, "invalid_csv", "empty file");
        expectError([] { TransactionImportService().import(1, "Title,Amount\nA,1\n", false); }, "invalid_csv",
                    "missing Date column");
        std::string big = "Date,Title,Amount\n";
        for (int index = 0; index < 1001; ++index) big += "2026-11-01,Row,1\n";
        expectError([&] { TransactionImportService().import(1, big, true); }, "too_many_rows", "row limit");
        expectError([] { TransactionImportService().import(1, std::string(1'000'001, 'a'), true); }, "file_too_large",
                    "size limit");

        // List filters.
        PersonalExpenseFilter filter;
        filter.type = "income";
        auto found = PersonalExpenseRepository().listForUser(1, 1, 100, filter);
        require(found.size() == 1 && found[0].title == "Pay day", "type filter");
        filter = {};
        filter.from = "2026-11-21";
        filter.to = "2026-11-22";
        found = PersonalExpenseRepository().listForUser(1, 1, 100, filter);
        require(found.size() == 3, "date range filter, inclusive");
        filter = {};
        filter.source = "personal";
        const auto personal = PersonalExpenseRepository().listForUser(1, 1, 100, filter).size();
        filter.source = "recurring";
        require(PersonalExpenseRepository().listForUser(1, 1, 100, filter).empty() &&
                    personal == static_cast<std::size_t>(count("SELECT COUNT(*) FROM user_expenses WHERE user_id = ?", 1)),
                "source filter");

        std::cout << "category and import tests passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        std::filesystem::remove_all(directory);
        return 1;
    }
    std::filesystem::remove_all(directory);
    return 0;
}
