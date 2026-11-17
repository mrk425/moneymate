#include "moneymate/BudgetController.h"

#include "moneymate/BudgetService.h"
#include "moneymate/Errors.h"
#include "moneymate/Validation.h"

#include <algorithm>
#include <functional>
#include <limits>
#include <stdexcept>

namespace moneymate {
namespace {

std::int64_t requesterId(const drogon::HttpRequestPtr& request) {
    return request->attributes()->get<std::int64_t>("user_id");
}

std::int64_t positiveQueryParameter(const drogon::HttpRequestPtr& request,
                                    const std::string& name,
                                    std::int64_t fallback) {
    const auto found = request->getParameters().find(name);
    if (found == request->getParameters().end()) {
        return fallback;
    }
    try {
        std::size_t consumed = 0;
        const auto parsed = std::stoll(found->second, &consumed);
        if (consumed != found->second.size() || parsed < 1) {
            throw std::invalid_argument("invalid");
        }
        return parsed;
    } catch (const std::exception&) {
        throw DomainError(drogon::k400BadRequest, "invalid_pagination",
                          name + " must be a positive integer");
    }
}

BudgetInput jsonBody(const drogon::HttpRequestPtr& request) {
    const auto json = request->getJsonObject();
    if (!json) {
        throw DomainError(drogon::k400BadRequest, "invalid_json", "Expected a JSON object");
    }
    return validateBudget(*json);
}

void respond(const std::function<void(const drogon::HttpResponsePtr&)>& callback,
             const std::function<drogon::HttpResponsePtr()>& handler) {
    try {
        callback(handler());
    } catch (const DomainError& error) {
        callback(errorResponse(error));
    } catch (const std::exception&) {
        callback(internalErrorResponse());
    }
}

}  // namespace

void BudgetController::list(const drogon::HttpRequestPtr& request,
                            std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
    respond(callback, [&] {
        const auto page = positiveQueryParameter(request, "page", 1);
        const auto page_size = std::min<std::int64_t>(positiveQueryParameter(request, "page_size", 50), 100);
        if (page > std::numeric_limits<std::int64_t>::max() / page_size) {
            throw DomainError(drogon::k400BadRequest, "invalid_pagination",
                              "Pagination offset is too large");
        }
        return jsonResponse(BudgetService().list(requesterId(request), page, page_size));
    });
}

void BudgetController::create(const drogon::HttpRequestPtr& request,
                              std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
    respond(callback, [&] {
        return jsonResponse(BudgetService().create(requesterId(request), jsonBody(request)),
                            drogon::k201Created);
    });
}

void BudgetController::get(const drogon::HttpRequestPtr& request,
                           std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                           std::int64_t budget_id) {
    respond(callback, [&] { return jsonResponse(BudgetService().get(requesterId(request), budget_id)); });
}

void BudgetController::replace(const drogon::HttpRequestPtr& request,
                               std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                               std::int64_t budget_id) {
    respond(callback, [&] {
        return jsonResponse(BudgetService().replace(requesterId(request), budget_id, jsonBody(request)));
    });
}

void BudgetController::remove(const drogon::HttpRequestPtr& request,
                              std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                              std::int64_t budget_id) {
    respond(callback, [&] {
        BudgetService().remove(requesterId(request), budget_id);
        auto response = drogon::HttpResponse::newHttpResponse();
        response->setStatusCode(drogon::k204NoContent);
        return response;
    });
}

}  // namespace moneymate
