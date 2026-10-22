/*
This file retrieves and updates a user’s public profile
Omitted fields stay unchanged and supplied preferences replace the whole preferences object

eg. saved preferences are {"currency": "CAD", "theme": "light"}
request sends {"preferences": {"theme": "dark"}}
new preferences -> {"theme": "dark"} deleting currency

if no preference is entered then they will stay as they are
*/

#include "moneymate/ProfileService.h"

#include "moneymate/Errors.h"
#include "moneymate/UserRepository.h"

#include <drogon/orm/Exception.h>

namespace moneymate
{

    Json::Value ProfileService::get(std::int64_t user_id) const
    {
        const auto user = UserRepository().findById(user_id);
        if (!user)
            throw DomainError(drogon::k401Unauthorized, "invalid_token", "Account is unavailable");
        return publicUser(*user);
    }

    Json::Value ProfileService::update(std::int64_t user_id, const ProfileInput &input) const
    {
        UserRepository users;
        const auto user = users.findById(user_id);
        if (!user)
            throw DomainError(drogon::k401Unauthorized, "invalid_token", "Account is unavailable");
        const std::string username = input.has_username ? input.username : user->username;
        if (const auto existing = users.findByUsername(username); existing && existing->id != user_id)
        {
            throw DomainError(drogon::k409Conflict, "username_in_use", "This username is already in use");
        }
        // Omitted fields stay unchanged; submitted preferences replace the whole object.
        try
        {
            return publicUser(users.updateProfile(user_id,
                                                  input.has_name ? input.name : user->name,
                                                  username,
                                                  input.has_preferences ? input.preferences : user->preferences));
        }
        catch (const drogon::orm::IntegrityConstraintViolation &)
        {
            if (const auto existing = users.findByUsername(username); existing && existing->id != user_id)
            {
                throw DomainError(drogon::k409Conflict, "username_in_use", "This username is already in use");
            }
            throw;
        }
    }

} // namespace moneymate
