#pragma once

#include <json/json.h>

#include <cstdint>
#include <string>

namespace moneymate {

struct RegistrationInput {
    std::string name;
    std::string email;
    std::string password;
};

struct ProfileInput {
    bool has_name = false;
    std::string name;
    bool has_preferences = false;
    Json::Value preferences;
};

RegistrationInput validateRegistration(const Json::Value& json);
ProfileInput validateProfile(const Json::Value& json);
std::string validateEmail(const std::string& email);
std::string validateName(const std::string& name);
std::int64_t positiveCents(const Json::Value& value, const std::string& field);

}  // namespace moneymate
