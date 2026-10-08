#pragma once

#include <drogon/HttpResponse.h>

#include <stdexcept>
#include <string>

namespace moneymate {

class DomainError : public std::runtime_error {
  public:
    DomainError(drogon::HttpStatusCode status, std::string code, std::string message);
    drogon::HttpStatusCode status() const noexcept { return status_; }
    const std::string& code() const noexcept { return code_; }

  private:
    drogon::HttpStatusCode status_;
    std::string code_;
};

drogon::HttpResponsePtr errorResponse(drogon::HttpStatusCode status,
                                      const std::string& code,
                                      const std::string& message);
drogon::HttpResponsePtr errorResponse(const DomainError& error);
drogon::HttpResponsePtr internalErrorResponse();
drogon::HttpResponsePtr jsonResponse(const Json::Value& body,
                                     drogon::HttpStatusCode status = drogon::k200OK);

}  // namespace moneymate
