/*
handles /health and reterns "status" : "ok"
*/

#include "moneymate/HealthController.h"

#include "moneymate/Errors.h"

namespace moneymate
{

    void HealthController::get(const drogon::HttpRequestPtr &,
                               std::function<void(const drogon::HttpResponsePtr &)> &&callback)
    {
        Json::Value result(Json::objectValue);
        result["status"] = "ok";
        callback(jsonResponse(result));
    }

} // namespace moneymate
