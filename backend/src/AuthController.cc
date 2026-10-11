/*
This file handles the registration and login HTTP requests, validates their JSON,
calls AuthService, and converts errors to responses.
*/

#include "moneymate/AuthController.h"
#include "moneymate/AuthService.h"
#include "moneymate/Errors.h"
#include "moneymate/Validation.h"

namespace moneymate
{

    void AuthController::registerUser(const drogon::HttpRequestPtr &request,
                                      std::function<void(const drogon::HttpResponsePtr &)> &&callback)
    {
        try
        {
            const auto json = request->getJsonObject();
            if (!json)
                throw DomainError(drogon::k400BadRequest, "invalid_json", "Expected a JSON object");
            callback(jsonResponse(AuthService().registerUser(validateRegistration(*json)), drogon::k201Created));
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

    void AuthController::login(const drogon::HttpRequestPtr &request,
                               std::function<void(const drogon::HttpResponsePtr &)> &&callback)
    {
        try
        {
            const auto json = request->getJsonObject();
            if (!json || !json->isObject() || !json->isMember("email") || !(*json)["email"].isString() ||
                !json->isMember("password") || !(*json)["password"].isString())
            {
                throw DomainError(drogon::k400BadRequest, "invalid_request", "Email and password are required strings");
            }
            callback(jsonResponse(AuthService().login(validateEmail((*json)["email"].asString()),
                                                      (*json)["password"].asString())));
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
