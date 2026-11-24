/*
This file handles the end-of-month report request and its optional month query parameter.
*/

#include "moneymate/MonthEndReportController.h"

#include "moneymate/DashboardService.h"
#include "moneymate/Errors.h"
#include "moneymate/MonthEndReportService.h"

namespace moneymate
{

    void MonthEndReportController::report(const drogon::HttpRequestPtr &request,
                                          std::function<void(const drogon::HttpResponsePtr &)> &&callback)
    {
        try
        {
            const auto requester = request->attributes()->get<std::int64_t>("user_id");
            const auto &parameters = request->getParameters();
            const auto found = parameters.find("month");
            const auto month = found == parameters.end() ? currentUtcMonth() : validateMonth(found->second);
            callback(jsonResponse(MonthEndReportService().build(requester, month)));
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
