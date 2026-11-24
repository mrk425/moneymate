/*
This file applies the rules for savings goals and builds their JSON. Another user's goal is
reported as not found, so its existence is never revealed.
*/

#include "moneymate/SavingsGoalService.h"

#include "moneymate/Errors.h"
#include "moneymate/SavingsGoalRepository.h"

#include <utility>

namespace moneymate
{
    namespace
    {
        Json::Value goalJson(const SavingsGoalRecord &record)
        {
            Json::Value value(Json::objectValue);
            value["id"] = Json::Int64(record.id);
            value["name"] = record.name;
            value["target_amount_cents"] = Json::Int64(record.target_amount_cents);
            value["target_date"] = record.target_date;
            value["created_at"] = record.created_at;
            return value;
        }

        DomainError goalNotFound()
        {
            return DomainError(drogon::k404NotFound, "goal_not_found", "Savings goal not found");
        }
    } // namespace

    SavingsGoalService::SavingsGoalService(std::string today) : today_(std::move(today)) {}

    Json::Value SavingsGoalService::create(std::int64_t requester_user_id, const SavingsGoalInput &input) const
    {
        // YYYY-MM-DD strings compare in date order.
        if (input.target_date < today_)
        {
            throw DomainError(drogon::k422UnprocessableEntity, "target_date_in_past",
                              "target_date must be today or later");
        }
        return goalJson(SavingsGoalRepository().create(requester_user_id, input));
    }

    Json::Value SavingsGoalService::list(std::int64_t requester_user_id) const
    {
        Json::Value response(Json::objectValue);
        response["items"] = Json::Value(Json::arrayValue);
        for (const auto &record : SavingsGoalRepository().listForUser(requester_user_id))
            response["items"].append(goalJson(record));
        return response;
    }

    Json::Value SavingsGoalService::get(std::int64_t requester_user_id, std::int64_t goal_id) const
    {
        const auto record = SavingsGoalRepository().find(requester_user_id, goal_id);
        if (!record)
            throw goalNotFound();
        return goalJson(*record);
    }

    Json::Value SavingsGoalService::update(std::int64_t requester_user_id,
                                           std::int64_t goal_id,
                                           const SavingsGoalInput &input) const
    {
        const auto updated = SavingsGoalRepository().update(requester_user_id, goal_id, input);
        if (!updated)
            throw goalNotFound();
        return goalJson(*updated);
    }

    void SavingsGoalService::remove(std::int64_t requester_user_id, std::int64_t goal_id) const
    {
        if (!SavingsGoalRepository().remove(requester_user_id, goal_id))
            throw goalNotFound();
    }

} // namespace moneymate
