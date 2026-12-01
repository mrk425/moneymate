#pragma once

#include "moneymate/Validation.h"

#include <json/json.h>

#include <string>

namespace moneymate {

class AuthService {
  public:
    // Throws if the email or username is already taken.
    void requireAvailable(const RegistrationInput& input) const;
    Json::Value registerUser(const RegistrationInput& input) const;
    Json::Value login(const std::string& email, const std::string& password) const;
};

}  // namespace moneymate
