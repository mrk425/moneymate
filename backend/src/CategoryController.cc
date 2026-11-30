/*
This file handles the Manage categories HTTP requests: JSON parsing, requester lookup, service
calls, and standardized error responses.
*/

#include "moneymate/CategoryController.h"

#include "moneymate/CategoryService.h"
#include "moneymate/Errors.h"
#include "moneymate/Validation.h"

#include <functional>

namespace moneymate
{
    namespace
    {
        std::int64_t requesterId(const drogon::HttpRequestPtr &request)
        {
            return request->attributes()->get<std::int64_t>("user_id");
        }

        CategoryInput jsonBody(const drogon::HttpRequestPtr &request)
        {
            const auto json = request->getJsonObject();
            if (!json)
                throw DomainError(drogon::k400BadRequest, "invalid_json", "Expected a JSON object");
            return validateCategory(*json);
        }

        void respond(const std::function<void(const drogon::HttpResponsePtr &)> &callback,
                     const std::function<drogon::HttpResponsePtr()> &handler)
        {
            try
            {
                callback(handler());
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
    } // namespace

    void CategoryController::list(const drogon::HttpRequestPtr &request,
                                  std::function<void(const drogon::HttpResponsePtr &)> &&callback)
    {
        respond(callback, [&]
                { return jsonResponse(CategoryService().list(requesterId(request))); });
    }

    void CategoryController::create(const drogon::HttpRequestPtr &request,
                                    std::function<void(const drogon::HttpResponsePtr &)> &&callback)
    {
        respond(callback, [&]
                { return jsonResponse(CategoryService().create(requesterId(request), jsonBody(request)),
                                      drogon::k201Created); });
    }

    void CategoryController::update(const drogon::HttpRequestPtr &request,
                                    std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                    std::int64_t category_id)
    {
        respond(callback, [&]
                { return jsonResponse(
                      CategoryService().update(requesterId(request), category_id, jsonBody(request))); });
    }

    void CategoryController::remove(const drogon::HttpRequestPtr &request,
                                    std::function<void(const drogon::HttpResponsePtr &)> &&callback,
                                    std::int64_t category_id)
    {
        respond(callback, [&]
                {
            CategoryService().remove(requesterId(request), category_id);
            auto response = drogon::HttpResponse::newHttpResponse();
            response->setStatusCode(drogon::k204NoContent);
            return response; });
    }

} // namespace moneymate
