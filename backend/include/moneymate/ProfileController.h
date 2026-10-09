#pragma once

#include <drogon/HttpController.h>

namespace moneymate {

class ProfileController : public drogon::HttpController<ProfileController> {
  public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(ProfileController::get, "/api/v1/profile", drogon::Get, "moneymate::AuthFilter");
    ADD_METHOD_TO(ProfileController::update, "/api/v1/profile", drogon::Put, "moneymate::AuthFilter");
    METHOD_LIST_END

    void get(const drogon::HttpRequestPtr& request,
             std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void update(const drogon::HttpRequestPtr& request,
                std::function<void(const drogon::HttpResponsePtr&)>&& callback);
};

}  // namespace moneymate
