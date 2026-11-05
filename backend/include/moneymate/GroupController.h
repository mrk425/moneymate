#pragma once

#include <drogon/HttpController.h>

namespace moneymate {

class GroupController : public drogon::HttpController<GroupController> {
  public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(GroupController::list, "/api/v1/groups", drogon::Get, "moneymate::AuthFilter");
    ADD_METHOD_TO(GroupController::create, "/api/v1/groups", drogon::Post, "moneymate::AuthFilter");
    ADD_METHOD_TO(GroupController::get, "/api/v1/groups/{group_id}", drogon::Get, "moneymate::AuthFilter");
    ADD_METHOD_TO(GroupController::addMember, "/api/v1/groups/{group_id}/members", drogon::Post,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(GroupController::rename, "/api/v1/groups/{group_id}", drogon::Patch,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(GroupController::leave, "/api/v1/groups/{group_id}/members/me", drogon::Delete,
                  "moneymate::AuthFilter");
    METHOD_LIST_END

    void list(const drogon::HttpRequestPtr& request,
              std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void create(const drogon::HttpRequestPtr& request,
                std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void get(const drogon::HttpRequestPtr& request,
             std::function<void(const drogon::HttpResponsePtr&)>&& callback,
             std::int64_t group_id);
    void addMember(const drogon::HttpRequestPtr& request,
                   std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                   std::int64_t group_id);
    void rename(const drogon::HttpRequestPtr& request,
                std::function<void(const drogon::HttpResponsePtr&)>&& callback,
                std::int64_t group_id);
    void leave(const drogon::HttpRequestPtr& request,
               std::function<void(const drogon::HttpResponsePtr&)>&& callback,
               std::int64_t group_id);
};

}  // namespace moneymate
