#include "moneymate/NotificationController.h"

#include "moneymate/Errors.h"
#include "moneymate/NotificationService.h"

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace moneymate {
namespace {

std::int64_t requesterId(const drogon::HttpRequestPtr& request) {
    return request->attributes()->get<std::int64_t>("user_id");
}

std::int64_t positiveParameter(const drogon::HttpRequestPtr& request,
                               const std::string& name,
                               std::int64_t fallback) {
    const auto found = request->getParameters().find(name);
    if (found == request->getParameters().end()) return fallback;
    try {
        std::size_t consumed = 0;
        const auto value = std::stoll(found->second, &consumed);
        if (consumed != found->second.size() || value < 1) throw std::invalid_argument("invalid");
        return value;
    } catch (const std::exception&) {
        throw DomainError(drogon::k400BadRequest, "invalid_pagination",
                          name + " must be a positive integer");
    }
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

void NotificationController::list(
    const drogon::HttpRequestPtr& request,
    std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
    respond(callback, [&] {
        const auto page = positiveParameter(request, "page", 1);
        const auto page_size = std::min<std::int64_t>(positiveParameter(request, "page_size", 50), 100);
        if (page > std::numeric_limits<std::int64_t>::max() / page_size) {
            throw DomainError(drogon::k400BadRequest, "invalid_pagination",
                              "Pagination offset is too large");
        }
        return jsonResponse(NotificationService().list(requesterId(request), page, page_size));
    });
}

void NotificationController::markRead(
    const drogon::HttpRequestPtr& request,
    std::function<void(const drogon::HttpResponsePtr&)>&& callback,
    std::int64_t notification_id) {
    respond(callback, [&] {
        return jsonResponse(NotificationService().markRead(requesterId(request), notification_id));
    });
}

}  // namespace moneymate
