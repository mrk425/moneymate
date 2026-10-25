/*
This file checks and normalizes registration and profile input to ensure consistent data is stored

It normalizes the following inputs:
- names
- email addresses
- passwords
- positive integer amounts in cents.
*/

#include "moneymate/Validation.h"

#include "moneymate/Errors.h"

#include <algorithm>
#include <cctype>
#include <limits>

namespace moneymate
{
    namespace
    {

        std::string trim(std::string value)
        {
            const auto first = value.find_first_not_of(" \t\r\n");
            if (first == std::string::npos)
                return "";
            const auto last = value.find_last_not_of(" \t\r\n");
            return value.substr(first, last - first + 1);
        }

        void requireOnlyFields(const Json::Value &json, std::initializer_list<const char *> allowed)
        {
            // Reject misspelled or unsupported JSON fields instead of silently ignoring them.
            if (!json.isObject())
                throw DomainError(drogon::k400BadRequest, "invalid_json", "Expected a JSON object");
            for (const auto &key : json.getMemberNames())
            {
                const bool found = std::any_of(allowed.begin(), allowed.end(),
                                               [&](const char *candidate)
                                               { return key == candidate; });
                if (!found)
                    throw DomainError(drogon::k400BadRequest, "unknown_field", "Unknown field: " + key);
            }
        }

        bool isGeneratedUsername(const std::string &username)
        {
            constexpr const char *prefix = "user_";
            if (username.rfind(prefix, 0) != 0 || username.size() == 5)
                return false;
            return std::all_of(username.begin() + 5, username.end(),
                               [](unsigned char character)
                               { return std::isdigit(character) != 0; });
        }

        bool isAsciiAlphanumeric(unsigned char character)
        {
            return (character >= 'a' && character <= 'z') ||
                   (character >= '0' && character <= '9');
        }

    } // namespace

    std::string validateName(const std::string &name)
    {
        const auto normalized = trim(name);
        if (normalized.empty() || normalized.size() > 100)
        {
            throw DomainError(drogon::k400BadRequest, "invalid_name", "Name must be 1 to 100 characters");
        }
        return normalized;
    }

    std::string validateEmail(const std::string &email)
    {
        std::string normalized = trim(email);
        std::transform(normalized.begin(), normalized.end(), normalized.begin(),
                       [](unsigned char c)
                       { return static_cast<char>(std::tolower(c)); });
        const auto at = normalized.find('@');
        if (normalized.size() > 254 || at == std::string::npos || at == 0 ||
            at == normalized.size() - 1 || normalized.find('@', at + 1) != std::string::npos ||
            normalized.find_first_of(" \t\r\n") != std::string::npos ||
            normalized.find('.', at) == std::string::npos)
        {
            throw DomainError(drogon::k400BadRequest, "invalid_email", "Provide a valid email address");
        }
        return normalized;
    }

    std::string validateUsername(const std::string &username, bool allow_generated)
    {
        std::string normalized = trim(username);
        std::transform(normalized.begin(), normalized.end(), normalized.begin(),
                       [](unsigned char character)
                       { return static_cast<char>(std::tolower(character)); });
        const bool valid_characters = std::all_of(normalized.begin(), normalized.end(),
                                                  [](unsigned char character)
                                                  { return isAsciiAlphanumeric(character) || character == '_'; });
        if (normalized.size() < 3 || normalized.size() > 30 ||
            !isAsciiAlphanumeric(static_cast<unsigned char>(normalized.front())) || !valid_characters)
        {
            throw DomainError(drogon::k400BadRequest, "invalid_username",
                              "Username must be 3 to 30 letters, numbers, or underscores and start with a letter or number");
        }
        if (!allow_generated && isGeneratedUsername(normalized))
        {
            throw DomainError(drogon::k400BadRequest, "invalid_username",
                              "Usernames matching user_<digits> are reserved");
        }
        return normalized;
    }

    RegistrationInput validateRegistration(const Json::Value &json)
    {
        requireOnlyFields(json, {"name", "email", "password", "username"});
        if (!json.isMember("name") || !json["name"].isString() ||
            !json.isMember("email") || !json["email"].isString() ||
            !json.isMember("password") || !json["password"].isString())
        {
            throw DomainError(drogon::k400BadRequest, "invalid_request", "Name, email, and password are required strings");
        }
        RegistrationInput input{validateName(json["name"].asString()),
                                validateEmail(json["email"].asString()),
                                json["password"].asString(),
                                std::nullopt};
        if (json.isMember("username"))
        {
            if (!json["username"].isString())
                throw DomainError(drogon::k400BadRequest, "invalid_username", "Username must be a string");
            input.username = validateUsername(json["username"].asString());
        }
        if (input.password.size() < 12 || input.password.size() > 72 ||
            input.password.find('\0') != std::string::npos)
        {
            throw DomainError(drogon::k400BadRequest, "invalid_password",
                              "Password must be 12 to 72 bytes and contain no null byte");
        }
        return input;
    }

    ProfileInput validateProfile(const Json::Value &json)
    {
        requireOnlyFields(json, {"name", "username", "preferences"});
        ProfileInput input;
        if (json.isMember("name"))
        {
            if (!json["name"].isString())
                throw DomainError(drogon::k400BadRequest, "invalid_name", "Name must be a string");
            input.has_name = true;
            input.name = validateName(json["name"].asString());
        }
        if (json.isMember("username"))
        {
            if (!json["username"].isString())
                throw DomainError(drogon::k400BadRequest, "invalid_username", "Username must be a string");
            input.has_username = true;
            input.username = validateUsername(json["username"].asString());
        }
        if (json.isMember("preferences"))
        {
            if (!json["preferences"].isObject())
            {
                throw DomainError(drogon::k400BadRequest, "invalid_preferences", "Preferences must be a JSON object");
            }
            input.has_preferences = true;
            input.preferences = json["preferences"];
        }
        if (!input.has_name && !input.has_username && !input.has_preferences)
        {
            throw DomainError(drogon::k400BadRequest, "invalid_request", "Provide name, username, or preferences");
        }
        return input;
    }

    GroupCreateInput validateGroupCreate(const Json::Value &json)
    {
        requireOnlyFields(json, {"name"});
        if (!json.isMember("name") || !json["name"].isString())
        {
            throw DomainError(drogon::k400BadRequest, "invalid_request", "Name is required and must be a string");
        }
        return {validateName(json["name"].asString())};
    }

    MemberLookupInput validateMemberLookup(const Json::Value &json)
    {
        requireOnlyFields(json, {"email", "username"});
        const bool has_email = json.isMember("email");
        const bool has_username = json.isMember("username");
        if (has_email == has_username)
        {
            throw DomainError(drogon::k400BadRequest, "invalid_member_identifier",
                              "Provide exactly one of email or username");
        }
        MemberLookupInput input;
        if (has_email)
        {
            if (!json["email"].isString())
                throw DomainError(drogon::k400BadRequest, "invalid_email", "Email must be a string");
            input.email = validateEmail(json["email"].asString());
        }
        else
        {
            if (!json["username"].isString())
                throw DomainError(drogon::k400BadRequest, "invalid_username", "Username must be a string");
            input.username = validateUsername(json["username"].asString(), true);
        }
        return input;
    }

    std::int64_t positiveCents(const Json::Value &value, const std::string &field)
    {
        // Financial writes use integer cents so clients cannot send rounded floats.
        if ((!value.isInt64() && !value.isUInt64()) ||
            (value.isUInt64() && value.asUInt64() > static_cast<Json::UInt64>(std::numeric_limits<std::int64_t>::max())) ||
            value.asInt64() <= 0)
        {
            throw DomainError(drogon::k400BadRequest, "invalid_money", field + " must be positive integer cents");
        }
        return value.asInt64();
    }

} // namespace moneymate
