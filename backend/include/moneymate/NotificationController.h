#pragma once

#include <drogon/HttpController.h>

namespace moneymate {

class NotificationController : public drogon::HttpController<NotificationController> {
  public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(NotificationController::list, "/api/v1/notifications", drogon::Get,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(NotificationController::markRead,
                  "/api/v1/notifications/{notification_id}/read", drogon::Put,
                  "moneymate::AuthFilter");
    METHOD_LIST_END

    void list(const drogon::HttpRequestPtr& request,
              std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void markRead(const drogon::HttpRequestPtr& request,
                  std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                  std::int64_t notification_id);
};

}  // namespace moneymate
