#include "moneymate/UserPreferences.h"

#include <cctype>
#include <sstream>

namespace moneymate {

Json::Value loadPreferences(const drogon::orm::DbClientPtr& client, std::int64_t user_id) {
    const auto rows = client->execSqlSync("SELECT preferences FROM users WHERE id = ?", user_id);
    Json::Value preferences(Json::objectValue);
    if (rows.empty()) return preferences;
    Json::Value parsed;
    Json::CharReaderBuilder builder;
    std::string errors;
    std::istringstream stream(rows[0]["preferences"].as<std::string>());
    if (Json::parseFromStream(builder, stream, &parsed, &errors) && parsed.isObject()) return parsed;
    return preferences;
}

bool preferenceFlag(const Json::Value& preferences, const std::string& key, bool fallback) {
    if (!preferences.isObject() || !preferences.isMember(key) || !preferences[key].isBool())
        return fallback;
    return preferences[key].asBool();
}

int monthStartDay(const Json::Value& preferences) {
    if (!preferences.isObject() || !preferences.isMember("month_start_day")) return 1;
    const auto& value = preferences["month_start_day"];
    if (!value.isInt()) return 1;
    const auto day = value.asInt();
    return day >= 1 && day <= 28 ? day : 1;
}

int monthStartDay(const drogon::orm::DbClientPtr& client, std::int64_t user_id) {
    return monthStartDay(loadPreferences(client, user_id));
}

std::string currencyCode(const Json::Value& preferences) {
    if (!preferences.isObject() || !preferences.isMember("currency") ||
        !preferences["currency"].isString())
        return "USD";
    const auto code = preferences["currency"].asString();
    if (code.size() != 3) return "USD";
    std::string upper;
    for (const char character : code) {
        if (!std::isalpha(static_cast<unsigned char>(character))) return "USD";
        upper += static_cast<char>(std::toupper(static_cast<unsigned char>(character)));
    }
    return upper;
}

std::string formatMoney(std::int64_t cents, const std::string& currency) {
    // Same symbols as the app's Decimal.FormatStyle.Currency in the en_US locale.
    std::string symbol;
    if (currency == "USD") symbol = "$";
    else if (currency == "CAD") symbol = "CA$";
    else if (currency == "EUR") symbol = "€";
    else if (currency == "GBP") symbol = "£";
    else if (currency == "INR") symbol = "₹";
    else symbol = currency + " ";

    const bool negative = cents < 0;
    // Work in unsigned so INT64_MIN does not overflow when negated.
    const auto magnitude = negative ? 0 - static_cast<std::uint64_t>(cents) : static_cast<std::uint64_t>(cents);
    auto whole = std::to_string(magnitude / 100);
    for (auto position = static_cast<std::ptrdiff_t>(whole.size()) - 3; position > 0; position -= 3)
        whole.insert(static_cast<std::size_t>(position), ",");
    const auto fraction = magnitude % 100;
    return std::string(negative ? "-" : "") + symbol + whole + "." + (fraction < 10 ? "0" : "") +
           std::to_string(fraction);
}

}  // namespace moneymate
