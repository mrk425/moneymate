/*
This file handles the dashboard HTTP request and its optional month query parameter.
*/

#include "moneymate/DashboardController.h"

#include "moneymate/DashboardService.h"
#include "moneymate/Errors.h"

namespace moneymate
{

    void DashboardController::summary(const drogon::HttpRequestPtr &request,
                                      std::function<void(const drogon::HttpResponsePtr &)> &&callback)
    {
        try
        {
            const auto requester = request->attributes()->get<std::int64_t>("user_id");
            const auto &parameters = request->getParameters();
            const auto found = parameters.find("month");
            const auto month = found == parameters.end() ? currentUtcMonth() : validateMonth(found->second);
            callback(jsonResponse(DashboardService().summary(requester, month)));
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
