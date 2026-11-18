#pragma once

#include <drogon/HttpController.h>

namespace moneymate {

class BudgetController : public drogon::HttpController<BudgetController> {
  public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(BudgetController::list, "/api/v1/budgets", drogon::Get, "moneymate::AuthFilter");
    ADD_METHOD_TO(BudgetController::create, "/api/v1/budgets", drogon::Post, "moneymate::AuthFilter");
    ADD_METHOD_TO(BudgetController::get, "/api/v1/budgets/{budget_id}", drogon::Get,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(BudgetController::replace, "/api/v1/budgets/{budget_id}", drogon::Put,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(BudgetController::remove, "/api/v1/budgets/{budget_id}", drogon::Delete,
                  "moneymate::AuthFilter");
    METHOD_LIST_END

    void list(const drogon::HttpRequestPtr& request,
              std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void create(const drogon::HttpRequestPtr& request,
                std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void get(const drogon::HttpRequestPtr& request,
             std::function<void(const drogon::HttpResponsePtr&)>&& callback,
             std::int64_t budget_id);
    void replace(const drogon::HttpRequestPtr& request,
                 std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                 std::int64_t budget_id);
    void remove(const drogon::HttpRequestPtr& request,
                std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                std::int64_t budget_id);
};

}  // namespace moneymate
