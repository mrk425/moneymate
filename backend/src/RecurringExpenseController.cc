/*
This file handles recurring expense HTTP requests: JSON parsing, requester lookup, service calls,
and standardized error responses.
*/

#include "moneymate/RecurringExpenseController.h"

#include "moneymate/Errors.h"
#include "moneymate/RecurringExpenseService.h"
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

        RecurringExpenseInput jsonBody(const drogon::HttpRequestPtr &request)
        {
            const auto json = request->getJsonObject();
            if (!json)
                throw DomainError(drogon::k400BadRequest, "invalid_json", "Expected a JSON object");
            return validateRecurringExpense(*json);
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

    void RecurringExpenseController::list(const drogon::HttpRequestPtr &request,
                                          std::function<void(const drogon::HttpResponsePtr &)> &&callback)
    {
        respond(callback, [&]
                { return jsonResponse(RecurringExpenseService().list(requesterId(request))); });
    }

    void RecurringExpenseController::create(const drogon::HttpRequestPtr &request,
                                            std::function<void(const drogon::HttpResponsePtr &)> &&callback)
    {
        respond(callback, [&]
                { return jsonResponse(RecurringExpenseService().create(requesterId(request), jsonBody(request)),
                                      drogon::k201Created); });
    }

    void RecurringExpenseController::update(const drogon::HttpRequestPtr &request,
                                            std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                            std::int64_t recurring_id)
    {
        respond(callback, [&]
                { return jsonResponse(
                      RecurringExpenseService().update(requesterId(request), recurring_id, jsonBody(request))); });
    }

    void RecurringExpenseController::remove(const drogon::HttpRequestPtr &request,
                                            std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                            std::int64_t recurring_id)
    {
        respond(callback, [&]
                {
            RecurringExpenseService().remove(requesterId(request), recurring_id);
            auto response = drogon::HttpResponse::newHttpResponse();
            response->setStatusCode(drogon::k204NoContent);
            return response; });
    }

} // namespace moneymate
