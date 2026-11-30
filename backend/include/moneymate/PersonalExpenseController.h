#pragma once

#include <drogon/HttpController.h>

namespace moneymate {

class PersonalExpenseController : public drogon::HttpController<PersonalExpenseController> {
  public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(PersonalExpenseController::list, "/api/v1/personal-expenses", drogon::Get,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(PersonalExpenseController::create, "/api/v1/personal-expenses", drogon::Post,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(PersonalExpenseController::importCsv, "/api/v1/personal-expenses/import", drogon::Post,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(PersonalExpenseController::update, "/api/v1/personal-expenses/{expense_id}",
                  drogon::Put, "moneymate::AuthFilter");
    ADD_METHOD_TO(PersonalExpenseController::remove, "/api/v1/personal-expenses/{expense_id}",
                  drogon::Delete, "moneymate::AuthFilter");
    ADD_METHOD_TO(PersonalExpenseController::updateBudget,
                  "/api/v1/personal-expenses/{expense_id}/budget", drogon::Put,
                  "moneymate::AuthFilter");
    METHOD_LIST_END

    void list(const drogon::HttpRequestPtr& request,
              std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void create(const drogon::HttpRequestPtr& request,
                std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void importCsv(const drogon::HttpRequestPtr& request,
                   std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void update(const drogon::HttpRequestPtr& request,
                std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                std::int64_t expense_id);
    void remove(const drogon::HttpRequestPtr& request,
                std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                std::int64_t expense_id);
    void updateBudget(const drogon::HttpRequestPtr& request,
                      std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                      std::int64_t expense_id);
};

}  // namespace moneymate
