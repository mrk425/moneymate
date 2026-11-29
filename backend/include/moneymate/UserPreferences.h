#pragma once

#include <drogon/orm/DbClient.h>
#include <json/json.h>

#include <cstdint>
#include <string>

namespace moneymate {

// The app's settings live in users.preferences, a free-form JSON object that new accounts start
// as {}. These helpers read it the same way the app does: a missing or wrongly typed value falls
// back to its default instead of failing.

// {} when the user does not exist or the stored value is not a JSON object.
Json::Value loadPreferences(const drogon::orm::DbClientPtr& client, std::int64_t user_id);

// A boolean setting such as "weekly_summary"; `fallback` when it is missing or not a boolean.
bool preferenceFlag(const Json::Value& preferences, const std::string& key, bool fallback);

// "Budget month starts on": a day from 1 to 28, otherwise 1 (the calendar month).
int monthStartDay(const Json::Value& preferences);
int monthStartDay(const drogon::orm::DbClientPtr& client, std::int64_t user_id);

// Three-letter ISO code such as "CAD"; "USD" when missing or malformed.
std::string currencyCode(const Json::Value& preferences);

// Money for messages, matching what the app shows: "$1,234.56", "CA$12.00", "€3.50", "-$4.00".
// Codes without a known symbol show as "CHF 12.00".
std::string formatMoney(std::int64_t cents, const std::string& currency);

}  // namespace moneymate
