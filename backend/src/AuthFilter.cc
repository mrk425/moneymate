/*
This file protects routes by checking the Bearer token and confirming the user still exists
It then adds the verified user ID to the request

Activated on login or account creation after token with profile request is sent.
*/

#include "moneymate/AuthFilter.h"
#include "moneymate/Errors.h"
#include "moneymate/Token.h"
#include "moneymate/UserRepository.h"

namespace moneymate
{

    void AuthFilter::doFilter(const drogon::HttpRequestPtr &request,
                              drogon::FilterCallback &&reject,
                              drogon::FilterChainCallback &&next)
    {
        // Protected controllers name this filter in their route declarations.
        const std::string header = request->getHeader("Authorization");
        if (header.size() <= 7 || header.substr(0, 7) != "Bearer ")
        {
            reject(errorResponse(drogon::k401Unauthorized, "missing_token", "Bearer token required"));
            return;
        }

        std::int64_t user_id;
        try
        {
            user_id = TokenService::instance().verify(header.substr(7));
        }
        catch (const std::exception &)
        {
            reject(errorResponse(drogon::k401Unauthorized, "invalid_token", "Token is invalid or expired"));
            return;
        }

        try
        {
            if (!UserRepository().findById(user_id))
            {
                reject(errorResponse(drogon::k401Unauthorized, "invalid_token", "Token is invalid or expired"));
                return;
            }
            // Controllers use this verified ID rather than accepting a user ID from JSON.
            request->attributes()->insert("user_id", user_id);
            next();
        }
        catch (const std::exception &)
        {
            reject(internalErrorResponse());
        }
    }
} // namespace moneymate
