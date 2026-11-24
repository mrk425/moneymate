#include "moneymate/DashboardService.h"
#include "moneymate/Database.h"
#include "moneymate/Errors.h"
#include "moneymate/MonthEndReportService.h"
#include "moneymate/SpendingService.h"

#include <cstdint>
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

    void sql(const std::string &statement)
    {
        moneymate::Database::instance().client()->execSqlSync(statement);
    }

    void insertUser(std::int64_t id)
    {
        moneymate::Database::instance().client()->execSqlSync(
            "INSERT INTO users(id, name, email, username, password_hash, preferences, created_at) "
            "VALUES (?, ?, ?, ?, 'unused', '{}', strftime('%Y-%m-%dT%H:%M:%SZ', 'now'))",
            id, "Person " + std::to_string(id), "user" + std::to_string(id) + "@example.com",
            "person_" + std::to_string(id));
    }

    void expectError(const std::function<void()> &action, const std::string &code, const std::string &message)
    {
        try
        {
            action();
        }
        catch (const moneymate::DomainError &error)
        {
            require(error.status() == drogon::k400BadRequest && error.code() == code,
                    message + " (got " + error.code() + ")");
            return;
        }
        throw std::runtime_error(message + " (no error)");
    }

    Json::Value breakdown(std::int64_t user_id, const std::string &from, const std::string &to)
    {
        return moneymate::SpendingService().byCategory(user_id, {from, to});
    }

    void requireCategory(const Json::Value &item, const std::string &category, std::int64_t amount,
                         double percent, std::int64_t entries)
    {
        require(item["category"].asString() == category && item["amount_cents"].asInt64() == amount &&
                    item["percent"].asDouble() == percent && item["entry_count"].asInt64() == entries,
                "unexpected row for " + category + ": " + item.toStyledString());
    }
} // namespace

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    const auto directory = std::filesystem::temp_directory_path() /
                           ("moneymate-spending-by-category-" + std::to_string(getpid()));
    std::filesystem::create_directories(directory);
    try
    {
        // Percent rounding: tenths of a percent, half up.
        require(moneymate::percentTenths(3000, 5700) == 526, "3000 of 5700 should be 52.6%");
        require(moneymate::percentTenths(2700, 5700) == 474, "2700 of 5700 should be 47.4%");
        require(moneymate::percentTenths(1, 16) == 63, "6.25% should round up to 6.3%");
        require(moneymate::percentTenths(15, 16) == 938, "93.75% should round up to 93.8%");
        require(moneymate::percentTenths(1, 3) == 333, "1 of 3 should be 33.3%");
        require(moneymate::percentTenths(7, 7) == 1000, "everything should be 100%");
        require(moneymate::percentTenths(0, 0) == 0, "an empty total should give 0%");
        require(moneymate::percentTenths(INT64_MAX / 2, INT64_MAX / 2) == 1000, "huge amounts must not overflow");

        // Date ranges.
        const auto month = moneymate::currentUtcMonthRange();
        require(month.from == moneymate::currentUtcMonth() + "-01" && month.to.substr(0, 8) == month.from.substr(0, 8) &&
                    month.to >= month.from.substr(0, 8) + "28",
                "current month range is wrong: " + month.from + " to " + month.to);
        const auto none = moneymate::validateDateRange(std::nullopt, std::nullopt);
        require(none.from == month.from && none.to == month.to, "no dates should mean the current month");
        const auto one_day = moneymate::validateDateRange("2026-11-05", "2026-11-05");
        require(one_day.from == "2026-11-05" && one_day.to == "2026-11-05", "a one-day range should be allowed");
        expectError([] { moneymate::validateDateRange("2026-11-01", std::nullopt); }, "invalid_date_range",
                    "only from should be rejected");
        expectError([] { moneymate::validateDateRange(std::nullopt, "2026-11-30"); }, "invalid_date_range",
                    "only to should be rejected");
        expectError([] { moneymate::validateDateRange("2026-11-30", "2026-11-01"); }, "invalid_date_range",
                    "from after to should be rejected");
        for (const auto *bad : {"2026-02-30", "2026-13-01", "2026-1-01", "november", ""})
        {
            expectError([bad] { moneymate::validateDateRange(std::string(bad), "2026-12-31"); }, "invalid_date",
                        std::string("bad from date should be rejected: ") + bad);
            expectError([bad] { moneymate::validateDateRange("2026-01-01", std::string(bad)); }, "invalid_date",
                        std::string("bad to date should be rejected: ") + bad);
        }

        auto &database = moneymate::Database::instance();
        database.initialize(directory / "test.sqlite3", argv[1]);
        for (std::int64_t id = 1; id <= 3; ++id)
            insertUser(id);
        sql("INSERT INTO groups(id, name, created_by, created_at) VALUES (1, 'Apartment', 1, '2026-09-01T00:00:00Z')");
        sql("INSERT INTO group_members(group_id, user_id) VALUES (1, 1), (1, 2)");
        sql("INSERT INTO settlements(id, group_id, from_user, to_user, amount_cents, created_at) VALUES "
            "(1, 1, 1, 2, 1500, '2026-11-12T18:00:00Z')");
        sql("INSERT INTO user_expenses(user_id, title, category, amount_cents, date, type, created_at, "
            "source_settlement_id) VALUES "
            "(1, 'Lunch', 'dining', 1200, '2026-11-05', 'expense', 't', NULL), "
            "(1, 'Costco', 'groceries', 1000, '2026-11-01', 'expense', 't', NULL), "
            "(1, 'Market', 'groceries', 2000, '2026-11-30', 'expense', 't', NULL), "
            "(1, 'Settlement: Apartment', 'dining', 1500, '2026-11-12', 'expense', 't', 1), "
            "(1, 'Part-time job', 'income', 50000, '2026-11-01', 'income', 't', NULL), "
            "(1, 'Rent', 'housing', 90000, '2026-10-31', 'expense', 't', NULL), "
            "(1, 'Concert', 'entertainment', 4000, '2026-12-01', 'expense', 't', NULL), "
            "(2, 'Not yours', 'dining', 999, '2026-11-05', 'expense', 't', NULL), "
            "(3, 'Snack', 'dining', 1, '2026-11-02', 'expense', 't', NULL), "
            "(3, 'Train', 'transportation', 15, '2026-11-02', 'expense', 't', NULL)");

        // A whole month: settlements count, income and other months and users do not.
        const auto november = breakdown(1, "2026-11-01", "2026-11-30");
        require(november["from"].asString() == "2026-11-01" && november["to"].asString() == "2026-11-30",
                "range not echoed");
        require(november["total_cents"].asInt64() == 5700 && november["entry_count"].asInt64() == 4,
                "November total is wrong: " + november.toStyledString());
        require(november["categories"].size() == 2, "expected two categories in November");
        requireCategory(november["categories"][0], "groceries", 3000, 52.6, 2);
        requireCategory(november["categories"][1], "dining", 2700, 47.4, 2);

        // Matches the month-end report for the same month.
        const auto report = moneymate::MonthEndReportService().build(1, "2026-11");
        require(report["spent_cents"].asInt64() == november["total_cents"].asInt64(),
                "total disagrees with the month-end report");
        require(report["spending_by_category"].size() == november["categories"].size(),
                "category count disagrees with the month-end report");
        for (Json::ArrayIndex index = 0; index < november["categories"].size(); ++index)
        {
            const auto &mine = november["categories"][index];
            const auto &theirs = report["spending_by_category"][index];
            require(mine["category"] == theirs["category"] && mine["amount_cents"] == theirs["amount_cents"],
                    "category breakdown disagrees with the month-end report");
        }

        // Both ends of the range are included, and the range can cross months.
        const auto edges = breakdown(1, "2026-11-12", "2026-12-01");
        require(edges["total_cents"].asInt64() == 7500 && edges["categories"].size() == 3, "edge range is wrong");
        requireCategory(edges["categories"][0], "entertainment", 4000, 53.3, 1);
        requireCategory(edges["categories"][1], "groceries", 2000, 26.7, 1);
        requireCategory(edges["categories"][2], "dining", 1500, 20.0, 1);
        const auto single = breakdown(1, "2026-11-05", "2026-11-05");
        require(single["total_cents"].asInt64() == 1200 && single["categories"].size() == 1, "one-day range is wrong");
        requireCategory(single["categories"][0], "dining", 1200, 100.0, 1);

        // Rounding can make the percents add up to 100.1.
        const auto rounded = breakdown(3, "2026-11-01", "2026-11-30");
        requireCategory(rounded["categories"][0], "transportation", 15, 93.8, 1);
        requireCategory(rounded["categories"][1], "dining", 1, 6.3, 1);

        // No spending in the range.
        const auto empty = breakdown(1, "2027-01-01", "2027-01-31");
        require(empty["total_cents"].asInt64() == 0 && empty["entry_count"].asInt64() == 0 &&
                    empty["categories"].isArray() && empty["categories"].empty(),
                "an empty range should return zeros and no categories");
        const auto income_only = breakdown(2, "2026-10-01", "2026-10-31");
        require(income_only["total_cents"].asInt64() == 0, "user 2 has nothing in October");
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
