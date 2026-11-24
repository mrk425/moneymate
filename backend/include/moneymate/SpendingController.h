#pragma once

#include <drogon/HttpController.h>

namespace moneymate {

class SpendingController : public drogon::HttpController<SpendingController> {
  public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(SpendingController::byCategory, "/api/v1/spending/by-category", drogon::Get,
                  "moneymate::AuthFilter");
    METHOD_LIST_END

    void byCategory(const drogon::HttpRequestPtr& request,
                    std::function<void(const drogon::HttpResponsePtr&)>&& callback);
};

}  // namespace moneymate
