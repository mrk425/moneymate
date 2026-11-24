#include "moneymate/BudgetRepository.h"
#include "moneymate/BudgetPeriod.h"
#include "moneymate/Database.h"
#include "moneymate/Errors.h"
#include "moneymate/ReportService.h"

#include <filesystem>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

#include <unistd.h>

namespace {
void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}
void insertUser(std::int64_t id) {
    moneymate::Database::instance().client()->execSqlSync(
        "INSERT INTO users(id,name,email,username,password_hash,preferences,created_at) "
        "VALUES(?,'User',?,?, 'unused','{}',strftime('%Y-%m-%dT%H:%M:%SZ','now'))",
        id, "report" + std::to_string(id) + "@example.com", "report_" + std::to_string(id));
}
void insertExpense(std::int64_t user_id,
                   std::optional<std::int64_t> budget_id,
                   const std::string& category,
                   std::int64_t amount,
                   const std::string& date,
                   const std::string& type = "expense") {
    moneymate::Database::instance().client()->execSqlSync(
        "INSERT INTO user_expenses(user_id,title,category,amount_cents,date,type,budget_id,created_at) "
        "VALUES(?,'Entry',?,?,?,?,?,strftime('%Y-%m-%dT%H:%M:%SZ','now'))",
        user_id, category, amount, date, type, budget_id);
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-reports-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    try {
        moneymate::Database::instance().initialize(directory / "test.sqlite3", argv[1]);
        insertUser(1); insertUser(2);
        moneymate::BudgetRepository budgets;
        const auto budget = budgets.create(1, {"Monthly", {{"dining", 20000}, {"other", 5000}}});
        const auto other = budgets.create(2, {"Private", {{"dining", 99999}, {"other", 1}}});
        insertExpense(1, budget.id, "dining", 12000, "2026-11-05");
        insertExpense(1, budget.id, "dining", 9000, "2026-10-31");
        insertExpense(1, std::nullopt, "dining", 7000, "2026-11-06");
        insertExpense(1, std::nullopt, "income", 100000, "2026-11-01", "income");
        insertExpense(2, other.id, "dining", 88888, "2026-11-05");
        moneymate::ReportService service;
        const auto report = service.monthly(1, budget.id, 2026, 11);
        require(report["period"].asString() == "2026-11" && report["budget_id"].asInt64() == budget.id,
                "report identity is wrong");
        require(report["categories"].size() == 2, "report category count is wrong");
        require(report["categories"][0]["category"].asString() == "dining" &&
                    report["categories"][0]["actual_amount_cents"].asInt64() == 12000 &&
                    report["categories"][0]["difference_cents"].asInt64() == 8000,
                "dining report is wrong");
        require(report["totals"]["planned_amount_cents"].asInt64() == 25000 &&
                    report["totals"]["actual_amount_cents"].asInt64() == 12000 &&
                    report["totals"]["difference_cents"].asInt64() == 13000,
                "report totals are wrong");
        const auto csv = service.monthlyCsv(1, budget.id, 2026, 11);
        require(csv.find("category,planned_amount_cents,actual_amount_cents,difference_cents\r\n") == 0 &&
                    csv.find("dining,20000,12000,8000\r\n") != std::string::npos &&
                    csv.find("total,25000,12000,13000\r\n") != std::string::npos,
                "CSV report is wrong");
        try {
            service.monthly(2, budget.id, 2026, 11);
            throw std::runtime_error("report leaked another user's budget");
        } catch (const moneymate::DomainError& error) {
            require(error.code() == "budget_not_found", "wrong ownership error");
        }
        try {
            service.monthly(1, budget.id, 2026, 13);
            throw std::runtime_error("invalid report month accepted");
        } catch (const moneymate::DomainError& error) {
            require(error.code() == "invalid_report_period", "wrong period error");
        }
        const auto year_week = moneymate::weekForDate("2026-01-01");
        require(year_week.start == "2025-12-29" && year_week.end == "2026-01-04" &&
                    year_week.next_start == "2026-01-05", "week crossing a year is wrong");
        const auto weekly = budgets.create(1, {"Weekly", {{"dining", 15000}, {"other", 5000}}, "weekly"});
        insertExpense(1, weekly.id, "dining", 2000, "2025-12-29");
        insertExpense(1, weekly.id, "dining", 3000, "2026-01-04");
        insertExpense(1, weekly.id, "dining", 4000, "2026-01-05");
        insertExpense(1, std::nullopt, "dining", 6000, "2026-01-01");
        const auto weekly_report = service.weekly(1, weekly.id, "2025-12-29");
        require(weekly_report["week_start"].asString() == "2025-12-29" &&
                    weekly_report["week_end"].asString() == "2026-01-04" &&
                    weekly_report["totals"]["actual_amount_cents"].asInt64() == 5000,
                "weekly report includes wrong dates or unlinked expenses");
        require(service.weeklyCsv(1, weekly.id, "2025-12-29").find(
                    "dining,15000,5000,10000\r\n") != std::string::npos,
                "weekly CSV is wrong");
        for (const auto& date : {"2026-01-01", "2026-02-30", "bad"}) {
            try {
                service.weekly(1, weekly.id, date);
                throw std::runtime_error("invalid week start accepted");
            } catch (const moneymate::DomainError& error) {
                require(error.code() == "invalid_week_start", "wrong week error");
            }
        }
        try {
            service.weekly(2, weekly.id, "2025-12-29");
            throw std::runtime_error("weekly report leaked another user's budget");
        } catch (const moneymate::DomainError& error) {
            require(error.code() == "budget_not_found", "wrong weekly ownership error");
        }
        for (int mismatch = 0; mismatch < 2; ++mismatch) {
            try {
                if (mismatch == 0) service.monthly(1, weekly.id, 2026, 1);
                else service.weekly(1, budget.id, "2025-12-29");
                throw std::runtime_error("wrong-frequency report accepted");
            } catch (const moneymate::DomainError& error) {
                require(error.code() == "budget_period_mismatch", "wrong frequency error");
            }
        }
        const auto overflow = budgets.create(
            1, {"Overflow", {{"dining", std::numeric_limits<std::int64_t>::max()},
                              {"other", std::numeric_limits<std::int64_t>::max()}}});
        bool overflowed = false;
        try { service.monthly(1, overflow.id, 2026, 11); }
        catch (const std::overflow_error&) { overflowed = true; }
        require(overflowed, "report total overflow was not rejected");
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        std::filesystem::remove_all(directory);
        return 1;
    }
    std::filesystem::remove_all(directory);
    return 0;
}
