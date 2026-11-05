/*
This file handles group and membership HTTP requests, including JSON parsing, pagination,
authenticated requester lookup, service calls, and standardized error responses.
*/

#include "moneymate/GroupController.h"

#include "moneymate/Errors.h"
#include "moneymate/GroupService.h"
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
            const auto &value = found->second;
            try
            {
                std::size_t consumed = 0;
                const auto parsed = std::stoll(value, &consumed);
                if (consumed != value.size() || parsed < 1)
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
    } // namespace

    void GroupController::list(const drogon::HttpRequestPtr &request,
                               std::function<void(const drogon::HttpResponsePtr &)> &&callback)
    {
        try
        {
            const auto page = positiveQueryParameter(request, "page", 1);
            const auto requested_page_size = positiveQueryParameter(request, "page_size", 50);
            const auto page_size = std::min<std::int64_t>(requested_page_size, 100);
            if (page > std::numeric_limits<std::int64_t>::max() / page_size)
                throw DomainError(drogon::k400BadRequest, "invalid_pagination", "Pagination offset is too large");
            callback(jsonResponse(GroupService().list(requesterId(request), page, page_size)));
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

    void GroupController::create(const drogon::HttpRequestPtr &request,
                                 std::function<void(const drogon::HttpResponsePtr &)> &&callback)
    {
        try
        {
            const auto json = request->getJsonObject();
            if (!json)
                throw DomainError(drogon::k400BadRequest, "invalid_json", "Expected a JSON object");
            callback(jsonResponse(GroupService().create(requesterId(request), validateGroupCreate(*json)),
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

    void GroupController::get(const drogon::HttpRequestPtr &request,
                              std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                              std::int64_t group_id)
    {
        try
        {
            callback(jsonResponse(GroupService().get(requesterId(request), group_id)));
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

    void GroupController::addMember(const drogon::HttpRequestPtr &request,
                                    std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                    std::int64_t group_id)
    {
        try
        {
            const auto json = request->getJsonObject();
            if (!json)
                throw DomainError(drogon::k400BadRequest, "invalid_json", "Expected a JSON object");
            callback(jsonResponse(GroupService().addMember(requesterId(request), group_id,
                                                           validateMemberLookup(*json)),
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

    void GroupController::rename(const drogon::HttpRequestPtr &request,
                                 std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                 std::int64_t group_id)
    {
        try
        {
            const auto json = request->getJsonObject();
            if (!json)
                throw DomainError(drogon::k400BadRequest, "invalid_json", "Expected a JSON object");
            // The body has the same shape and rules as creating a group: {"name": "..."}.
            callback(jsonResponse(GroupService().rename(requesterId(request), group_id,
                                                        validateGroupCreate(*json))));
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

    void GroupController::leave(const drogon::HttpRequestPtr &request,
                                std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                std::int64_t group_id)
    {
        try
        {
            callback(jsonResponse(GroupService().leave(requesterId(request), group_id)));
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
