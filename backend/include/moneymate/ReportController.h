#pragma once

#include <drogon/HttpController.h>

namespace moneymate {

class ReportController : public drogon::HttpController<ReportController> {
  public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(ReportController::weeklyCsv, "/api/v1/reports/weekly.csv", drogon::Get,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(ReportController::weeklyJson, "/api/v1/reports/weekly", drogon::Get,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(ReportController::csv, "/api/v1/reports/{year}/{month}.csv", drogon::Get,
                  "moneymate::AuthFilter");
    ADD_METHOD_TO(ReportController::json, "/api/v1/reports/{year}/{month}", drogon::Get,
                  "moneymate::AuthFilter");
    METHOD_LIST_END

    void json(const drogon::HttpRequestPtr& request,
              std::function<void(const drogon::HttpResponsePtr&)>&& callback,
              int year,
              int month);
    void csv(const drogon::HttpRequestPtr& request,
             std::function<void(const drogon::HttpResponsePtr&)>&& callback,
             int year,
             int month);
    void weeklyJson(const drogon::HttpRequestPtr& request,
                    std::function<void(const drogon::HttpResponsePtr&)>&& callback);
    void weeklyCsv(const drogon::HttpRequestPtr& request,
                   std::function<void(const drogon::HttpResponsePtr&)>&& callback);
};

}  // namespace moneymate
