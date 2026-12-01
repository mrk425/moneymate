#pragma once

#include <json/json.h>

#include <functional>
#include <string>

namespace moneymate {

// Asks ZeroBounce whether a mailbox can receive mail. Never blocks the caller.
class EmailVerifier {
  public:
    enum class Verdict {
        Accepted,      // ZeroBounce found no reason to refuse the address.
        Rejected,      // The address is undeliverable, disposable or harmful.
        Unavailable,   // No usable answer (timeout, bad key, out of credits, ...).
    };
    using Callback = std::function<void(Verdict)>;

    static constexpr double kTimeoutSeconds = 10.0;

    // An empty key turns the check off. Call before the first request.
    static void configure(const std::string& api_key, const std::string& base_url);

    // Must be called on a Drogon event loop thread; `callback` runs on that same thread.
    static void verify(const std::string& email, Callback callback);

    // Maps a ZeroBounce /v2/validate response body to a verdict.
    static Verdict verdictFor(const Json::Value& body);
};

}  // namespace moneymate
