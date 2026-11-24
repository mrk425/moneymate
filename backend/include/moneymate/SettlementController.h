#pragma once

#include <drogon/HttpController.h>

namespace moneymate {

class SettlementController : public drogon::HttpController<SettlementController> {
  public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(SettlementController::list, "/api/v1/groups/{group_id}/settlements",
                  drogon::Get, "moneymate::AuthFilter");
    ADD_METHOD_TO(SettlementController::create, "/api/v1/groups/{group_id}/settlements",
                  drogon::Post, "moneymate::AuthFilter");
    ADD_METHOD_TO(SettlementController::uploadProof,
                  "/api/v1/groups/{group_id}/settlements/{settlement_id}/proof", drogon::Post,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(SettlementController::downloadProof,
                  "/api/v1/groups/{group_id}/settlements/{settlement_id}/proof", drogon::Get,
                  "moneymate::AuthFilter");
    METHOD_LIST_END

    void list(const drogon::HttpRequestPtr& request,
              std::function<void(const drogon::HttpResponsePtr&)>&& callback,
              std::int64_t group_id);
    void create(const drogon::HttpRequestPtr& request,
                std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                std::int64_t group_id);
    void uploadProof(const drogon::HttpRequestPtr& request,
                     std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                     std::int64_t group_id,
                     std::int64_t settlement_id);
    void downloadProof(const drogon::HttpRequestPtr& request,
                       std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                       std::int64_t group_id,
                       std::int64_t settlement_id);
};

}  // namespace moneymate
