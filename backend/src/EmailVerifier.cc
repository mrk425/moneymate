/*
This file checks an email address with the ZeroBounce API. Does the following:
- sends the address to ZeroBounce without blocking the event loop
- decides which ZeroBounce statuses are refused
- reports "unavailable" when ZeroBounce gives no usable answer
*/

#include "moneymate/EmailVerifier.h"

#include <drogon/HttpClient.h>
#include <trantor/net/EventLoop.h>
#include <trantor/utils/Logger.h>

namespace moneymate
{
    namespace
    {
        // Written once at startup, before any request is served.
        std::string configured_key;
        std::string configured_url;
    } // namespace

    void EmailVerifier::configure(const std::string &api_key, const std::string &base_url)
    {
        configured_key = api_key;
        configured_url = base_url;
    }

    EmailVerifier::Verdict EmailVerifier::verdictFor(const Json::Value &body)
    {
        // Errors such as a bad key or no remaining credits have no "status".
        if (!body.isObject() || !body["status"].isString())
            return Verdict::Unavailable;
        const std::string status = body["status"].asString();
        if (status == "invalid" || status == "spamtrap")
            return Verdict::Rejected;
        if (status == "do_not_mail")
        {
            // Shared mailboxes such as info@ are real; disposable and toxic ones are refused.
            const std::string reason = body["sub_status"].isString() ? body["sub_status"].asString() : "";
            return reason.rfind("role_based", 0) == 0 ? Verdict::Accepted : Verdict::Rejected;
        }
        // "abuse" is a real person who reports spam; "catch-all" cannot be checked further.
        if (status == "valid" || status == "catch-all" || status == "abuse")
            return Verdict::Accepted;
        return Verdict::Unavailable;
    }

    void EmailVerifier::verify(const std::string &email, Callback callback)
    {
        if (configured_key.empty())
        {
            callback(Verdict::Accepted);
            return;
        }
        auto client = drogon::HttpClient::newHttpClient(
            configured_url, trantor::EventLoop::getEventLoopOfCurrentThread());
        auto request = drogon::HttpRequest::newHttpRequest();
        request->setMethod(drogon::Get);
        request->setPath("/v2/validate");
        // Drogon URL-encodes these. Never log this request: it holds the API key.
        request->setParameter("api_key", configured_key);
        request->setParameter("email", email);
        // ZeroBounce accepts an empty IP, so the user's address is not shared.
        request->setParameter("ip_address", "");
        client->sendRequest(
            request,
            [client, callback = std::move(callback)](drogon::ReqResult result,
                                                     const drogon::HttpResponsePtr &response)
            {
                Verdict verdict = Verdict::Unavailable;
                if (result != drogon::ReqResult::Ok || !response)
                    LOG_WARN << "email_check.failed reason=" << drogon::to_string_view(result);
                else if (response->statusCode() != drogon::k200OK)
                    LOG_WARN << "email_check.failed http_status=" << static_cast<int>(response->statusCode());
                else
                {
                    const auto body = response->getJsonObject();
                    if (body)
                        verdict = verdictFor(*body);
                    if (verdict == Verdict::Unavailable)
                        LOG_WARN << "email_check.inconclusive (unknown status, bad API key or no credits)";
                }
                callback(verdict);
            },
            kTimeoutSeconds);
    }

} // namespace moneymate
