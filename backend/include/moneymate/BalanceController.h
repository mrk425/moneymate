#pragma once

#include <drogon/HttpController.h>

namespace moneymate {

class BalanceController : public drogon::HttpController<BalanceController> {
  public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(BalanceController::list, "/api/v1/groups/{group_id}/balances", drogon::Get,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(BalanceController::suggestedSettlements,
                  "/api/v1/groups/{group_id}/balances/suggested-settlements", drogon::Get,
                  "moneymate::AuthFilter");
    METHOD_LIST_END

    void list(const drogon::HttpRequestPtr& request,
              std::function<void(const drogon::HttpResponsePtr&)>&& callback,
              std::int64_t group_id);
    void suggestedSettlements(const drogon::HttpRequestPtr& request,
                              std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                              std::int64_t group_id);
};

}  // namespace moneymate
