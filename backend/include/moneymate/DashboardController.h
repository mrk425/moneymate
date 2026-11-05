#pragma once

#include <drogon/HttpController.h>

namespace moneymate {

class DashboardController : public drogon::HttpController<DashboardController> {
  public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(DashboardController::summary, "/api/v1/dashboard", drogon::Get,
                  "moneymate::AuthFilter");
    METHOD_LIST_END

    void summary(const drogon::HttpRequestPtr& request,
                 std::function<void(const drogon::HttpResponsePtr&)>&& callback);
};

}  // namespace moneymate
