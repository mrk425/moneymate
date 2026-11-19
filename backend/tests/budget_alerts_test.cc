#include "moneymate/BudgetRepository.h"
#include "moneymate/Database.h"
#include "moneymate/DashboardService.h"
#include "moneymate/NotificationService.h"
#include "moneymate/PersonalExpenseService.h"

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

#include <unistd.h>

namespace {
void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}
void insertUser(std::int64_t id, const std::string& preferences = "{}") {
    moneymate::Database::instance().client()->execSqlSync(
        "INSERT INTO users(id,name,email,username,password_hash,preferences,created_at) "
        "VALUES(?,'User',?,?, 'unused',?,strftime('%Y-%m-%dT%H:%M:%SZ','now'))",
        id, "alerts" + std::to_string(id) + "@example.com", "alerts_" + std::to_string(id), preferences);
}
moneymate::PersonalExpenseInput expense(const std::string& title,
                                         std::int64_t cents,
                                         const std::string& date,
                                         std::int64_t budget_id) {
    return {title, "dining", cents, date, "expense", budget_id};
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-alerts-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    try {
        moneymate::Database::instance().initialize(directory / "test.sqlite3", argv[1]);
        insertUser(1); insertUser(2); insertUser(3, R"({"budget_alerts":false})"); insertUser(4);
        moneymate::BudgetRepository budgets;
        const auto first = budgets.create(1, {"Monthly", {{"dining", 10000}, {"other", 1000}}});
        const auto direct = budgets.create(2, {"Monthly", {{"dining", 10000}, {"other", 1000}}});
        const auto disabled = budgets.create(3, {"Monthly", {{"dining", 10000}, {"other", 1000}}});
        const auto past = budgets.create(4, {"Monthly", {{"dining", 10000}, {"other", 1000}}});
        const auto today = moneymate::currentUtcMonth() + "-17";
        moneymate::PersonalExpenseService expenses;
        const auto first_expense = expenses.create(1, expense("Dinner", 8000, today, first.id));
        auto notifications = moneymate::NotificationService().list(1, 1, 50);
        require(notifications["items"].size() == 1 &&
                    notifications["items"][0]["type"].asString() == "budget_80_percent",
                "80 percent alert missing");
        expenses.create(1, expense("Dessert", 2000, today, first.id));
        notifications = moneymate::NotificationService().list(1, 1, 50);
        require(notifications["items"].size() == 2 &&
                    notifications["items"][0]["type"].asString() == "budget_100_percent",
                "100 percent alert missing after 80 percent");
        moneymate::NotificationService().markRead(
            1, notifications["items"][1]["id"].asInt64());
        auto changed = expense("Dinner", 8500, today, first.id);
        expenses.update(1, first_expense["id"].asInt64(), changed);
        require(moneymate::NotificationService().list(1, 1, 50)["items"].size() == 2,
                "read alert was recreated");

        expenses.create(2, expense("Large", 10000, today, direct.id));
        notifications = moneymate::NotificationService().list(2, 1, 50);
        require(notifications["items"].size() == 1 &&
                    notifications["items"][0]["type"].asString() == "budget_100_percent",
                "direct jump should create only 100 percent");
        expenses.create(3, expense("Muted", 10000, today, disabled.id));
        require(moneymate::NotificationService().list(3, 1, 50)["items"].empty(),
                "disabled alerts created a notification");
        expenses.create(4, expense("Old", 10000, "2000-01-01", past.id));
        require(moneymate::NotificationService().list(4, 1, 50)["items"].empty(),
                "historical expense created an alert");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        std::filesystem::remove_all(directory);
        return 1;
    }
    std::filesystem::remove_all(directory);
    return 0;
}
