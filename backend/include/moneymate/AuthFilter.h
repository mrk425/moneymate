#pragma once

#include <drogon/HttpFilter.h>

namespace moneymate {

class AuthFilter : public drogon::HttpFilter<AuthFilter> {
  public:
    void doFilter(const drogon::HttpRequestPtr& request,
                  drogon::FilterCallback&& reject,
                  drogon::FilterChainCallback&& next) override;
};

}  // namespace moneymate
