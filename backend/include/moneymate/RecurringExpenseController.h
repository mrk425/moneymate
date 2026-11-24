#pragma once

#include <drogon/HttpController.h>

namespace moneymate {

class RecurringExpenseController : public drogon::HttpController<RecurringExpenseController> {
  public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(RecurringExpenseController::list, "/api/v1/recurring-expenses", drogon::Get,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(RecurringExpenseController::create, "/api/v1/recurring-expenses", drogon::Post,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(RecurringExpenseController::update, "/api/v1/recurring-expenses/{recurring_id}",
                  drogon::Put, "moneymate::AuthFilter");
    ADD_METHOD_TO(RecurringExpenseController::remove, "/api/v1/recurring-expenses/{recurring_id}",
                  drogon::Delete, "moneymate::AuthFilter");
    METHOD_LIST_END

    void list(const drogon::HttpRequestPtr& request,
              std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void create(const drogon::HttpRequestPtr& request,
                std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void update(const drogon::HttpRequestPtr& request,
                std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                std::int64_t recurring_id);
    void remove(const drogon::HttpRequestPtr& request,
                std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                std::int64_t recurring_id);
};

}  // namespace moneymate
