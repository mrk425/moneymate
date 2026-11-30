/*
This file manages a user's own spending categories. Every query is scoped by user_id, so one
user's categories are invisible to everyone else and can't be used on their entries.
*/

#include "moneymate/CategoryService.h"

#include "moneymate/Database.h"
#include "moneymate/Errors.h"

#include <drogon/orm/Result.h>
#include <trantor/utils/Logger.h>

#include <algorithm>
#include <cctype>

namespace moneymate
{
    namespace
    {
        std::string lower(std::string text)
        {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char character)
                           { return static_cast<char>(std::tolower(character)); });
            return text;
        }

        std::string trim(const std::string &text)
        {
            const auto first = text.find_first_not_of(" \t\r\n");
            if (first == std::string::npos)
                return "";
            return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
        }

        std::string keyFor(std::int64_t id) { return "custom_" + std::to_string(id); }

        bool isBuiltIn(const std::string &key)
        {
            const auto &spending = personalExpenseCategories();
            return key == "income" || std::find(spending.begin(), spending.end(), key) != spending.end();
        }

        Json::Value categoryJson(const drogon::orm::Row &row)
        {
            Json::Value value(Json::objectValue);
            const auto id = row["id"].as<std::int64_t>();
            value["id"] = Json::Int64(id);
            value["key"] = keyFor(id);
            value["name"] = row["name"].as<std::string>();
            value["icon"] = row["icon"].as<std::string>();
            value["color"] = row["color"].as<std::string>();
            value["created_at"] = row["created_at"].as<std::string>();
            return value;
        }

        DomainError notFound()
        {
            return DomainError(drogon::k404NotFound, "category_not_found", "Category not found");
        }

        // A built-in name ("Dining") or another of the user's categories with the same name.
        void requireFreeName(const drogon::orm::DbClientPtr &client, std::int64_t user_id,
                             const std::string &name, std::int64_t except_id)
        {
            const DomainError taken(drogon::k409Conflict, "category_exists",
                                    "You already have a category called " + name);
            if (isBuiltIn(lower(name)))
                throw taken;
            if (!client->execSqlSync("SELECT 1 FROM user_categories WHERE user_id = ? AND lower(name) = lower(?) "
                                     "AND id != ?",
                                     user_id, name, except_id)
                     .empty())
                throw taken;
        }

        const char *kColumns = "id, name, icon, color, created_at";
    } // namespace

    Json::Value CategoryService::list(std::int64_t user_id) const
    {
        const auto rows = Database::instance().client()->execSqlSync(
            std::string("SELECT ") + kColumns +
                " FROM user_categories WHERE user_id = ? ORDER BY lower(name), id",
            user_id);
        Json::Value response(Json::objectValue);
        response["items"] = Json::Value(Json::arrayValue);
        for (const auto &row : rows)
            response["items"].append(categoryJson(row));
        return response;
    }

    Json::Value CategoryService::create(std::int64_t user_id, const CategoryInput &input) const
    {
        auto transaction = Database::instance().transaction();
        try
        {
            const auto count = transaction->execSqlSync(
                "SELECT COUNT(*) AS total FROM user_categories WHERE user_id = ?", user_id)[0]["total"]
                                   .as<std::int64_t>();
            if (count >= kMaxCategories)
                throw DomainError(drogon::k422UnprocessableEntity, "too_many_categories",
                                  "You can have up to " + std::to_string(kMaxCategories) + " categories");
            requireFreeName(transaction, user_id, input.name, 0);
            const auto rows = transaction->execSqlSync(
                std::string("INSERT INTO user_categories(user_id, name, icon, color, created_at) "
                            "VALUES (?, ?, ?, ?, strftime('%Y-%m-%dT%H:%M:%SZ', 'now')) RETURNING ") +
                    kColumns,
                user_id, input.name, input.icon, input.color);
            LOG_INFO << "category.created user_id=" << user_id
                     << " category_id=" << rows[0]["id"].as<std::int64_t>();
            return categoryJson(rows[0]);
        }
        catch (...)
        {
            transaction->rollback();
            throw;
        }
    }

    Json::Value CategoryService::update(std::int64_t user_id, std::int64_t category_id,
                                        const CategoryInput &input) const
    {
        auto transaction = Database::instance().transaction();
        try
        {
            if (transaction->execSqlSync("SELECT 1 FROM user_categories WHERE id = ? AND user_id = ?",
                                         category_id, user_id)
                    .empty())
                throw notFound();
            requireFreeName(transaction, user_id, input.name, category_id);
            const auto rows = transaction->execSqlSync(
                std::string("UPDATE user_categories SET name = ?, icon = ?, color = ? "
                            "WHERE id = ? AND user_id = ? RETURNING ") +
                    kColumns,
                input.name, input.icon, input.color, category_id, user_id);
            return categoryJson(rows[0]);
        }
        catch (...)
        {
            transaction->rollback();
            throw;
        }
    }

    void CategoryService::remove(std::int64_t user_id, std::int64_t category_id) const
    {
        auto transaction = Database::instance().transaction();
        try
        {
            if (transaction->execSqlSync("SELECT 1 FROM user_categories WHERE id = ? AND user_id = ?",
                                         category_id, user_id)
                    .empty())
                throw notFound();
            const auto key = keyFor(category_id);

            // Budget lines: the planned amount joins the budget's "other" line, and entries linked
            // to the line follow it there. "other" is made first because entries reference
            // (budget_id, category). Every budget has an "other" line, but don't rely on it.
            const auto lines = transaction->execSqlSync(
                "SELECT c.budget_id, c.planned_amount_cents FROM budget_categories c "
                "JOIN budgets b ON b.id = c.budget_id WHERE b.user_id = ? AND c.category = ?",
                user_id, key);
            for (const auto &line : lines)
            {
                const auto budget_id = line["budget_id"].as<std::int64_t>();
                const auto planned = line["planned_amount_cents"].as<std::int64_t>();
                transaction->execSqlSync(
                    "INSERT INTO budget_categories(budget_id, category, planned_amount_cents) "
                    "VALUES (?, 'other', ?) ON CONFLICT(budget_id, category) DO UPDATE SET "
                    "planned_amount_cents = planned_amount_cents + excluded.planned_amount_cents",
                    budget_id, planned);
                transaction->execSqlSync(
                    "UPDATE user_expenses SET category = 'other' WHERE user_id = ? AND budget_id = ? "
                    "AND category = ?",
                    user_id, budget_id, key);
                transaction->execSqlSync(
                    "DELETE FROM budget_categories WHERE budget_id = ? AND category = ?", budget_id, key);
            }
            transaction->execSqlSync("UPDATE user_expenses SET category = 'other' WHERE user_id = ? AND category = ?",
                                     user_id, key);
            transaction->execSqlSync(
                "UPDATE recurring_expenses SET category = 'other' WHERE user_id = ? AND category = ?", user_id, key);
            transaction->execSqlSync("DELETE FROM user_categories WHERE id = ? AND user_id = ?", category_id, user_id);
            LOG_INFO << "category.deleted user_id=" << user_id << " category_id=" << category_id;
        }
        catch (...)
        {
            transaction->rollback();
            throw;
        }
    }

    void CategoryService::requireUsable(const drogon::orm::DbClientPtr &client, std::int64_t user_id,
                                        const std::string &category)
    {
        if (!isCustomCategoryKey(category))
            return;
        const auto id = std::stoll(category.substr(7));
        if (client->execSqlSync("SELECT 1 FROM user_categories WHERE id = ? AND user_id = ?", id, user_id).empty())
            throw DomainError(drogon::k400BadRequest, "invalid_category", "That category doesn't exist anymore");
    }

    std::string CategoryService::label(const drogon::orm::DbClientPtr &client, std::int64_t user_id,
                                       const std::string &category)
    {
        if (isCustomCategoryKey(category))
        {
            const auto rows = client->execSqlSync("SELECT name FROM user_categories WHERE id = ? AND user_id = ?",
                                                  std::stoll(category.substr(7)), user_id);
            return rows.empty() ? "Other" : rows[0]["name"].as<std::string>();
        }
        auto title = category;
        if (!title.empty())
            title[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(title[0])));
        return title;
    }

    std::string CategoryService::resolve(const drogon::orm::DbClientPtr &client, std::int64_t user_id,
                                         const std::string &text)
    {
        const auto wanted = lower(trim(text));
        if (wanted.empty())
            return "";
        if (isBuiltIn(wanted))
            return wanted;
        if (isCustomCategoryKey(wanted))
        {
            try
            {
                requireUsable(client, user_id, wanted);
                return wanted;
            }
            catch (const DomainError &)
            {
                return "";
            }
        }
        const auto rows = client->execSqlSync(
            "SELECT id FROM user_categories WHERE user_id = ? AND lower(name) = lower(?)", user_id, trim(text));
        return rows.empty() ? "" : keyFor(rows[0]["id"].as<std::int64_t>());
    }

} // namespace moneymate
