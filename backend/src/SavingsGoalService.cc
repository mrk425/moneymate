/*
This file applies the rules for savings goals and builds their JSON, including the progress
fields (saved, remaining, percent, days left, weekly amount needed). Another user's goal is
reported as not found, so its existence is never revealed.
*/

#include "moneymate/SavingsGoalService.h"

#include "moneymate/Errors.h"

#include <algorithm>
#include <chrono>
#include <utility>

namespace moneymate
{
    namespace
    {
        std::chrono::sys_days civilDay(const std::string &date)
        {
            return std::chrono::year{std::stoi(date.substr(0, 4))} /
                   std::chrono::month{static_cast<unsigned>(std::stoi(date.substr(5, 2)))} /
                   std::chrono::day{static_cast<unsigned>(std::stoi(date.substr(8, 2)))};
        }

        DomainError goalNotFound()
        {
            return DomainError(drogon::k404NotFound, "goal_not_found", "Savings goal not found");
        }
    } // namespace

    std::int64_t daysBetween(const std::string &from, const std::string &to)
    {
        return (civilDay(to) - civilDay(from)).count();
    }

    Json::Value savingsGoalJson(const SavingsGoalRecord &record, const std::string &today)
    {
        const auto target = record.target_amount_cents;
        const auto saved = record.saved_cents;
        const auto remaining = std::max<std::int64_t>(0, target - saved);
        const auto days_left = std::max<std::int64_t>(0, daysBetween(today, record.target_date));

        // Whole percent, rounded down so a goal never shows 100 before it is actually complete.
        // 128-bit so saved * 100 cannot overflow. Can go above 100 when the student saves extra.
        const auto percent = static_cast<std::int64_t>(static_cast<__int128>(saved) * 100 / target);

        // What to save each week to finish on time: everything now when the date has come.
        std::int64_t weekly_needed = 0;
        if (remaining > 0)
        {
            const auto weeks = (days_left + 6) / 7;
            weekly_needed = weeks == 0 ? remaining : (remaining + weeks - 1) / weeks;
        }

        Json::Value value(Json::objectValue);
        value["id"] = Json::Int64(record.id);
        value["name"] = record.name;
        value["target_amount_cents"] = Json::Int64(target);
        value["target_date"] = record.target_date;
        value["created_at"] = record.created_at;
        value["saved_cents"] = Json::Int64(saved);
        value["remaining_cents"] = Json::Int64(remaining);
        value["percent_complete"] = Json::Int64(percent);
        value["is_complete"] = saved >= target;
        value["contribution_count"] = Json::Int64(record.contribution_count);
        value["days_left"] = Json::Int64(days_left);
        value["weekly_needed_cents"] = Json::Int64(weekly_needed);
        return value;
    }

    SavingsGoalService::SavingsGoalService(std::string today) : today_(std::move(today)) {}

    Json::Value SavingsGoalService::create(std::int64_t requester_user_id, const SavingsGoalInput &input) const
    {
        // YYYY-MM-DD strings compare in date order.
        if (input.target_date < today_)
        {
            throw DomainError(drogon::k422UnprocessableEntity, "target_date_in_past",
                              "target_date must be today or later");
        }
        return savingsGoalJson(SavingsGoalRepository().create(requester_user_id, input), today_);
    }

    Json::Value SavingsGoalService::list(std::int64_t requester_user_id) const
    {
        Json::Value response(Json::objectValue);
        response["items"] = Json::Value(Json::arrayValue);
        for (const auto &record : SavingsGoalRepository().listForUser(requester_user_id))
            response["items"].append(savingsGoalJson(record, today_));
        return response;
    }

    Json::Value SavingsGoalService::get(std::int64_t requester_user_id, std::int64_t goal_id) const
    {
        const auto record = SavingsGoalRepository().find(requester_user_id, goal_id);
        if (!record)
            throw goalNotFound();
        return savingsGoalJson(*record, today_);
    }

    Json::Value SavingsGoalService::update(std::int64_t requester_user_id,
                                           std::int64_t goal_id,
                                           const SavingsGoalInput &input) const
    {
        const auto updated = SavingsGoalRepository().update(requester_user_id, goal_id, input);
        if (!updated)
            throw goalNotFound();
        return savingsGoalJson(*updated, today_);
    }

    void SavingsGoalService::remove(std::int64_t requester_user_id, std::int64_t goal_id) const
    {
        if (!SavingsGoalRepository().remove(requester_user_id, goal_id))
            throw goalNotFound();
    }

} // namespace moneymate
