#pragma once

#include <cstdint>
#include <string>

namespace moneymate {

class TokenService {
  public:
    static TokenService& instance();
    void initialize(std::string secret);
    std::string issue(std::int64_t user_id) const;
    std::int64_t verify(const std::string& token) const;

  private:
    std::string secret_;
};

}  // namespace moneymate
