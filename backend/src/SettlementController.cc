/*
This file handles settlement HTTP requests, including JSON validation, requester lookup,
service calls, created responses, and standardized error handling.
*/

#include "moneymate/SettlementController.h"

#include "moneymate/Errors.h"
#include "moneymate/SettlementService.h"
#include "moneymate/Validation.h"

namespace moneymate
{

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

    void SettlementController::list(const drogon::HttpRequestPtr &request,
                                    std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                    std::int64_t group_id)
    {
        try
        {
            const auto requester = request->attributes()->get<std::int64_t>("user_id");
            callback(jsonResponse(SettlementService().list(requester, group_id)));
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
