/*
This file is responsible for defineing application errors and builds consistent JSON success and error responses
We will hide internal exception details from clients
*/

#include "moneymate/Errors.h"

namespace moneymate
{

    DomainError::DomainError(drogon::HttpStatusCode status, std::string code, std::string message)
        : std::runtime_error(std::move(message)), status_(status), code_(std::move(code)) {}

    drogon::HttpResponsePtr jsonResponse(const Json::Value &body, drogon::HttpStatusCode status)
    {
        auto response = drogon::HttpResponse::newHttpJsonResponse(body);
        response->setStatusCode(status);
        return response;
    }

    drogon::HttpResponsePtr errorResponse(drogon::HttpStatusCode status,
                                          const std::string &code,
                                          const std::string &message)
    {
        Json::Value body(Json::objectValue);
        body["error"]["code"] = code;
        body["error"]["message"] = message;
        return jsonResponse(body, status);
    }

    drogon::HttpResponsePtr errorResponse(const DomainError &error)
    {
        return errorResponse(error.status(), error.code(), error.what());
    }

    drogon::HttpResponsePtr internalErrorResponse()
    {
        // Do not send exception details or database messages to API clients.
        return errorResponse(drogon::k500InternalServerError, "internal_error", "An internal error occurred");
    }

} // namespace moneymate
