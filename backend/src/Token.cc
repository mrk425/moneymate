/*
This file issues signed JWTs containing a user ID with a 24-hour expiry

The program flow executes as follows:
- verifies their signature
- issuer
- audience
- expiry
- user ID
*/

#include "moneymate/Token.h"

#include <jwt-cpp/jwt.h>

#include <chrono>
#include <stdexcept>

namespace moneymate
{

    TokenService &TokenService::instance()
    {
        static TokenService service;
        return service;
    }

    void TokenService::initialize(std::string secret)
    {
        secret_ = std::move(secret);
    }

    std::string TokenService::issue(std::int64_t user_id) const
    {
        const auto now = std::chrono::system_clock::now();
        // The subject is the account ID; the signed token expires after 24 hours.
        return jwt::create()
            .set_issuer("moneymate")
            .set_audience("moneymate-api")
            .set_subject(std::to_string(user_id))
            .set_issued_at(now)
            .set_expires_at(now + std::chrono::hours(24))
            .sign(jwt::algorithm::hs256{secret_});
    }

    std::int64_t TokenService::verify(const std::string &token) const
    {
        const auto decoded = jwt::decode(token);
        // Verify signature, algorithm, issuer, audience, and expiry before using sub.
        jwt::verify()
            .allow_algorithm(jwt::algorithm::hs256{secret_})
            .with_issuer("moneymate")
            .with_audience("moneymate-api")
            .verify(decoded);
        const auto subject = decoded.get_subject();
        std::size_t consumed = 0;
        const auto user_id = std::stoll(subject, &consumed);
        if (consumed != subject.size() || user_id <= 0)
            throw std::runtime_error("Invalid token subject");
        return user_id;
    }

} // namespace moneymate
