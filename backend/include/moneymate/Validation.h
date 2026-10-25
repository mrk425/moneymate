#pragma once

#include <json/json.h>

#include <cstdint>
#include <optional>
#include <string>

namespace moneymate {

struct RegistrationInput {
    std::string name;
    std::string email;
    std::string password;
    std::optional<std::string> username;
};

struct ProfileInput {
    bool has_name = false;
    std::string name;
    bool has_username = false;
    std::string username;
    bool has_preferences = false;
    Json::Value preferences;
};

struct GroupCreateInput {
    std::string name;
};

struct MemberLookupInput {
    std::optional<std::string> email;
    std::optional<std::string> username;
};

RegistrationInput validateRegistration(const Json::Value& json);
ProfileInput validateProfile(const Json::Value& json);
GroupCreateInput validateGroupCreate(const Json::Value& json);
MemberLookupInput validateMemberLookup(const Json::Value& json);
std::string validateEmail(const std::string& email);
std::string validateName(const std::string& name);
std::string validateUsername(const std::string& username, bool allow_generated = false);
std::int64_t positiveCents(const Json::Value& value, const std::string& field);

}  // namespace moneymate
