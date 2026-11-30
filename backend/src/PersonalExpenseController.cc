/*
This file handles personal expense HTTP requests: JSON parsing, pagination, requester lookup,
service calls, and standardized error responses.
*/

#include "moneymate/PersonalExpenseController.h"

#include "moneymate/Errors.h"
#include "moneymate/DashboardService.h"
#include "moneymate/PersonalExpenseService.h"
#include "moneymate/TransactionImportService.h"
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

        BudgetLinkInput budgetLinkBody(const drogon::HttpRequestPtr &request)
        {
            const auto json = request->getJsonObject();
            if (!json)
                throw DomainError(drogon::k400BadRequest, "invalid_json", "Expected a JSON object");
            return validateBudgetLink(*json);
        }

        PersonalExpenseFilter filters(const drogon::HttpRequestPtr &request)
        {
            PersonalExpenseFilter filter;
            const auto &parameters = request->getParameters();
            if (const auto found = parameters.find("budget_id"); found != parameters.end())
            {
                try
                {
                    std::size_t consumed = 0;
                    const auto value = std::stoll(found->second, &consumed);
                    if (consumed != found->second.size() || value < 1)
                        throw std::invalid_argument("invalid");
                    filter.budget_id = value;
                }
                catch (const std::exception &)
                {
                    throw DomainError(drogon::k400BadRequest, "invalid_budget_id",
                                      "budget_id must be a positive integer");
                }
            }
            if (const auto found = parameters.find("month"); found != parameters.end())
                filter.month = validateMonth(found->second);
            if (const auto found = parameters.find("category"); found != parameters.end())
            {
                Json::Value body(Json::objectValue);
                body["category"] = found->second;
                body["budget_id"] = Json::Value(Json::nullValue);
                filter.category = validateBudgetLink(body).category;
            }
            if (const auto found = parameters.find("type"); found != parameters.end())
            {
                if (found->second != "expense" && found->second != "income")
                    throw DomainError(drogon::k400BadRequest, "invalid_type",
                                      "type must be \"expense\" or \"income\"");
                filter.type = found->second;
            }
            if (const auto found = parameters.find("source"); found != parameters.end())
            {
                if (found->second != "personal" && found->second != "recurring" &&
                    found->second != "group_share" && found->second != "group_settlement")
                    throw DomainError(drogon::k400BadRequest, "invalid_source",
                                      "source must be one of: personal, recurring, group_share, group_settlement");
                filter.source = found->second;
            }
            if (const auto found = parameters.find("from"); found != parameters.end())
                filter.from = validateCalendarDate(found->second, "from");
            if (const auto found = parameters.find("to"); found != parameters.end())
                filter.to = validateCalendarDate(found->second, "to");
            if (filter.from && filter.to && *filter.from > *filter.to)
                throw DomainError(drogon::k400BadRequest, "invalid_date_range", "from must not be after to");
            return filter;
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
            return jsonResponse(PersonalExpenseService().list(
                requesterId(request), page, page_size, filters(request))); });
    }

    void PersonalExpenseController::create(const drogon::HttpRequestPtr &request,
                                           std::function<void(const drogon::HttpResponsePtr &)> &&callback)
    {
        respond(callback, [&]
                { return jsonResponse(PersonalExpenseService().create(requesterId(request), jsonBody(request)),
                                      drogon::k201Created); });
    }

    void PersonalExpenseController::importCsv(const drogon::HttpRequestPtr &request,
                                              std::function<void(const drogon::HttpResponsePtr &)> &&callback)
    {
        respond(callback, [&]
                {
            const auto json = request->getJsonObject();
            if (!json || !json->isObject())
                throw DomainError(drogon::k400BadRequest, "invalid_json", "Expected a JSON object");
            for (const auto &key : json->getMemberNames())
                if (key != "csv" && key != "dry_run")
                    throw DomainError(drogon::k400BadRequest, "unknown_field", "Unknown field: " + key);
            if (!json->isMember("csv") || !(*json)["csv"].isString())
                throw DomainError(drogon::k400BadRequest, "invalid_csv", "csv is required and must be a string");
            if (json->isMember("dry_run") && !(*json)["dry_run"].isBool())
                throw DomainError(drogon::k400BadRequest, "invalid_dry_run", "dry_run must be true or false");
            const bool dry_run = json->get("dry_run", false).asBool();
            return jsonResponse(TransactionImportService().import(requesterId(request), (*json)["csv"].asString(),
                                                                 dry_run)); });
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

    void PersonalExpenseController::updateBudget(
        const drogon::HttpRequestPtr &request,
        std::function<void(const drogon::HttpResponsePtr &)> &&callback,
        std::int64_t expense_id)
    {
        respond(callback, [&]
                { return jsonResponse(PersonalExpenseService().updateBudgetLink(
                      requesterId(request), expense_id, budgetLinkBody(request))); });
    }

} // namespace moneymate
