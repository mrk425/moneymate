#include "moneymate/ProfileService.h"

#include "moneymate/Errors.h"
#include "moneymate/UserRepository.h"

namespace moneymate {

Json::Value ProfileService::get(std::int64_t user_id) const {
    const auto user = UserRepository().findById(user_id);
    if (!user) throw DomainError(drogon::k401Unauthorized, "invalid_token", "Account is unavailable");
    return publicUser(*user);
}

Json::Value ProfileService::update(std::int64_t user_id, const ProfileInput& input) const {
    UserRepository users;
    const auto user = users.findById(user_id);
    if (!user) throw DomainError(drogon::k401Unauthorized, "invalid_token", "Account is unavailable");
    // Omitted fields stay unchanged; submitted preferences replace the whole object.
    return publicUser(users.updateProfile(user_id,
                                          input.has_name ? input.name : user->name,
                                          input.has_preferences ? input.preferences : user->preferences));
}

}  // namespace moneymate
