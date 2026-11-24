/*
This file handles GET /api/v1/spending/by-category: it reads the optional from/to dates, asks
SpendingService for the breakdown, and returns it or a standard error.
*/

#include "moneymate/SpendingController.h"

#include "moneymate/Errors.h"
#include "moneymate/SpendingService.h"

#include <optional>

namespace moneymate
{
    namespace
    {
        std::optional<std::string> parameter(const drogon::HttpRequestPtr &request, const std::string &name)
        {
            const auto &parameters = request->getParameters();
            const auto found = parameters.find(name);
            if (found == parameters.end())
                return std::nullopt;
            return found->second;
        }

        // Written with 15 significant digits so a percent such as 52.6 is sent as 52.6
        // (the default 17 digits would send 52.600000000000001).
        drogon::HttpResponsePtr breakdownResponse(const Json::Value &body)
        {
            Json::StreamWriterBuilder builder;
            builder["indentation"] = "";
            builder.settings_["precision"] = 15;
            auto response = drogon::HttpResponse::newHttpResponse();
            response->setStatusCode(drogon::k200OK);
            response->setContentTypeCode(drogon::CT_APPLICATION_JSON);
            response->setBody(Json::writeString(builder, body));
            return response;
        }
    } // namespace

    void SpendingController::byCategory(const drogon::HttpRequestPtr &request,
                                        std::function<void(const drogon::HttpResponsePtr &)> &&callback)
    {
        try
        {
            const auto requester = request->attributes()->get<std::int64_t>("user_id");
            const auto range = validateDateRange(parameter(request, "from"), parameter(request, "to"));
            callback(breakdownResponse(SpendingService().byCategory(requester, range)));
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
