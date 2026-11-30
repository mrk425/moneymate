/*
This file applies the rules for personal expenses and builds their JSON. Another user's
expense is reported as not found, so its existence is never revealed.
*/

#include "moneymate/PersonalExpenseService.h"

#include "moneymate/Errors.h"
#include "moneymate/BudgetService.h"
#include "moneymate/CategoryService.h"
#include "moneymate/Database.h"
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
            value["budget_id"] = expense.budget_id
                                     ? Json::Value(Json::Int64(*expense.budget_id))
                                     : Json::Value(Json::nullValue);
            value["source_type"] = expense.source_recurring_expense_id ? "recurring" :
                (expense.source_group_expense_id ? "group_share" :
                (expense.source_settlement_id ? "group_settlement" : "personal"));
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
        CategoryService::requireUsable(Database::instance().client(), requester_user_id, input.category);
        if (input.budget_id)
            BudgetService().requireCategory(requester_user_id, *input.budget_id, input.category);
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
                                             std::int64_t page_size,
                                             const PersonalExpenseFilter &filter) const
    {
        if (filter.budget_id)
            BudgetService().get(requester_user_id, *filter.budget_id);
        Json::Value response(Json::objectValue);
        response["items"] = Json::Value(Json::arrayValue);
        for (const auto &expense : PersonalExpenseRepository().listForUser(
                 requester_user_id, page, page_size, filter))
            response["items"].append(expenseJson(expense));
        response["page"] = Json::Int64(page);
        response["page_size"] = Json::Int64(page_size);
        return response;
    }

    Json::Value PersonalExpenseService::update(std::int64_t requester_user_id,
                                               std::int64_t expense_id,
                                               const PersonalExpenseInput &input) const
    {
        PersonalExpenseRepository repository;
        const auto existing = repository.findForUser(requester_user_id, expense_id);
        if (!existing)
            throw expenseNotFound();
        if (existing->source_settlement_id)
        {
            throw DomainError(drogon::k422UnprocessableEntity, "settlement_expense_immutable",
                              "Settlement-derived expenses may only change category and budget");
        }
        if (existing->source_group_expense_id)
        {
            throw DomainError(drogon::k422UnprocessableEntity, "group_share_immutable",
                              "Group shares may only change category");
        }
        CategoryService::requireUsable(Database::instance().client(), requester_user_id, input.category);
        if (input.budget_id)
            BudgetService().requireCategory(requester_user_id, *input.budget_id, input.category);
        const auto updated = repository.update(requester_user_id, expense_id, input);
        if (!updated)
            throw expenseNotFound();
        LOG_INFO << "personal_expense.updated user_id=" << requester_user_id
                 << " expense_id=" << updated->id
                 << " amount_cents=" << updated->amount_cents;
        return expenseJson(*updated);
    }

    void PersonalExpenseService::remove(std::int64_t requester_user_id, std::int64_t expense_id) const
    {
        PersonalExpenseRepository repository;
        const auto existing = repository.findForUser(requester_user_id, expense_id);
        if (!existing)
            throw expenseNotFound();
        if (existing->source_settlement_id)
        {
            throw DomainError(drogon::k422UnprocessableEntity, "settlement_expense_immutable",
                              "Settlement-derived expenses cannot be deleted");
        }
        if (existing->source_group_expense_id)
        {
            throw DomainError(drogon::k422UnprocessableEntity, "group_share_immutable",
                              "Group shares cannot be deleted");
        }
        if (!repository.remove(requester_user_id, expense_id))
            throw expenseNotFound();
        LOG_INFO << "personal_expense.deleted user_id=" << requester_user_id
                 << " expense_id=" << expense_id;
    }

    Json::Value PersonalExpenseService::updateBudgetLink(std::int64_t requester_user_id,
                                                          std::int64_t expense_id,
                                                          const BudgetLinkInput &input) const
    {
        PersonalExpenseRepository repository;
        const auto existing = repository.findForUser(requester_user_id, expense_id);
        if (!existing)
            throw expenseNotFound();
        if (existing->type != "expense")
        {
            throw DomainError(drogon::k422UnprocessableEntity, "income_cannot_be_budgeted",
                              "Income entries cannot be linked to a budget");
        }
        if (existing->source_group_expense_id && input.budget_id)
        {
            throw DomainError(drogon::k422UnprocessableEntity, "group_share_auto_budgeted",
                              "Group shares count in matching category budgets automatically");
        }
        CategoryService::requireUsable(Database::instance().client(), requester_user_id, input.category);
        if (input.budget_id)
            BudgetService().requireCategory(requester_user_id, *input.budget_id, input.category);
        const auto updated = repository.updateBudgetLink(requester_user_id, expense_id, input);
        if (!updated)
            throw expenseNotFound();
        LOG_INFO << "personal_expense.budget_linked user_id=" << requester_user_id
                 << " expense_id=" << expense_id;
        return expenseJson(*updated);
    }

} // namespace moneymate
