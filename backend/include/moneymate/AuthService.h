#pragma once

#include "moneymate/Validation.h"

#include <json/json.h>

#include <string>

namespace moneymate {

class AuthService {
  public:
    Json::Value registerUser(const RegistrationInput& input) const;
    Json::Value login(const std::string& email, const std::string& password) const;
};

}  // namespace moneymate
