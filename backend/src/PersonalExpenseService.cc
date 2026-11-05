/*
This file applies the rules for personal expenses and builds their JSON. Another user's
expense is reported as not found, so its existence is never revealed.
*/

#include "moneymate/PersonalExpenseService.h"

#include "moneymate/Errors.h"
#include "moneymate/PersonalExpenseRepository.h"

#include <trantor/utils/Logger.h>

namespace moneymate
{
    namespace
    {
        Json::Value expenseJson(const PersonalExpenseRecord &expense)
        {
            Json::Value value(Json::objectValue);
            value["id"] = Json::Int64(expense.id);
            value["type"] = expense.type;
            value["title"] = expense.title;
            value["category"] = expense.category;
            value["amount_cents"] = Json::Int64(expense.amount_cents);
            value["date"] = expense.date;
            value["created_at"] = expense.created_at;
            return value;
        }

        DomainError expenseNotFound()
        {
            return DomainError(drogon::k404NotFound, "expense_not_found", "Expense not found");
        }
    } // namespace

    Json::Value PersonalExpenseService::create(std::int64_t requester_user_id,
                                               const PersonalExpenseInput &input) const
    {
        const auto created = PersonalExpenseRepository().create(requester_user_id, input);
        LOG_INFO << "personal_expense.created user_id=" << requester_user_id
                 << " expense_id=" << created.id
                 << " type=" << created.type
                 << " category=" << created.category
                 << " amount_cents=" << created.amount_cents;
        return expenseJson(created);
    }

    Json::Value PersonalExpenseService::list(std::int64_t requester_user_id,
                                             std::int64_t page,
                                             std::int64_t page_size) const
    {
        Json::Value response(Json::objectValue);
        response["items"] = Json::Value(Json::arrayValue);
        for (const auto &expense : PersonalExpenseRepository().listForUser(requester_user_id, page, page_size))
            response["items"].append(expenseJson(expense));
        response["page"] = Json::Int64(page);
        response["page_size"] = Json::Int64(page_size);
        return response;
    }

    Json::Value PersonalExpenseService::update(std::int64_t requester_user_id,
                                               std::int64_t expense_id,
                                               const PersonalExpenseInput &input) const
    {
        const auto updated = PersonalExpenseRepository().update(requester_user_id, expense_id, input);
        if (!updated)
            throw expenseNotFound();
        LOG_INFO << "personal_expense.updated user_id=" << requester_user_id
                 << " expense_id=" << updated->id
                 << " amount_cents=" << updated->amount_cents;
        return expenseJson(*updated);
    }

    void PersonalExpenseService::remove(std::int64_t requester_user_id, std::int64_t expense_id) const
    {
        if (!PersonalExpenseRepository().remove(requester_user_id, expense_id))
            throw expenseNotFound();
        LOG_INFO << "personal_expense.deleted user_id=" << requester_user_id
                 << " expense_id=" << expense_id;
    }

} // namespace moneymate
