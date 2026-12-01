/*
This file handles registration and login it does the following:
- checks for duplicate email
- hashes or verifies passwords
- returns a token plus public user data
*/

#include "moneymate/AuthService.h"
#include "moneymate/Errors.h"
#include "moneymate/Password.h"
#include "moneymate/Token.h"
#include "moneymate/UserRepository.h"

#include <drogon/orm/Exception.h>
#include <trantor/utils/Logger.h>

namespace moneymate
{
    namespace
    {

        Json::Value session(const UserRecord &user)
        {
            // Authentication is stateless - the client sends this signed token on later calls.
            Json::Value result(Json::objectValue);
            result["token"] = TokenService::instance().issue(user.id);
            result["token_type"] = "Bearer";
            result["expires_in_seconds"] = 86400;
            result["user"] = publicUser(user);
            return result;
        }

    } // namespace

    void AuthService::requireAvailable(const RegistrationInput &input) const
    {
        UserRepository users;
        if (users.findByEmail(input.email))
        {
            throw DomainError(drogon::k409Conflict, "email_in_use", "An account with this email already exists");
        }
        if (input.username && users.findByUsername(*input.username))
        {
            throw DomainError(drogon::k409Conflict, "username_in_use", "This username is already in use");
        }
    }

    Json::Value AuthService::registerUser(const RegistrationInput &input) const
    {
        UserRepository users;
        requireAvailable(input);
        const std::string hash = hashPassword(input.password);
        UserRecord created;
        try
        {
            created = users.create(input.name, input.email, hash, input.username);
        }
        catch (const drogon::orm::IntegrityConstraintViolation &)
        {
            // The database unique constraint also catches concurrent registrations.
            if (users.findByEmail(input.email))
            {
                throw DomainError(drogon::k409Conflict, "email_in_use", "An account with this email already exists");
            }
            if (input.username && users.findByUsername(*input.username))
            {
                throw DomainError(drogon::k409Conflict, "username_in_use", "This username is already in use");
            }
            throw;
        }
        LOG_INFO << "auth.registration_succeeded user_id=" << created.id;
        return session(created);
    }

    Json::Value AuthService::login(const std::string &email, const std::string &password) const
    {
        const auto user = UserRepository().findByEmail(email);
        if (!user || !verifyPassword(password, user->password_hash))
        {
            throw DomainError(drogon::k401Unauthorized, "invalid_credentials", "Invalid email or password");
        }
        LOG_INFO << "auth.login_succeeded user_id=" << user->id;
        return session(*user);
    }

} // namespace moneymate
