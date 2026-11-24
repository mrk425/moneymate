#include "moneymate/BudgetRepository.h"
#include "moneymate/BudgetPeriod.h"
#include "moneymate/Database.h"
#include "moneymate/DashboardService.h"
#include "moneymate/ExpenseService.h"
#include "moneymate/GroupRepository.h"
#include "moneymate/NotificationService.h"
#include "moneymate/PersonalExpenseService.h"
#include "moneymate/SettlementService.h"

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
int countAlerts(const Json::Value& notifications, const std::string& subject,
                const std::string& type) {
    int count = 0;
    for (const auto& item : notifications["items"])
        if (item["message"].asString().find(subject) != std::string::npos &&
            item["type"].asString() == type) ++count;
    return count;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-alerts-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    try {
        moneymate::Database::instance().initialize(directory / "test.sqlite3", argv[1]);
        insertUser(1); insertUser(2); insertUser(3, R"({"budget_alerts":false})");
        insertUser(4); insertUser(5); insertUser(6); insertUser(7); insertUser(8);
        moneymate::BudgetRepository budgets;
        const auto first = budgets.create(1, {"Monthly", {{"dining", 10000}, {"other", 1000}}});
        const auto direct = budgets.create(2, {"Monthly", {{"dining", 10000}, {"other", 1000}}});
        const auto disabled = budgets.create(3, {"Monthly", {{"dining", 10000}, {"other", 1000}}});
        const auto past = budgets.create(4, {"Monthly", {{"dining", 10000}, {"other", 1000}}});
        const auto today = moneymate::currentBudgetUtcDate();
        moneymate::PersonalExpenseService expenses;
        const auto first_expense = expenses.create(1, expense("Dinner", 8000, today, first.id));
        auto notifications = moneymate::NotificationService().list(1, 1, 50);
        require(countAlerts(notifications, "dining", "budget_80_percent") == 1,
                "80 percent alert missing");
        expenses.create(1, expense("Dessert", 2000, today, first.id));
        notifications = moneymate::NotificationService().list(1, 1, 50);
        require(countAlerts(notifications, "dining", "budget_100_percent") == 1 &&
                    countAlerts(notifications, "overall", "budget_80_percent") == 1,
                "100 percent alert missing after 80 percent");
        moneymate::NotificationService().markRead(
            1, notifications["items"][0]["id"].asInt64());
        auto changed = expense("Dinner", 8500, today, first.id);
        expenses.update(1, first_expense["id"].asInt64(), changed);
        require(moneymate::NotificationService().list(1, 1, 50)["items"].size() == 3,
                "read alert was recreated");

        expenses.create(2, expense("Large", 10000, today, direct.id));
        notifications = moneymate::NotificationService().list(2, 1, 50);
        require(countAlerts(notifications, "dining", "budget_100_percent") == 1 &&
                    countAlerts(notifications, "dining", "budget_80_percent") == 0,
                "direct jump should create only 100 percent");
        expenses.create(3, expense("Muted", 10000, today, disabled.id));
        require(moneymate::NotificationService().list(3, 1, 50)["items"].empty(),
                "disabled alerts created a notification");
        expenses.create(4, expense("Old", 10000, "2000-01-01", past.id));
        require(moneymate::NotificationService().list(4, 1, 50)["items"].empty(),
                "historical expense created an alert");

        const auto week = moneymate::currentWeek();
        const auto weekly = budgets.create(5, {"Weekly", {{"dining", 10000}, {"other", 1000}}, "weekly"});
        expenses.create(5, expense("Weekly dinner", 8000, today, weekly.id));
        notifications = moneymate::NotificationService().list(5, 1, 50);
        require(countAlerts(notifications, "dining", "budget_80_percent") == 1 &&
                    notifications["items"][0]["message"].asString().find("weekly") != std::string::npos,
                "weekly category alert missing");
        expenses.create(5, expense("Weekly dessert", 2000, today, weekly.id));
        moneymate::PersonalExpenseInput unlinked{"Coffee", "dining", 1000, today, "expense", std::nullopt};
        expenses.create(5, unlinked);
        notifications = moneymate::NotificationService().list(5, 1, 50);
        require(countAlerts(notifications, "dining", "budget_100_percent") == 1 &&
                    countAlerts(notifications, "overall", "budget_100_percent") == 1,
                "weekly category or overall alert missing");
        unlinked.date = week.next_start;
        expenses.create(5, unlinked);
        require(moneymate::NotificationService().list(5, 1, 50)["items"].size() ==
                    notifications["items"].size(), "next-week expense changed current alerts");

        budgets.create(6, {"First", {{"other", 1000}}, "weekly"});
        budgets.create(6, {"Second", {{"other", 1000}}, "weekly"});
        unlinked.date = today;
        unlinked.amount_cents = 1600;
        expenses.create(6, unlinked);
        notifications = moneymate::NotificationService().list(6, 1, 50);
        require(countAlerts(notifications, "overall", "budget_80_percent") == 1 &&
                    notifications["items"].size() == 1,
                "multiple weekly budgets should make one aggregate overall alert");
        unlinked.amount_cents = 400;
        expenses.create(6, unlinked);
        notifications = moneymate::NotificationService().list(6, 1, 50);
        require(countAlerts(notifications, "overall", "budget_100_percent") == 1,
                "aggregate weekly total did not reach 100 percent");

        budgets.create(7, {"Weekly settlement", {{"other", 1000}}, "weekly"});
        moneymate::GroupRepository groups;
        const auto group = groups.create("Shared", 7);
        groups.addMember(group.id, 8);
        moneymate::ExpenseService().create(7, group.id,
            moneymate::ExpenseCreateInput{"Shared item", "", 1000, 7, {{7, 1000}}, "other"});
        const auto before_settlement = moneymate::NotificationService().list(7, 1, 50);
        require(countAlerts(before_settlement, "overall", "budget_100_percent") == 1 &&
                    countAlerts(before_settlement, "other", "budget_100_percent") == 1,
                "group share did not trigger overall and category alerts");
        moneymate::SettlementService().create(
            7, group.id, moneymate::SettlementCreateInput{7, 8, 1000});
        notifications = moneymate::NotificationService().list(7, 1, 50);
        require(countAlerts(notifications, "overall", "budget_100_percent") == 1 &&
                    notifications["items"].size() == before_settlement["items"].size(),
                "settlement created duplicate spending alerts");

        budgets.create(8, {"Monthly overall", {{"other", 1000}}});
        unlinked.amount_cents = 1000;
        expenses.create(8, unlinked);
        notifications = moneymate::NotificationService().list(8, 1, 50);
        require(countAlerts(notifications, "overall", "budget_100_percent") == 1 &&
                    notifications["items"].size() == 1,
                "unlinked expense did not count toward monthly overall budget");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        std::filesystem::remove_all(directory);
        return 1;
    }
    std::filesystem::remove_all(directory);
    return 0;
}
