/*
This file handles savings goal HTTP requests: JSON parsing, requester lookup, service calls,
and standardized error responses.
*/

#include "moneymate/SavingsGoalController.h"

#include "moneymate/Errors.h"
#include "moneymate/SavingsGoalService.h"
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

        SavingsGoalInput jsonBody(const drogon::HttpRequestPtr &request)
        {
            const auto json = request->getJsonObject();
            if (!json)
                throw DomainError(drogon::k400BadRequest, "invalid_json", "Expected a JSON object");
            return validateSavingsGoal(*json);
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

    void SavingsGoalController::list(const drogon::HttpRequestPtr &request,
                                     std::function<void(const drogon::HttpResponsePtr &)> &&callback)
    {
        respond(callback, [&]
                { return jsonResponse(SavingsGoalService().list(requesterId(request))); });
    }

    void SavingsGoalController::create(const drogon::HttpRequestPtr &request,
                                       std::function<void(const drogon::HttpResponsePtr &)> &&callback)
    {
        respond(callback, [&]
                { return jsonResponse(SavingsGoalService().create(requesterId(request), jsonBody(request)),
                                      drogon::k201Created); });
    }

    void SavingsGoalController::get(const drogon::HttpRequestPtr &request,
                                    std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                    std::int64_t goal_id)
    {
        respond(callback, [&]
                { return jsonResponse(SavingsGoalService().get(requesterId(request), goal_id)); });
    }

    void SavingsGoalController::update(const drogon::HttpRequestPtr &request,
                                       std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                       std::int64_t goal_id)
    {
        respond(callback, [&]
                { return jsonResponse(SavingsGoalService().update(requesterId(request), goal_id, jsonBody(request))); });
    }

    void SavingsGoalController::remove(const drogon::HttpRequestPtr &request,
                                       std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                       std::int64_t goal_id)
    {
        respond(callback, [&]
                {
            SavingsGoalService().remove(requesterId(request), goal_id);
            auto response = drogon::HttpResponse::newHttpResponse();
            response->setStatusCode(drogon::k204NoContent);
            return response; });
    }

} // namespace moneymate
