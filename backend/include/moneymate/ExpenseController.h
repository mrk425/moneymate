#pragma once

#include <drogon/HttpController.h>

namespace moneymate {

class ExpenseController : public drogon::HttpController<ExpenseController> {
  public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(ExpenseController::list, "/api/v1/groups/{group_id}/expenses", drogon::Get,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(ExpenseController::create, "/api/v1/groups/{group_id}/expenses", drogon::Post,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(ExpenseController::update, "/api/v1/groups/{group_id}/expenses/{expense_id}",
                  drogon::Put, "moneymate::AuthFilter");
    METHOD_LIST_END

    void list(const drogon::HttpRequestPtr& request,
              std::function<void(const drogon::HttpResponsePtr&)>&& callback,
              std::int64_t group_id);
    void create(const drogon::HttpRequestPtr& request,
                std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                std::int64_t group_id);
    void update(const drogon::HttpRequestPtr& request,
                std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                std::int64_t group_id,
                std::int64_t expense_id);
};

}  // namespace moneymate
