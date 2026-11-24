#pragma once

#include <drogon/HttpController.h>

namespace moneymate {

class SavingsGoalController : public drogon::HttpController<SavingsGoalController> {
  public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(SavingsGoalController::list, "/api/v1/savings-goals", drogon::Get, "moneymate::AuthFilter");
    ADD_METHOD_TO(SavingsGoalController::create, "/api/v1/savings-goals", drogon::Post, "moneymate::AuthFilter");
    ADD_METHOD_TO(SavingsGoalController::get, "/api/v1/savings-goals/{goal_id}", drogon::Get,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(SavingsGoalController::update, "/api/v1/savings-goals/{goal_id}", drogon::Put,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(SavingsGoalController::remove, "/api/v1/savings-goals/{goal_id}", drogon::Delete,
                  "moneymate::AuthFilter");
    METHOD_LIST_END

    void list(const drogon::HttpRequestPtr& request,
              std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void create(const drogon::HttpRequestPtr& request,
                std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void get(const drogon::HttpRequestPtr& request,
             std::function<void(const drogon::HttpResponsePtr&)>&& callback,
             std::int64_t goal_id);
    void update(const drogon::HttpRequestPtr& request,
                std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                std::int64_t goal_id);
    void remove(const drogon::HttpRequestPtr& request,
                std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                std::int64_t goal_id);
};

}  // namespace moneymate
