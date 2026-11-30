/*
This file imports a CSV of transactions into the user's personal income and expenses. Rows are
checked one at a time and reported back with a status, so the app can preview a file before
saving it and tell the user exactly which lines were skipped and why.
*/

#include "moneymate/TransactionImportService.h"

#include "moneymate/BudgetAlertService.h"
#include "moneymate/CategoryService.h"
#include "moneymate/Database.h"
#include "moneymate/Errors.h"
#include "moneymate/Validation.h"

#include <trantor/utils/Logger.h>

#include <algorithm>
#include <cctype>
#include <map>
#include <tuple>

namespace moneymate
{
    namespace
    {
        std::string trim(const std::string &text)
        {
            const auto first = text.find_first_not_of(" \t\r\n");
            if (first == std::string::npos)
                return "";
            return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
        }

        std::string lower(std::string text)
        {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char character)
                           { return static_cast<char>(std::tolower(character)); });
            return text;
        }

        // Which column holds what. Header names are matched without case; a few common
        // alternatives are accepted so a bank or spreadsheet export works without editing.
        struct Columns
        {
            std::optional<std::size_t> date, title, amount, category, type;
        };

        Columns findColumns(const std::vector<std::string> &header)
        {
            Columns columns;
            for (std::size_t index = 0; index < header.size(); ++index)
            {
                const auto name = lower(trim(header[index]));
                auto set = [&](std::optional<std::size_t> &column)
                {
                    if (!column)
                        column = index;
                };
                if (name == "date")
                    set(columns.date);
                else if (name == "title" || name == "description" || name == "name" || name == "merchant" ||
                         name == "payee")
                    set(columns.title);
                else if (name == "amount")
                    set(columns.amount);
                else if (name == "category")
                    set(columns.category);
                else if (name == "type")
                    set(columns.type);
            }
            return columns;
        }

        std::string field(const std::vector<std::string> &record, const std::optional<std::size_t> &column)
        {
            return column && *column < record.size() ? trim(record[*column]) : "";
        }

        struct Row
        {
            std::size_t line;
            std::string status = "ready";  // "ready", "duplicate" or "error"
            std::string message;
            std::string title, category, date, type;
            std::int64_t amount_cents = 0;
        };

        Json::Value rowJson(const Row &row, bool saved)
        {
            Json::Value value(Json::objectValue);
            value["line"] = Json::Int64(row.line);
            value["status"] = row.status == "ready" && saved ? "imported" : row.status;
            value["message"] = row.message;
            if (row.status != "error")
            {
                value["title"] = row.title;
                value["category"] = row.category;
                value["date"] = row.date;
                value["type"] = row.type;
                value["amount_cents"] = Json::Int64(row.amount_cents);
            }
            return value;
        }

        // What makes two entries "the same" for duplicate checks.
        using EntryKey = std::tuple<std::string, std::string, std::int64_t, std::string>;
        EntryKey keyOf(const std::string &date, const std::string &title, std::int64_t cents, const std::string &type)
        {
            return {date.substr(0, 10), lower(title), cents, type};
        }
    } // namespace

    std::vector<std::vector<std::string>> TransactionImportService::parseCsv(const std::string &input)
    {
        std::string_view text(input);
        if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
            static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF)
            text.remove_prefix(3);

        std::vector<std::vector<std::string>> records;
        std::vector<std::string> record;
        std::string current;
        bool quoted = false;
        bool field_started = false;
        auto endField = [&]
        {
            record.push_back(current);
            current.clear();
            field_started = false;
        };
        auto endRecord = [&]
        {
            endField();
            const bool blank = std::all_of(record.begin(), record.end(),
                                           [](const std::string &value)
                                           { return trim(value).empty(); });
            if (!blank)
                records.push_back(record);
            record.clear();
        };
        for (std::size_t index = 0; index < text.size(); ++index)
        {
            const char character = text[index];
            if (quoted)
            {
                if (character == '"')
                {
                    if (index + 1 < text.size() && text[index + 1] == '"')
                    {
                        current += '"';
                        ++index;
                    }
                    else
                        quoted = false;
                }
                else
                    current += character;
            }
            else if (character == '"' && !field_started)
            {
                quoted = true;
                field_started = true;
            }
            else if (character == ',')
                endField();
            else if (character == '\r' || character == '\n')
            {
                if (character == '\r' && index + 1 < text.size() && text[index + 1] == '\n')
                    ++index;
                endRecord();
            }
            else
            {
                current += character;
                field_started = true;
            }
        }
        if (quoted)
            throw DomainError(drogon::k400BadRequest, "invalid_csv",
                              "The file has a quote that is never closed, so it can't be read");
        if (field_started || !current.empty() || !record.empty())
            endRecord();
        return records;
    }

    std::optional<std::int64_t> TransactionImportService::parseAmount(const std::string &input)
    {
        std::string text = trim(input);
        if (text.size() >= 2 && text.front() == '(' && text.back() == ')')
            text = trim(text.substr(1, text.size() - 2));
        if (!text.empty() && (text.front() == '-' || text.front() == '+'))
            text = trim(text.substr(1));
        // Drop a currency symbol or code in front ("$", "CA$", "€", "USD "), and grouping commas.
        std::string digits;
        bool seen_digit = false;
        for (std::size_t index = 0; index < text.size(); ++index)
        {
            const auto character = static_cast<unsigned char>(text[index]);
            if (std::isdigit(character) || character == '.')
            {
                seen_digit = true;
                digits += static_cast<char>(character);
            }
            else if (character == ',' && seen_digit)
                continue;
            // Before the number: a currency code or symbol ("USD ", "CA$", "€" is non-ASCII).
            else if (!seen_digit && (character == ' ' || character == '$' || character >= 0x80 ||
                                     (character >= 'A' && character <= 'Z')))
                continue;
            else
                return std::nullopt;
        }
        if (digits.empty() || std::count(digits.begin(), digits.end(), '.') > 1)
            return std::nullopt;
        const auto point = digits.find('.');
        const auto whole = digits.substr(0, point);
        const auto fraction = point == std::string::npos ? std::string() : digits.substr(point + 1);
        if (fraction.size() > 2 || whole.size() > 12 || (whole.empty() && fraction.empty()))
            return std::nullopt;
        const std::int64_t whole_value = whole.empty() ? 0 : std::stoll(whole);
        const std::int64_t fraction_value =
            fraction.empty() ? 0 : std::stoll(fraction) * (fraction.size() == 1 ? 10 : 1);
        return whole_value * 100 + fraction_value;
    }

    Json::Value TransactionImportService::import(std::int64_t user_id, const std::string &csv, bool dry_run) const
    {
        if (csv.size() > kMaxBytes)
            throw DomainError(drogon::k413RequestEntityTooLarge, "file_too_large",
                              "The file is too large. Import at most 1 MB at a time");
        const auto records = parseCsv(csv);
        if (records.empty())
            throw DomainError(drogon::k400BadRequest, "invalid_csv", "The file is empty");
        const auto columns = findColumns(records[0]);
        if (!columns.date || !columns.title || !columns.amount)
            throw DomainError(drogon::k400BadRequest, "invalid_csv",
                              "The first row must name the columns, including Date, Title and Amount");
        if (records.size() - 1 > kMaxRows)
            throw DomainError(drogon::k413RequestEntityTooLarge, "too_many_rows",
                              "Import at most " + std::to_string(kMaxRows) + " transactions at a time");

        const auto client = Database::instance().client();
        // Entries already in the ledger. Each can match one imported row, so importing the same
        // file twice adds nothing, while two identical coffees on one day in a new file both count.
        std::map<EntryKey, int> existing;
        for (const auto &entry : client->execSqlSync(
                 "SELECT date, title, amount_cents, type FROM user_expenses WHERE user_id = ?", user_id))
            ++existing[keyOf(entry["date"].as<std::string>(), entry["title"].as<std::string>(),
                             entry["amount_cents"].as<std::int64_t>(), entry["type"].as<std::string>())];

        std::vector<Row> rows;
        for (std::size_t index = 1; index < records.size(); ++index)
        {
            const auto &record = records[index];
            Row row{index + 1};
            auto fail = [&](const std::string &message)
            {
                row.status = "error";
                row.message = message;
            };

            const auto type = lower(field(record, columns.type));
            row.type = type == "income" ? "income" : "expense";
            if (!type.empty() && type != "income" && type != "expense")
                fail("Type must be Expense or Income");

            row.title = field(record, columns.title);
            if (row.status != "error" && (row.title.empty() || row.title.size() > 100))
                fail("Title must be 1 to 100 characters");

            auto date = field(record, columns.date);
            std::replace(date.begin(), date.end(), '/', '-');
            if (row.status != "error")
            {
                try
                {
                    row.date = validateCalendarDate(date, "Date");
                }
                catch (const DomainError &)
                {
                    fail("Date must be written as YYYY-MM-DD, like 2026-11-30");
                }
            }

            if (row.status != "error")
            {
                const auto amount = parseAmount(field(record, columns.amount));
                if (!amount || *amount <= 0)
                    fail("Amount must be a number above zero, like 12.50");
                else
                    row.amount_cents = *amount;
            }

            if (row.status != "error")
            {
                const auto written = field(record, columns.category);
                const auto resolved = CategoryService::resolve(client, user_id, written);
                if (row.type == "income")
                    row.category = resolved == "other" ? "other" : "income";
                else if (resolved.empty() || resolved == "income")
                {
                    row.category = "other";
                    if (!written.empty())
                        row.message = "No category called " + written + ", so it goes in Other";
                }
                else
                    row.category = resolved;
            }

            if (row.status != "error")
            {
                auto found = existing.find(keyOf(row.date, row.title, row.amount_cents, row.type));
                if (found != existing.end() && found->second > 0)
                {
                    --found->second;
                    row.status = "duplicate";
                    row.message = "Already in your transactions";
                }
            }
            rows.push_back(std::move(row));
        }

        const auto ready = std::count_if(rows.begin(), rows.end(), [](const Row &row)
                                         { return row.status == "ready"; });
        bool saved = false;
        if (!dry_run && ready > 0)
        {
            auto transaction = Database::instance().transaction();
            try
            {
                for (const auto &row : rows)
                {
                    if (row.status != "ready")
                        continue;
                    transaction->execSqlSync(
                        "INSERT INTO user_expenses(user_id, title, category, amount_cents, date, type, created_at) "
                        "VALUES (?, ?, ?, ?, ?, ?, strftime('%Y-%m-%dT%H:%M:%SZ', 'now'))",
                        user_id, row.title, row.category, row.amount_cents, row.date, row.type);
                }
                // Imported spending counts toward the overall budgets like any other entry.
                // The alerts are deduplicated, so checking both periods once is enough.
                BudgetAlertService().evaluateOverall(transaction, user_id, "monthly");
                BudgetAlertService().evaluateOverall(transaction, user_id, "weekly");
            }
            catch (...)
            {
                transaction->rollback();
                throw;
            }
            saved = true;
            LOG_INFO << "personal_expense.imported user_id=" << user_id << " count=" << ready;
        }

        Json::Value response(Json::objectValue);
        response["dry_run"] = dry_run;
        response["total_rows"] = Json::Int64(rows.size());
        response["ready_count"] = Json::Int64(saved ? 0 : ready);
        response["imported_count"] = Json::Int64(saved ? ready : 0);
        response["duplicate_count"] = Json::Int64(std::count_if(rows.begin(), rows.end(), [](const Row &row)
                                                                { return row.status == "duplicate"; }));
        response["error_count"] = Json::Int64(std::count_if(rows.begin(), rows.end(), [](const Row &row)
                                                            { return row.status == "error"; }));
        response["rows"] = Json::Value(Json::arrayValue);
        for (const auto &row : rows)
            response["rows"].append(rowJson(row, saved));
        return response;
    }

} // namespace moneymate
