/*
This file handles personal expense HTTP requests: JSON parsing, pagination, requester lookup,
service calls, and standardized error responses.
*/

#include "moneymate/PersonalExpenseController.h"

#include "moneymate/Errors.h"
#include "moneymate/PersonalExpenseService.h"
#include "moneymate/Validation.h"

#include <algorithm>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>

namespace moneymate
{
    namespace
    {
        // Same pagination rules as the group expense list.
        std::int64_t positiveQueryParameter(const drogon::HttpRequestPtr &request,
                                            const std::string &name,
                                            std::int64_t fallback)
        {
            const auto &parameters = request->getParameters();
            const auto found = parameters.find(name);
            if (found == parameters.end())
                return fallback;
            try
            {
                std::size_t consumed = 0;
                const auto parsed = std::stoll(found->second, &consumed);
                if (consumed != found->second.size() || parsed < 1)
                    throw std::invalid_argument("invalid");
                return parsed;
            }
            catch (const std::exception &)
            {
                throw DomainError(drogon::k400BadRequest, "invalid_pagination",
                                  name + " must be a positive integer");
            }
        }

        std::int64_t requesterId(const drogon::HttpRequestPtr &request)
        {
            return request->attributes()->get<std::int64_t>("user_id");
        }

        PersonalExpenseInput jsonBody(const drogon::HttpRequestPtr &request)
        {
            const auto json = request->getJsonObject();
            if (!json)
                throw DomainError(drogon::k400BadRequest, "invalid_json", "Expected a JSON object");
            return validatePersonalExpense(*json);
        }

        // Runs a handler and turns any error into the standard error response.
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

    void PersonalExpenseController::list(const drogon::HttpRequestPtr &request,
                                         std::function<void(const drogon::HttpResponsePtr &)> &&callback)
    {
        respond(callback, [&]
                {
            const auto page = positiveQueryParameter(request, "page", 1);
            const auto page_size = std::min<std::int64_t>(positiveQueryParameter(request, "page_size", 50), 100);
            if (page > std::numeric_limits<std::int64_t>::max() / page_size)
            {
                throw DomainError(drogon::k400BadRequest, "invalid_pagination",
                                  "Pagination offset is too large");
            }
            return jsonResponse(PersonalExpenseService().list(requesterId(request), page, page_size)); });
    }

    void PersonalExpenseController::create(const drogon::HttpRequestPtr &request,
                                           std::function<void(const drogon::HttpResponsePtr &)> &&callback)
    {
        respond(callback, [&]
                { return jsonResponse(PersonalExpenseService().create(requesterId(request), jsonBody(request)),
                                      drogon::k201Created); });
    }

    void PersonalExpenseController::update(const drogon::HttpRequestPtr &request,
                                           std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                           std::int64_t expense_id)
    {
        respond(callback, [&]
                { return jsonResponse(
                      PersonalExpenseService().update(requesterId(request), expense_id, jsonBody(request))); });
    }

    void PersonalExpenseController::remove(const drogon::HttpRequestPtr &request,
                                           std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                           std::int64_t expense_id)
    {
        respond(callback, [&]
                {
            PersonalExpenseService().remove(requesterId(request), expense_id);
            auto response = drogon::HttpResponse::newHttpResponse();
            response->setStatusCode(drogon::k204NoContent);
            return response; });
    }

} // namespace moneymate
