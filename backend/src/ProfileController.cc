/*
This file handles an authenticated profile read and update requests by passing the verified user ID to ProfileService
*/

#include "moneymate/ProfileController.h"

#include "moneymate/Errors.h"
#include "moneymate/ProfileService.h"

namespace moneymate
{

    void ProfileController::get(const drogon::HttpRequestPtr &request,
                                std::function<void(const drogon::HttpResponsePtr &)> &&callback)
    {
        try
        {
            // AuthFilter populated user_id before this handler ran.
            const auto user_id = request->attributes()->get<std::int64_t>("user_id");
            callback(jsonResponse(ProfileService().get(user_id)));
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

    void ProfileController::update(const drogon::HttpRequestPtr &request,
                                   std::function<void(const drogon::HttpResponsePtr &)> &&callback)
    {
        try
        {
            const auto json = request->getJsonObject();
            if (!json)
                throw DomainError(drogon::k400BadRequest, "invalid_json", "Expected a JSON object");
            const auto user_id = request->attributes()->get<std::int64_t>("user_id");
            callback(jsonResponse(ProfileService().update(user_id, validateProfile(*json))));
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
