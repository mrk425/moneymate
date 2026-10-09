#pragma once

#include <drogon/HttpController.h>

namespace moneymate {

class HealthController : public drogon::HttpController<HealthController> {
  public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(HealthController::get, "/health", drogon::Get);
    METHOD_LIST_END

    void get(const drogon::HttpRequestPtr& request,
             std::function<void(const drogon::HttpResponsePtr&)>&& callback);
};

}  // namespace moneymate
