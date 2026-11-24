#pragma once

#include <drogon/HttpController.h>

namespace moneymate {

class MonthEndReportController : public drogon::HttpController<MonthEndReportController> {
  public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(MonthEndReportController::report, "/api/v1/reports/month-end", drogon::Get,
                  "moneymate::AuthFilter");
    METHOD_LIST_END

    void report(const drogon::HttpRequestPtr& request,
                std::function<void(const drogon::HttpResponsePtr&)>&& callback);
};

}  // namespace moneymate
