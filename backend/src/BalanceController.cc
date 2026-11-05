/*
This file handles the group balances HTTP request: it identifies the requester, calls the
balance service, and returns standardized error responses.
*/

#include "moneymate/BalanceController.h"

#include "moneymate/BalanceService.h"
#include "moneymate/Errors.h"

namespace moneymate
{

    void BalanceController::list(const drogon::HttpRequestPtr &request,
                                 std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                 std::int64_t group_id)
    {
        try
        {
            const auto requester = request->attributes()->get<std::int64_t>("user_id");
            callback(jsonResponse(BalanceService().list(requester, group_id)));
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

    void BalanceController::suggestedSettlements(
        const drogon::HttpRequestPtr &request,
        std::function<void(const drogon::HttpResponsePtr &)> &&callback,
        std::int64_t group_id)
    {
        try
        {
            const auto requester = request->attributes()->get<std::int64_t>("user_id");
            callback(jsonResponse(BalanceService().suggestedSettlements(requester, group_id)));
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
