#pragma once

#include <drogon/HttpController.h>

namespace moneymate {

class CategoryController : public drogon::HttpController<CategoryController> {
  public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(CategoryController::list, "/api/v1/categories", drogon::Get, "moneymate::AuthFilter");
    ADD_METHOD_TO(CategoryController::create, "/api/v1/categories", drogon::Post, "moneymate::AuthFilter");
    ADD_METHOD_TO(CategoryController::update, "/api/v1/categories/{category_id}", drogon::Put,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(CategoryController::remove, "/api/v1/categories/{category_id}", drogon::Delete,
                  "moneymate::AuthFilter");
    METHOD_LIST_END

    void list(const drogon::HttpRequestPtr& request,
              std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void create(const drogon::HttpRequestPtr& request,
                std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void update(const drogon::HttpRequestPtr& request,
                std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                std::int64_t category_id);
    void remove(const drogon::HttpRequestPtr& request,
                std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                std::int64_t category_id);
};

}  // namespace moneymate
