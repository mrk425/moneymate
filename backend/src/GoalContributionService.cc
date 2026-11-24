/*
This file applies the rules for savings goal contributions and builds their JSON.
*/

#include "moneymate/GoalContributionService.h"

#include "moneymate/Errors.h"
#include "moneymate/GoalContributionRepository.h"
#include "moneymate/SavingsGoalRepository.h"
#include "moneymate/SavingsGoalService.h"

#include <utility>

namespace moneymate
{
    namespace
    {
        Json::Value contributionJson(const GoalContributionRecord &record)
        {
            Json::Value value(Json::objectValue);
            value["id"] = Json::Int64(record.id);
            value["goal_id"] = Json::Int64(record.goal_id);
            value["amount_cents"] = Json::Int64(record.amount_cents);
            value["date"] = record.date;
            value["note"] = record.note ? Json::Value(*record.note) : Json::Value(Json::nullValue);
            value["created_at"] = record.created_at;
            return value;
        }

        DomainError goalNotFound()
        {
            return DomainError(drogon::k404NotFound, "goal_not_found", "Savings goal not found");
        }
    } // namespace

    GoalContributionService::GoalContributionService(std::string today) : today_(std::move(today)) {}

    Json::Value GoalContributionService::add(std::int64_t requester_user_id, std::int64_t goal_id,
                                             const GoalContributionInput &input) const
    {
        // A contribution is money already saved, so it cannot be dated in the future.
        if (input.date > today_)
        {
            throw DomainError(drogon::k422UnprocessableEntity, "contribution_date_in_future",
                              "date must be today or earlier");
        }
        const auto record = GoalContributionRepository().create(requester_user_id, goal_id, input);
        if (!record)
            throw goalNotFound();

        Json::Value response(Json::objectValue);
        response["contribution"] = contributionJson(*record);
        response["goal"] = SavingsGoalService(today_).get(requester_user_id, goal_id);
        return response;
    }

    Json::Value GoalContributionService::list(std::int64_t requester_user_id, std::int64_t goal_id) const
    {
        const auto records = GoalContributionRepository().listForGoal(requester_user_id, goal_id);
        if (!records)
            throw goalNotFound();
        Json::Value response(Json::objectValue);
        response["items"] = Json::Value(Json::arrayValue);
        for (const auto &record : *records)
            response["items"].append(contributionJson(record));
        return response;
    }

    void GoalContributionService::remove(std::int64_t requester_user_id, std::int64_t goal_id,
                                         std::int64_t contribution_id) const
    {
        if (!SavingsGoalRepository().find(requester_user_id, goal_id))
            throw goalNotFound();
        if (!GoalContributionRepository().remove(requester_user_id, goal_id, contribution_id))
        {
            throw DomainError(drogon::k404NotFound, "contribution_not_found", "Contribution not found");
        }
    }

} // namespace moneymate
