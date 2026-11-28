#pragma once

#include <drogon/HttpController.h>

namespace moneymate {

class ReceiptController : public drogon::HttpController<ReceiptController> {
  public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(ReceiptController::upload,
                  "/api/v1/groups/{group_id}/expenses/{expense_id}/receipt", drogon::Post,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(ReceiptController::download,
                  "/api/v1/groups/{group_id}/expenses/{expense_id}/receipt", drogon::Get,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(ReceiptController::uploadProof,
                  "/api/v1/groups/{group_id}/settlements/{settlement_id}/proof", drogon::Post,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(ReceiptController::downloadProof,
                  "/api/v1/groups/{group_id}/settlements/{settlement_id}/proof", drogon::Get,
                  "moneymate::AuthFilter");
    METHOD_LIST_END

    void upload(const drogon::HttpRequestPtr& request,
                std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                std::int64_t group_id,
                std::int64_t expense_id);
    void download(const drogon::HttpRequestPtr& request,
                  std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                  std::int64_t group_id,
                  std::int64_t expense_id);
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
