/*
This file applies the rules for recurring expenses, works out each one's next due date, and builds
their JSON. Another user's recurring expense is reported as not found.
*/

#include "moneymate/RecurringExpenseService.h"

#include "moneymate/Errors.h"
#include "moneymate/BudgetAlertService.h"
#include "moneymate/CategoryService.h"
#include "moneymate/Database.h"
#include "moneymate/RecurringExpenseRepository.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <stdexcept>
#include <utility>

namespace moneymate
{
    namespace
    {
        struct CivilDate
        {
            int year;
            int month;
            int day;
        };

        CivilDate parseDate(const std::string &text)
        {
            return {std::stoi(text.substr(0, 4)), std::stoi(text.substr(5, 2)), std::stoi(text.substr(8, 2))};
        }

        std::string formatDate(const CivilDate &date)
        {
            char buffer[16];
            std::snprintf(buffer, sizeof buffer, "%04d-%02d-%02d", date.year, date.month, date.day);
            return buffer;
        }

        int daysInMonth(int year, int month)
        {
            constexpr int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
            const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
            return days[month - 1] + (month == 2 && leap ? 1 : 0);
        }

        // Days since 1970-01-01 and back (Howard Hinnant's civil calendar algorithms).
        std::int64_t daysFromCivil(const CivilDate &date)
        {
            const std::int64_t year = date.year - (date.month <= 2 ? 1 : 0);
            const std::int64_t era = (year >= 0 ? year : year - 399) / 400;
            const std::int64_t year_of_era = year - era * 400;
            const std::int64_t month_index = (date.month + 9) % 12;
            const std::int64_t day_of_year = (153 * month_index + 2) / 5 + date.day - 1;
            const std::int64_t day_of_era = year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;
            return era * 146097 + day_of_era - 719468;
        }

        CivilDate civilFromDays(std::int64_t days)
        {
            days += 719468;
            const std::int64_t era = (days >= 0 ? days : days - 146096) / 146097;
            const std::int64_t day_of_era = days - era * 146097;
            const std::int64_t year_of_era =
                (day_of_era - day_of_era / 1460 + day_of_era / 36524 - day_of_era / 146096) / 365;
            const std::int64_t day_of_year = day_of_era - (365 * year_of_era + year_of_era / 4 - year_of_era / 100);
            const std::int64_t month_index = (5 * day_of_year + 2) / 153;
            const int day = static_cast<int>(day_of_year - (153 * month_index + 2) / 5 + 1);
            const int month = static_cast<int>(month_index < 10 ? month_index + 3 : month_index - 9);
            return {static_cast<int>(year_of_era + era * 400 + (month <= 2 ? 1 : 0)), month, day};
        }

        CivilDate addMonths(const CivilDate &start, int months)
        {
            const int index = start.year * 12 + (start.month - 1) + months;
            const int year = index / 12;
            const int month = index % 12 + 1;
            return {year, month, std::min(start.day, daysInMonth(year, month))};
        }

        std::string nextDate(const std::string &date)
        {
            return formatDate(civilFromDays(daysFromCivil(parseDate(date)) + 1));
        }

        std::string previousDate(const std::string &date)
        {
            return formatDate(civilFromDays(daysFromCivil(parseDate(date)) - 1));
        }

        void postSchedule(std::int64_t id, const std::string &through)
        {
            auto transaction = Database::instance().transaction();
            try
            {
                const auto rows = transaction->execSqlSync(
                    "SELECT user_id, title, category, amount_cents, frequency, start_date, "
                    "processed_through FROM recurring_expenses WHERE id = ?", id);
                if (rows.empty() || rows[0]["processed_through"].as<std::string>() >= through)
                    return;
                const auto &row = rows[0];
                const auto user_id = row["user_id"].as<std::int64_t>();
                const auto title = row["title"].as<std::string>();
                const auto category = row["category"].as<std::string>();
                const auto amount = row["amount_cents"].as<std::int64_t>();
                const auto frequency = row["frequency"].as<std::string>();
                const auto start = row["start_date"].as<std::string>();
                auto due = nextDueDate(start, frequency,
                                       nextDate(row["processed_through"].as<std::string>()));
                while (due <= through)
                {
                    const auto inserted = transaction->execSqlSync(
                        "INSERT INTO user_expenses(user_id, title, category, amount_cents, date, "
                        "type, budget_id, created_at, source_recurring_expense_id, recurring_due_date) "
                        "VALUES (?, ?, ?, ?, ?, 'expense', NULL, "
                        "strftime('%Y-%m-%dT%H:%M:%SZ', 'now'), ?, ?) "
                        "ON CONFLICT DO NOTHING RETURNING id",
                        user_id, title, category, amount, due, id, due);
                    if (!inserted.empty())
                        BudgetAlertService().evaluateRecurringExpense(transaction, user_id, category, due);
                    due = nextDueDate(start, frequency, nextDate(due));
                }
                transaction->execSqlSync(
                    "UPDATE recurring_expenses SET processed_through = ? WHERE id = ?",
                    through, id);
            }
            catch (...)
            {
                transaction->rollback();
                throw;
            }
        }

        Json::Value recurringJson(const RecurringExpenseRecord &record, const std::string &today)
        {
            Json::Value value(Json::objectValue);
            value["id"] = Json::Int64(record.id);
            value["title"] = record.title;
            value["category"] = record.category;
            value["amount_cents"] = Json::Int64(record.amount_cents);
            value["frequency"] = record.frequency;
            value["start_date"] = record.start_date;
            value["next_due_date"] = nextDueDate(
                record.start_date, record.frequency,
                std::max(today, nextDate(record.processed_through)));
            value["created_at"] = record.created_at;
            return value;
        }

        DomainError recurringNotFound()
        {
            return DomainError(drogon::k404NotFound, "recurring_expense_not_found", "Recurring expense not found");
        }
    } // namespace

    std::string currentUtcDate()
    {
        const auto now = std::time(nullptr);
        std::tm utc{};
        gmtime_r(&now, &utc);
        char buffer[16];
        std::strftime(buffer, sizeof buffer, "%Y-%m-%d", &utc);
        return buffer;
    }

    std::string nextDueDate(const std::string &start_date, const std::string &frequency, const std::string &today)
    {
        // YYYY-MM-DD strings compare in date order.
        if (start_date >= today)
            return start_date;
        const auto start = parseDate(start_date);
        const auto now = parseDate(today);

        if (frequency == "weekly" || frequency == "biweekly")
        {
            const std::int64_t step = frequency == "weekly" ? 7 : 14;
            const auto elapsed = daysFromCivil(now) - daysFromCivil(start);
            const auto periods = (elapsed + step - 1) / step;
            return formatDate(civilFromDays(daysFromCivil(start) + periods * step));
        }
        if (frequency != "monthly" && frequency != "yearly")
            throw std::invalid_argument("unknown frequency: " + frequency);

        const int step = frequency == "monthly" ? 1 : 12;
        int periods = ((now.year - start.year) * 12 + (now.month - start.month)) / step;
        while (formatDate(addMonths(start, periods * step)) < today)
            ++periods;
        return formatDate(addMonths(start, periods * step));
    }

    RecurringExpenseService::RecurringExpenseService(std::string today) : today_(std::move(today)) {}

    Json::Value RecurringExpenseService::create(std::int64_t requester_user_id,
                                                const RecurringExpenseInput &input) const
    {
        // The app sends the student's local date, and the server's "today" is UTC. Behind UTC
        // (Toronto in the evening) the student's today is already yesterday here, so a first due
        // date of yesterday still posts. Older dates are not backfilled.
        const auto yesterday = previousDate(today_);
        const auto first_posted_day = input.start_date == yesterday ? yesterday : today_;
        CategoryService::requireUsable(Database::instance().client(), requester_user_id, input.category);
        const auto created = RecurringExpenseRepository().create(
            requester_user_id, input, previousDate(first_posted_day));
        postSchedule(created.id, today_);
        auto posted = created;
        posted.processed_through = today_;
        return recurringJson(posted, today_);
    }

    Json::Value RecurringExpenseService::list(std::int64_t requester_user_id) const
    {
        std::vector<Json::Value> items;
        for (const auto &record : RecurringExpenseRepository().listForUser(requester_user_id))
            items.push_back(recurringJson(record, today_));
        std::stable_sort(items.begin(), items.end(), [](const Json::Value &left, const Json::Value &right)
                         { return left["next_due_date"].asString() < right["next_due_date"].asString(); });

        Json::Value response(Json::objectValue);
        response["items"] = Json::Value(Json::arrayValue);
        for (auto &item : items)
            response["items"].append(std::move(item));
        return response;
    }

    Json::Value RecurringExpenseService::update(std::int64_t requester_user_id,
                                                std::int64_t recurring_id,
                                                const RecurringExpenseInput &input) const
    {
        CategoryService::requireUsable(Database::instance().client(), requester_user_id, input.category);
        const auto updated = RecurringExpenseRepository().update(
            requester_user_id, recurring_id, input, today_);
        if (!updated)
            throw recurringNotFound();
        return recurringJson(*updated, today_);
    }

    void RecurringExpenseService::remove(std::int64_t requester_user_id, std::int64_t recurring_id) const
    {
        if (!RecurringExpenseRepository().remove(requester_user_id, recurring_id))
            throw recurringNotFound();
    }

    void RecurringExpenseService::postDueThrough() const
    {
        const auto schedules = Database::instance().client()->execSqlSync(
            "SELECT id FROM recurring_expenses WHERE processed_through < ? ORDER BY id", today_);
        for (const auto &row : schedules)
            postSchedule(row["id"].as<std::int64_t>(), today_);
    }

} // namespace moneymate
