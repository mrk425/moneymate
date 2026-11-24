/*
This file builds the spending-by-category breakdown for any date range. It counts the same entries
as the month-end report (expenses, including settlement entries; never income), so for a whole
month both give the same totals.
*/

#include "moneymate/SpendingService.h"

#include "moneymate/DashboardService.h"
#include "moneymate/Database.h"
#include "moneymate/Errors.h"
#include "moneymate/Validation.h"

#include <cstdio>
#include <stdexcept>

namespace moneymate
{
    namespace
    {
        std::string lastDayOfMonth(const std::string &month)
        {
            const int year = std::stoi(month.substr(0, 4));
            const int number = std::stoi(month.substr(5, 2));
            constexpr int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
            const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
            char buffer[16];
            std::snprintf(buffer, sizeof buffer, "%s-%02d", month.c_str(),
                          days[number - 1] + (number == 2 && leap ? 1 : 0));
            return buffer;
        }
    } // namespace

    DateRange currentUtcMonthRange()
    {
        const auto month = currentUtcMonth();
        return {month + "-01", lastDayOfMonth(month)};
    }

    DateRange validateDateRange(const std::optional<std::string> &from, const std::optional<std::string> &to)
    {
        if (!from && !to)
            return currentUtcMonthRange();
        if (!from || !to)
        {
            throw DomainError(drogon::k400BadRequest, "invalid_date_range",
                              "Give both from and to, or neither");
        }
        DateRange range{validateCalendarDate(*from, "from"), validateCalendarDate(*to, "to")};
        // YYYY-MM-DD strings compare in date order.
        if (range.from > range.to)
            throw DomainError(drogon::k400BadRequest, "invalid_date_range", "from must not be after to");
        return range;
    }

    std::int64_t percentTenths(std::int64_t amount_cents, std::int64_t total_cents)
    {
        if (total_cents <= 0)
            return 0;
        // 128-bit so amount * 2000 cannot overflow.
        const __int128 amount = amount_cents;
        const __int128 total = total_cents;
        return static_cast<std::int64_t>((amount * 2000 + total) / (2 * total));
    }

    Json::Value SpendingService::byCategory(std::int64_t user_id, const DateRange &range) const
    {
        const auto rows = Database::instance().client()->execSqlSync(
            "SELECT category, SUM(amount_cents) AS total, COUNT(*) AS entries FROM user_expenses "
            "WHERE user_id = ? AND type = 'expense' AND date BETWEEN ? AND ? "
            "GROUP BY category ORDER BY total DESC, category",
            user_id, range.from, range.to);

        std::int64_t total_cents = 0;
        std::int64_t entry_count = 0;
        for (const auto &row : rows)
        {
            if (__builtin_add_overflow(total_cents, row["total"].as<std::int64_t>(), &total_cents))
                throw std::overflow_error("spending total exceeds the supported range");
            entry_count += row["entries"].as<std::int64_t>();
        }

        Json::Value categories(Json::arrayValue);
        for (const auto &row : rows)
        {
            const auto amount = row["total"].as<std::int64_t>();
            Json::Value item(Json::objectValue);
            item["category"] = row["category"].as<std::string>();
            item["amount_cents"] = Json::Int64(amount);
            item["percent"] = static_cast<double>(percentTenths(amount, total_cents)) / 10.0;
            item["entry_count"] = Json::Int64(row["entries"].as<std::int64_t>());
            categories.append(item);
        }

        Json::Value response(Json::objectValue);
        response["from"] = range.from;
        response["to"] = range.to;
        response["total_cents"] = Json::Int64(total_cents);
        response["entry_count"] = Json::Int64(entry_count);
        response["categories"] = categories;
        return response;
    }

} // namespace moneymate
