/*
This file handles settlement HTTP requests, including JSON validation, requester lookup,
service calls, created responses, and standardized error handling.
*/

#include "moneymate/SettlementController.h"

#include "moneymate/Errors.h"
#include "moneymate/SettlementService.h"
#include "moneymate/Validation.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string>

namespace moneymate
{
    namespace
    {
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
    } // namespace

    void SettlementController::list(const drogon::HttpRequestPtr &request,
                                    std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                    std::int64_t group_id)
    {
        try
        {
            const auto page = positiveQueryParameter(request, "page", 1);
            const auto requested_page_size = positiveQueryParameter(request, "page_size", 50);
            const auto page_size = std::min<std::int64_t>(requested_page_size, 100);
            if (page > std::numeric_limits<std::int64_t>::max() / page_size)
            {
                throw DomainError(drogon::k400BadRequest, "invalid_pagination",
                                  "Pagination offset is too large");
            }
            const auto requester = request->attributes()->get<std::int64_t>("user_id");
            callback(jsonResponse(SettlementService().list(requester, group_id, page, page_size)));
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

    void SettlementController::create(const drogon::HttpRequestPtr &request,
                                      std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                      std::int64_t group_id)
    {
        try
        {
            const auto json = request->getJsonObject();
            if (!json)
                throw DomainError(drogon::k400BadRequest, "invalid_json", "Expected a JSON object");
            const auto requester = request->attributes()->get<std::int64_t>("user_id");
            callback(jsonResponse(
                SettlementService().create(requester, group_id, validateSettlementCreate(*json)),
                drogon::k201Created));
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

} // namespace moneymate
