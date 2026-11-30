#pragma once

#include "moneymate/Validation.h"

#include <drogon/orm/DbClient.h>
#include <json/json.h>

#include <cstdint>
#include <string>

namespace moneymate {

// A user's own spending categories ("Manage categories"). Each is stored on entries, recurring
// bills and budget lines as "custom_<id>", so a rename changes only the name shown. Deleting one
// moves everything that used it to "other". See docs/categories-api.md.
class CategoryService {
  public:
    static constexpr int kMaxCategories = 50;

    Json::Value list(std::int64_t user_id) const;
    Json::Value create(std::int64_t user_id, const CategoryInput& input) const;
    Json::Value update(std::int64_t user_id, std::int64_t category_id, const CategoryInput& input) const;
    void remove(std::int64_t user_id, std::int64_t category_id) const;

    // Built-in categories always pass. A custom key passes only if it is one of the user's own;
    // otherwise this throws 400 invalid_category.
    static void requireUsable(const drogon::orm::DbClientPtr& client, std::int64_t user_id,
                              const std::string& category);
    // What to call a category in a message: "Dining", or the custom category's name.
    static std::string label(const drogon::orm::DbClientPtr& client, std::int64_t user_id,
                             const std::string& category);
    // Finds a category by what a person would type: a built-in key or name ("dining", "Dining"),
    // a custom category's name, or its key. Empty when nothing matches.
    static std::string resolve(const drogon::orm::DbClientPtr& client, std::int64_t user_id,
                               const std::string& text);
};

}  // namespace moneymate
