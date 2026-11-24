/*
This file enforces expense authorization and membership rules, uses the repository to save
the expense and all splits in one transaction, and builds the JSON response.
*/

#include "moneymate/ExpenseService.h"

#include "moneymate/Errors.h"
#include "moneymate/ExpenseRepository.h"
#include "moneymate/GroupAuthorizationService.h"
#include "moneymate/GroupRepository.h"

#include <trantor/utils/Logger.h>

#include <unordered_set>

namespace moneymate
{
    namespace
    {
        Json::Value expenseJson(const ExpenseRecord &expense)
        {
            Json::Value value(Json::objectValue);
            value["id"] = Json::Int64(expense.id);
            value["group_id"] = Json::Int64(expense.group_id);
            value["title"] = expense.title;
            value["description"] = expense.description;
            value["amount_cents"] = Json::Int64(expense.amount_cents);
            value["paid_by_user_id"] = Json::Int64(expense.paid_by_user_id);
            value["created_at"] = expense.created_at;
            value["category"] = expense.category;
            value["splits"] = Json::Value(Json::arrayValue);
            for (const auto &split : expense.splits)
            {
                Json::Value split_json(Json::objectValue);
                split_json["user_id"] = Json::Int64(split.user_id);
                split_json["share_amount_cents"] = Json::Int64(split.share_amount_cents);
                value["splits"].append(std::move(split_json));
            }
            return value;
        }

        // Shared by create and update: the payer and every split participant must be current
        // members, and the requester must be the one paying.
        void requireValidParticipants(std::int64_t requester_user_id,
                                      std::int64_t group_id,
                                      const ExpenseCreateInput &input)
        {
            std::unordered_set<std::int64_t> member_ids;
            for (const auto &member : GroupRepository().listMembers(group_id))
                member_ids.insert(member.id);
            if (!member_ids.contains(input.paid_by_user_id))
            {
                throw DomainError(drogon::k422UnprocessableEntity, "payer_not_group_member",
                                  "The payer must be a member of the group");
            }
            for (const auto &split : input.splits)
            {
                if (!member_ids.contains(split.user_id))
                {
                    throw DomainError(drogon::k422UnprocessableEntity, "participant_not_group_member",
                                      "Every split participant must be a member of the group");
                }
            }
            if (requester_user_id != input.paid_by_user_id)
            {
                throw DomainError(drogon::k422UnprocessableEntity, "payer_mismatch",
                                  "The requester must be the expense payer");
            }
        }

        DomainError expenseNotFound()
        {
            return DomainError(drogon::k404NotFound, "expense_not_found", "Expense not found");
        }
    } // namespace

    Json::Value ExpenseService::create(std::int64_t requester_user_id,
                                       std::int64_t group_id,
                                       const ExpenseCreateInput &input) const
    {
        GroupAuthorizationService().requireMember(group_id, requester_user_id);
        requireValidParticipants(requester_user_id, group_id, input);
        const auto created = ExpenseRepository().create(group_id, input);
        LOG_INFO << "expense.created user_id=" << requester_user_id
                 << " group_id=" << group_id
                 << " expense_id=" << created.id
                 << " amount_cents=" << created.amount_cents
                 << " splits=" << created.splits.size();
        return expenseJson(created);
    }

    Json::Value ExpenseService::update(std::int64_t requester_user_id,
                                       std::int64_t group_id,
                                       std::int64_t expense_id,
                                       const ExpenseCreateInput &input) const
    {
        GroupAuthorizationService().requireMember(group_id, requester_user_id);
        const auto payer = ExpenseRepository().findPayer(group_id, expense_id);
        if (!payer)
            throw expenseNotFound();
        if (*payer != requester_user_id)
        {
            throw DomainError(drogon::k403Forbidden, "not_expense_payer",
                              "Only the person who paid can edit this expense");
        }
        // A member may only leave with a zero balance. Changing an old split that includes them
        // would give them a balance again, which nobody in the group could see or settle.
        if (ExpenseRepository().hasFormerMember(group_id, expense_id))
        {
            throw DomainError(drogon::k409Conflict, "expense_has_former_member",
                              "This expense includes someone who has left the group, so it can no longer be edited");
        }
        requireValidParticipants(requester_user_id, group_id, input);
        auto updated = ExpenseRepository().update(group_id, expense_id, input);
        // Empty only if the expense vanished or changed payer between the check and the write.
        if (!updated)
            throw expenseNotFound();
        LOG_INFO << "expense.updated user_id=" << requester_user_id
                 << " group_id=" << group_id
                 << " expense_id=" << expense_id
                 << " amount_cents=" << updated->amount_cents;
        return expenseJson(*updated);
    }

    Json::Value ExpenseService::list(std::int64_t requester_user_id,
                                     std::int64_t group_id,
                                     std::int64_t page,
                                     std::int64_t page_size) const
    {
        GroupAuthorizationService().requireMember(group_id, requester_user_id);
        Json::Value response(Json::objectValue);
        response["items"] = Json::Value(Json::arrayValue);
        for (const auto &expense : ExpenseRepository().listForGroup(group_id, page, page_size))
            response["items"].append(expenseJson(expense));
        response["page"] = Json::Int64(page);
        response["page_size"] = Json::Int64(page_size);
        return response;
    }

} // namespace moneymate
