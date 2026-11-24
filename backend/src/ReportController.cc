#include "moneymate/ReportController.h"

#include "moneymate/Errors.h"
#include "moneymate/ReportService.h"

#include <stdexcept>

namespace moneymate {
namespace {

std::int64_t requesterId(const drogon::HttpRequestPtr& request) {
    return request->attributes()->get<std::int64_t>("user_id");
}

std::int64_t budgetId(const drogon::HttpRequestPtr& request) {
    const auto found = request->getParameters().find("budget_id");
    if (found == request->getParameters().end()) {
        throw DomainError(drogon::k400BadRequest, "missing_budget_id", "budget_id is required");
    }
    try {
        std::size_t consumed = 0;
        const auto value = std::stoll(found->second, &consumed);
        if (consumed != found->second.size() || value < 1) throw std::invalid_argument("invalid");
        return value;
    } catch (const std::exception&) {
        throw DomainError(drogon::k400BadRequest, "invalid_budget_id",
                          "budget_id must be a positive integer");
    }
}

std::string weekStart(const drogon::HttpRequestPtr& request) {
    const auto found = request->getParameters().find("week_start");
    if (found == request->getParameters().end()) {
        throw DomainError(drogon::k400BadRequest, "invalid_week_start",
                          "week_start is required");
    }
    return validateWeekStart(found->second);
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

void ReportController::json(const drogon::HttpRequestPtr& request,
                            std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                            int year,
                            int month) {
    respond(callback, [&] {
        return jsonResponse(ReportService().monthly(requesterId(request), budgetId(request), year, month));
    });
}

void ReportController::csv(const drogon::HttpRequestPtr& request,
                           std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                           int year,
                           int month) {
    respond(callback, [&] {
        const auto selected_budget = budgetId(request);
        auto response = drogon::HttpResponse::newHttpResponse();
        response->setStatusCode(drogon::k200OK);
        response->setContentTypeString("text/csv; charset=utf-8");
        response->addHeader("Content-Disposition",
                            "attachment; filename=budget-" + std::to_string(selected_budget) + "-" +
                                reportPeriod(year, month) + ".csv");
        response->setBody(ReportService().monthlyCsv(
            requesterId(request), selected_budget, year, month));
        return response;
    });
}

void ReportController::weeklyJson(const drogon::HttpRequestPtr& request,
                                  std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
    respond(callback, [&] {
        return jsonResponse(ReportService().weekly(requesterId(request), budgetId(request),
                                                   weekStart(request)));
    });
}

void ReportController::weeklyCsv(const drogon::HttpRequestPtr& request,
                                 std::function<void(const drogon::HttpResponsePtr&)>&& callback) {
    respond(callback, [&] {
        const auto selected_budget = budgetId(request);
        const auto start = weekStart(request);
        auto response = drogon::HttpResponse::newHttpResponse();
        response->setStatusCode(drogon::k200OK);
        response->setContentTypeString("text/csv; charset=utf-8");
        response->addHeader("Content-Disposition",
                            "attachment; filename=budget-" + std::to_string(selected_budget) +
                                "-week-" + start + ".csv");
        response->setBody(ReportService().weeklyCsv(requesterId(request), selected_budget, start));
        return response;
    });
}

}  // namespace moneymate
