/*
This file handles savings goal contribution HTTP requests: JSON parsing, requester lookup,
service calls, and standardized error responses.
*/

#include "moneymate/GoalContributionController.h"

#include "moneymate/Errors.h"
#include "moneymate/GoalContributionService.h"
#include "moneymate/Validation.h"

#include <functional>

namespace moneymate
{
    namespace
    {
        std::int64_t requesterId(const drogon::HttpRequestPtr &request)
        {
            return request->attributes()->get<std::int64_t>("user_id");
        }

        GoalContributionInput jsonBody(const drogon::HttpRequestPtr &request)
        {
            const auto json = request->getJsonObject();
            if (!json)
                throw DomainError(drogon::k400BadRequest, "invalid_json", "Expected a JSON object");
            return validateGoalContribution(*json);
        }

        void respond(const std::function<void(const drogon::HttpResponsePtr &)> &callback,
                     const std::function<drogon::HttpResponsePtr()> &handler)
        {
            try
            {
                callback(handler());
            }
            catch (const DomainError &error)
            {
                callback(errorResponse(error));
            }
            catch (const std::exception &)
            {
                callback(internalErrorResponse());
            }
        }
    } // namespace

    void GoalContributionController::list(const drogon::HttpRequestPtr &request,
                                          std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                          std::int64_t goal_id)
    {
        respond(callback, [&]
                { return jsonResponse(GoalContributionService().list(requesterId(request), goal_id)); });
    }

    void GoalContributionController::add(const drogon::HttpRequestPtr &request,
                                         std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                         std::int64_t goal_id)
    {
        respond(callback, [&]
                { return jsonResponse(GoalContributionService().add(requesterId(request), goal_id, jsonBody(request)),
                                      drogon::k201Created); });
    }

    void GoalContributionController::remove(const drogon::HttpRequestPtr &request,
                                            std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                            std::int64_t goal_id,
                                            std::int64_t contribution_id)
    {
        respond(callback, [&]
                {
            GoalContributionService().remove(requesterId(request), goal_id, contribution_id);
            auto response = drogon::HttpResponse::newHttpResponse();
            response->setStatusCode(drogon::k204NoContent);
            return response; });
    }

} // namespace moneymate
