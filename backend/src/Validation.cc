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
#include <string_view>
#include <unordered_set>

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

        std::int64_t positiveUserId(const Json::Value &value)
        {
            if ((!value.isInt64() && !value.isUInt64()) ||
                (value.isUInt64() &&
                 value.asUInt64() > static_cast<Json::UInt64>(std::numeric_limits<std::int64_t>::max())) ||
                value.asInt64() <= 0)
            {
                throw DomainError(drogon::k400BadRequest, "invalid_user_id",
                                  "User IDs must be positive integers");
            }
            return value.asInt64();
        }

        std::optional<std::int64_t> optionalBudgetId(const Json::Value &json)
        {
            if (!json.isMember("budget_id") || json["budget_id"].isNull())
                return std::nullopt;
            const auto &value = json["budget_id"];
            if ((!value.isInt64() && !value.isUInt64()) ||
                (value.isUInt64() && value.asUInt64() >
                                         static_cast<Json::UInt64>(std::numeric_limits<std::int64_t>::max())) ||
                value.asInt64() <= 0)
            {
                throw DomainError(drogon::k400BadRequest, "invalid_budget_id",
                                  "budget_id must be a positive integer or null");
            }
            return value.asInt64();
        }

        std::string expenseCategory(const Json::Value &value)
        {
            std::string category;
            if (value.isString())
            {
                category = trim(value.asString());
                std::transform(category.begin(), category.end(), category.begin(),
                               [](unsigned char character)
                               { return static_cast<char>(std::tolower(character)); });
            }
            if (std::find(personalExpenseCategories().begin(), personalExpenseCategories().end(),
                          category) == personalExpenseCategories().end())
            {
                throw DomainError(drogon::k400BadRequest, "invalid_category",
                                  "category must be one of: housing, groceries, dining, transportation, "
                                  "entertainment, shopping, utilities, travel, other");
            }
            return category;
        }

        // A personal spending category: a built-in one, or one of the user's own written
        // "custom_<id>". Whether a custom one belongs to the user is checked by CategoryService.
        std::string personalCategory(const Json::Value &value)
        {
            if (value.isString())
            {
                auto category = trim(value.asString());
                std::transform(category.begin(), category.end(), category.begin(),
                               [](unsigned char character)
                               { return static_cast<char>(std::tolower(character)); });
                if (isCustomCategoryKey(category))
                    return category;
            }
            try
            {
                return expenseCategory(value);
            }
            catch (const DomainError &)
            {
                throw DomainError(drogon::k400BadRequest, "invalid_category",
                                  "category must be one of: housing, groceries, dining, transportation, "
                                  "entertainment, shopping, utilities, travel, other, or one of your own "
                                  "categories");
            }
        }

        // A real calendar date written exactly as YYYY-MM-DD, so dates sort correctly as text.
        std::string calendarDate(const Json::Value &value, const std::string &field)
        {
            const DomainError invalid_date(drogon::k400BadRequest, "invalid_date",
                                           field + " must be a real date written as YYYY-MM-DD");
            if (!value.isString())
                throw invalid_date;
            const auto date = value.asString();
            if (date.size() != 10 || date[4] != '-' || date[7] != '-')
                throw invalid_date;
            for (const auto index : {0, 1, 2, 3, 5, 6, 8, 9})
            {
                if (!std::isdigit(static_cast<unsigned char>(date[index])))
                    throw invalid_date;
            }
            const int year = std::stoi(date.substr(0, 4));
            const int month = std::stoi(date.substr(5, 2));
            const int day = std::stoi(date.substr(8, 2));
            const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
            constexpr int days_in_month[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
            if (year < 1900 || month < 1 || month > 12 || day < 1 ||
                day > days_in_month[month - 1] + (month == 2 && leap ? 1 : 0))
            {
                throw invalid_date;
            }
            return date;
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

    ExpenseCreateInput validateExpenseCreate(const Json::Value &json)
    {
        requireOnlyFields(json, {"title", "description", "amount_cents", "paid_by_user_id", "splits", "category"});
        if (!json.isMember("title") || !json["title"].isString())
        {
            throw DomainError(drogon::k400BadRequest, "invalid_title",
                              "Title is required and must be a string");
        }
        auto title = trim(json["title"].asString());
        if (title.empty() || title.size() > 100)
        {
            throw DomainError(drogon::k400BadRequest, "invalid_title",
                              "Title must be 1 to 100 characters");
        }

        std::string description;
        if (json.isMember("description"))
        {
            if (!json["description"].isString())
            {
                throw DomainError(drogon::k400BadRequest, "invalid_description",
                                  "Description must be a string");
            }
            description = trim(json["description"].asString());
            if (description.size() > 1000)
            {
                throw DomainError(drogon::k400BadRequest, "invalid_description",
                                  "Description must be at most 1000 characters");
            }
        }

        if (!json.isMember("amount_cents"))
        {
            throw DomainError(drogon::k400BadRequest, "invalid_money",
                              "amount_cents must be positive integer cents");
        }
        if (!json.isMember("paid_by_user_id"))
        {
            throw DomainError(drogon::k400BadRequest, "invalid_user_id",
                              "paid_by_user_id is required");
        }
        if (!json.isMember("splits") || !json["splits"].isArray() || json["splits"].empty())
        {
            throw DomainError(drogon::k400BadRequest, "invalid_splits",
                              "splits must be a nonempty array");
        }

        ExpenseCreateInput input{std::move(title), std::move(description),
                                 positiveCents(json["amount_cents"], "amount_cents"),
                                 positiveUserId(json["paid_by_user_id"]), {}};
        if (json.isMember("category"))
            input.category = expenseCategory(json["category"]);
        std::unordered_set<std::int64_t> participants;
        std::int64_t split_total = 0;
        for (const auto &split : json["splits"])
        {
            requireOnlyFields(split, {"user_id", "share_amount_cents"});
            if (!split.isMember("user_id"))
            {
                throw DomainError(drogon::k400BadRequest, "invalid_user_id",
                                  "Each split requires a user_id");
            }
            if (!split.isMember("share_amount_cents"))
            {
                throw DomainError(drogon::k400BadRequest, "invalid_money",
                                  "share_amount_cents must be positive integer cents");
            }
            const auto user_id = positiveUserId(split["user_id"]);
            const auto share = positiveCents(split["share_amount_cents"], "share_amount_cents");
            if (!participants.insert(user_id).second)
            {
                throw DomainError(drogon::k422UnprocessableEntity, "duplicate_split_participant",
                                  "Each split participant must appear only once");
            }
            if (split_total > std::numeric_limits<std::int64_t>::max() - share)
            {
                throw DomainError(drogon::k422UnprocessableEntity, "split_total_overflow",
                                  "The split total exceeds the supported range");
            }
            split_total += share;
            input.splits.push_back({user_id, share});
        }
        if (split_total != input.amount_cents)
        {
            throw DomainError(drogon::k422UnprocessableEntity, "split_total_mismatch",
                              "Split amounts must add up exactly to amount_cents");
        }
        return input;
    }

    SettlementCreateInput validateSettlementCreate(const Json::Value &json)
    {
        requireOnlyFields(json, {"from_user_id", "to_user_id", "amount_cents", "category", "budget_id"});
        if (!json.isMember("from_user_id") || !json.isMember("to_user_id"))
        {
            throw DomainError(drogon::k400BadRequest, "invalid_user_id",
                              "from_user_id and to_user_id are required");
        }
        if (!json.isMember("amount_cents"))
        {
            throw DomainError(drogon::k400BadRequest, "invalid_money",
                              "amount_cents must be positive integer cents");
        }

        const auto category = json.isMember("category") ? expenseCategory(json["category"]) : "other";
        SettlementCreateInput input{positiveUserId(json["from_user_id"]),
                                    positiveUserId(json["to_user_id"]),
                                    positiveCents(json["amount_cents"], "amount_cents"),
                                    category,
                                    optionalBudgetId(json)};
        if (input.from_user_id == input.to_user_id)
        {
            throw DomainError(drogon::k422UnprocessableEntity, "self_settlement",
                              "A settlement must be between two different users");
        }
        return input;
    }

    const std::vector<std::string> &personalExpenseCategories()
    {
        static const std::vector<std::string> categories{
            "housing", "groceries", "dining", "transportation", "entertainment",
            "shopping", "utilities", "travel", "other"};
        return categories;
    }

    const std::vector<std::string> &personalIncomeCategories()
    {
        static const std::vector<std::string> categories{"income", "other"};
        return categories;
    }

    bool isCustomCategoryKey(const std::string &category)
    {
        constexpr std::string_view prefix = "custom_";
        if (category.size() <= prefix.size() || category.size() > prefix.size() + 18 ||
            category.compare(0, prefix.size(), prefix) != 0 || category[prefix.size()] == '0')
            return false;
        return std::all_of(category.begin() + static_cast<std::ptrdiff_t>(prefix.size()), category.end(),
                           [](unsigned char character)
                           { return std::isdigit(character) != 0; });
    }

    const std::vector<std::string> &categoryIcons()
    {
        // SF Symbols the app offers when making a category.
        static const std::vector<std::string> icons{
            "tag.fill", "cart.fill", "cup.and.saucer.fill", "gift.fill", "heart.fill", "pawprint.fill",
            "book.fill", "graduationcap.fill", "dumbbell.fill", "cross.case.fill", "tshirt.fill",
            "gamecontroller.fill", "music.note", "wrench.and.screwdriver.fill", "creditcard.fill",
            "phone.fill", "wifi", "bus.fill", "fuelpump.fill", "film.fill"};
        return icons;
    }

    const std::vector<std::string> &categoryColors()
    {
        static const std::vector<std::string> colors{"red", "orange", "yellow", "green", "teal",
                                                     "blue", "purple", "pink", "gray"};
        return colors;
    }

    CategoryInput validateCategory(const Json::Value &json)
    {
        requireOnlyFields(json, {"name", "icon", "color"});
        if (!json.isMember("name") || !json["name"].isString())
            throw DomainError(drogon::k400BadRequest, "invalid_name", "name is required and must be a string");
        auto name = trim(json["name"].asString());
        // Count characters, not bytes, so "Café" is 4 long.
        const auto characters = std::count_if(name.begin(), name.end(), [](unsigned char character)
                                              { return (character & 0xC0) != 0x80; });
        if (characters < 1 || characters > 30)
            throw DomainError(drogon::k400BadRequest, "invalid_name", "name must be 1 to 30 characters");
        if (std::any_of(name.begin(), name.end(), [](unsigned char character)
                        { return character < 0x20 || character == 0x7F; }))
            throw DomainError(drogon::k400BadRequest, "invalid_name", "name cannot contain control characters");

        auto pick = [&](const char *field, const std::vector<std::string> &allowed, const std::string &fallback)
        {
            if (!json.isMember(field))
                return fallback;
            if (!json[field].isString() ||
                std::find(allowed.begin(), allowed.end(), json[field].asString()) == allowed.end())
                throw DomainError(drogon::k400BadRequest, std::string("invalid_") + field,
                                  std::string(field) + " is not one of the supported choices");
            return json[field].asString();
        };
        return {std::move(name), pick("icon", categoryIcons(), "tag.fill"), pick("color", categoryColors(), "purple")};
    }

    BudgetInput validateBudget(const Json::Value &json)
    {
        requireOnlyFields(json, {"name", "categories", "frequency"});
        if (!json.isMember("name") || !json["name"].isString())
        {
            throw DomainError(drogon::k400BadRequest, "invalid_name",
                              "Name is required and must be a string");
        }
        if (!json.isMember("categories") || !json["categories"].isArray() ||
            json["categories"].empty())
        {
            throw DomainError(drogon::k400BadRequest, "invalid_categories",
                              "categories must be a nonempty array");
        }

        BudgetInput input{validateName(json["name"].asString()), {}};
        if (json.isMember("frequency"))
        {
            if (!json["frequency"].isString() ||
                (json["frequency"].asString() != "weekly" &&
                 json["frequency"].asString() != "monthly"))
            {
                throw DomainError(drogon::k400BadRequest, "invalid_frequency",
                                  "frequency must be weekly or monthly");
            }
            input.frequency = json["frequency"].asString();
        }
        std::unordered_set<std::string> seen;
        bool has_other = false;
        for (const auto &item : json["categories"])
        {
            requireOnlyFields(item, {"category", "planned_amount_cents"});
            if (!item.isMember("category") || !item["category"].isString())
            {
                throw DomainError(drogon::k400BadRequest, "invalid_category",
                                  "Each budget category requires a category string");
            }
            auto category = trim(item["category"].asString());
            std::transform(category.begin(), category.end(), category.begin(),
                           [](unsigned char character)
                           { return static_cast<char>(std::tolower(character)); });
            if (!isCustomCategoryKey(category) &&
                std::find(personalExpenseCategories().begin(), personalExpenseCategories().end(),
                          category) == personalExpenseCategories().end())
            {
                throw DomainError(drogon::k400BadRequest, "invalid_category",
                                  "Budget categories must match a supported expense category");
            }
            if (!seen.insert(category).second)
            {
                throw DomainError(drogon::k400BadRequest, "duplicate_category",
                                  "Each budget category may appear only once");
            }
            if (!item.isMember("planned_amount_cents"))
            {
                throw DomainError(drogon::k400BadRequest, "invalid_money",
                                  "planned_amount_cents must be positive integer cents");
            }
            has_other = has_other || category == "other";
            input.categories.push_back(
                {std::move(category), positiveCents(item["planned_amount_cents"],
                                                    "planned_amount_cents")});
        }
        if (!has_other)
        {
            throw DomainError(drogon::k422UnprocessableEntity, "missing_other_category",
                              "Every budget must include an other category");
        }
        return input;
    }

    const std::vector<std::string> &recurringFrequencies()
    {
        static const std::vector<std::string> frequencies{"weekly", "biweekly", "monthly", "yearly"};
        return frequencies;
    }

    RecurringExpenseInput validateRecurringExpense(const Json::Value &json)
    {
        requireOnlyFields(json, {"title", "category", "amount_cents", "frequency", "start_date"});
        if (!json.isMember("title") || !json["title"].isString())
        {
            throw DomainError(drogon::k400BadRequest, "invalid_title",
                              "Title is required and must be a string");
        }
        auto title = trim(json["title"].asString());
        if (title.empty() || title.size() > 100)
        {
            throw DomainError(drogon::k400BadRequest, "invalid_title",
                              "Title must be 1 to 100 characters");
        }

        auto category = personalCategory(json["category"]);

        if (!json.isMember("amount_cents"))
        {
            throw DomainError(drogon::k400BadRequest, "invalid_money",
                              "amount_cents must be positive integer cents");
        }
        const auto amount_cents = positiveCents(json["amount_cents"], "amount_cents");

        const auto &frequencies = recurringFrequencies();
        if (!json["frequency"].isString() ||
            std::find(frequencies.begin(), frequencies.end(), json["frequency"].asString()) == frequencies.end())
        {
            throw DomainError(drogon::k400BadRequest, "invalid_frequency",
                              "frequency must be one of: weekly, biweekly, monthly, yearly");
        }

        return {std::move(title), std::move(category), amount_cents, json["frequency"].asString(),
                calendarDate(json["start_date"], "start_date")};
    }

    SavingsGoalInput validateSavingsGoal(const Json::Value &json)
    {
        requireOnlyFields(json, {"name", "target_amount_cents", "target_date"});
        if (!json.isMember("name") || !json["name"].isString())
        {
            throw DomainError(drogon::k400BadRequest, "invalid_name",
                              "Name is required and must be a string");
        }
        auto name = validateName(json["name"].asString());
        if (!json.isMember("target_amount_cents"))
        {
            throw DomainError(drogon::k400BadRequest, "invalid_money",
                              "target_amount_cents must be positive integer cents");
        }
        const auto target_amount_cents = positiveCents(json["target_amount_cents"], "target_amount_cents");
        return {std::move(name), target_amount_cents, calendarDate(json["target_date"], "target_date")};
    }

    GoalContributionInput validateGoalContribution(const Json::Value &json)
    {
        requireOnlyFields(json, {"amount_cents", "date", "note"});
        if (!json.isMember("amount_cents"))
        {
            throw DomainError(drogon::k400BadRequest, "invalid_money",
                              "amount_cents must be positive integer cents");
        }
        const auto amount_cents = positiveCents(json["amount_cents"], "amount_cents");
        auto date = calendarDate(json["date"], "date");

        std::optional<std::string> note;
        if (json.isMember("note") && !json["note"].isNull())
        {
            if (!json["note"].isString())
                throw DomainError(drogon::k400BadRequest, "invalid_note", "note must be a string");
            auto trimmed = trim(json["note"].asString());
            if (trimmed.size() > 200)
                throw DomainError(drogon::k400BadRequest, "invalid_note", "note must be at most 200 characters");
            if (!trimmed.empty())
                note = std::move(trimmed);
        }
        return {amount_cents, std::move(date), std::move(note)};
    }

    PersonalExpenseInput validatePersonalExpense(const Json::Value &json)
    {
        requireOnlyFields(json, {"title", "category", "amount_cents", "date", "type", "budget_id"});
        std::string type = "expense";
        if (json.isMember("type"))
        {
            if (!json["type"].isString() ||
                (json["type"].asString() != "expense" && json["type"].asString() != "income"))
            {
                throw DomainError(drogon::k400BadRequest, "invalid_type",
                                  "type must be \"expense\" or \"income\"");
            }
            type = json["type"].asString();
        }

        if (!json.isMember("title") || !json["title"].isString())
        {
            throw DomainError(drogon::k400BadRequest, "invalid_title",
                              "Title is required and must be a string");
        }
        auto title = trim(json["title"].asString());
        if (title.empty() || title.size() > 100)
        {
            throw DomainError(drogon::k400BadRequest, "invalid_title",
                              "Title must be 1 to 100 characters");
        }

        std::string category;
        const bool is_income = type == "income";
        if (is_income)
        {
            if (json.isMember("category") && json["category"].isString())
            {
                category = trim(json["category"].asString());
                std::transform(category.begin(), category.end(), category.begin(),
                               [](unsigned char c)
                               { return static_cast<char>(std::tolower(c)); });
            }
            if (std::find(personalIncomeCategories().begin(), personalIncomeCategories().end(), category) ==
                personalIncomeCategories().end())
            {
                throw DomainError(drogon::k400BadRequest, "invalid_category",
                                  "category for income must be one of: income, other");
            }
        }
        else
            category = personalCategory(json["category"]);

        if (!json.isMember("amount_cents"))
        {
            throw DomainError(drogon::k400BadRequest, "invalid_money",
                              "amount_cents must be positive integer cents");
        }
        const auto amount_cents = positiveCents(json["amount_cents"], "amount_cents");

        // A real calendar date written exactly as YYYY-MM-DD, so dates sort correctly as text.
        const DomainError invalid_date(drogon::k400BadRequest, "invalid_date",
                                       "date must be a real date written as YYYY-MM-DD");
        if (!json.isMember("date") || !json["date"].isString())
            throw invalid_date;
        const auto date = json["date"].asString();
        if (date.size() != 10 || date[4] != '-' || date[7] != '-')
            throw invalid_date;
        for (const auto index : {0, 1, 2, 3, 5, 6, 8, 9})
        {
            if (!std::isdigit(static_cast<unsigned char>(date[index])))
                throw invalid_date;
        }
        const int year = std::stoi(date.substr(0, 4));
        const int month = std::stoi(date.substr(5, 2));
        const int day = std::stoi(date.substr(8, 2));
        const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
        constexpr int days_in_month[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        if (year < 1900 || month < 1 || month > 12 || day < 1 ||
            day > days_in_month[month - 1] + (month == 2 && leap ? 1 : 0))
        {
            throw invalid_date;
        }

        const auto budget_id = optionalBudgetId(json);
        if (is_income && budget_id)
        {
            throw DomainError(drogon::k422UnprocessableEntity, "income_cannot_be_budgeted",
                              "Income entries cannot be linked to a budget");
        }
        return {std::move(title), std::move(category), amount_cents, date, std::move(type), budget_id};
    }

    BudgetLinkInput validateBudgetLink(const Json::Value &json)
    {
        requireOnlyFields(json, {"category", "budget_id"});
        if (!json.isMember("category"))
        {
            throw DomainError(drogon::k400BadRequest, "invalid_category",
                              "category is required");
        }
        return {personalCategory(json["category"]), optionalBudgetId(json)};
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

    std::string validateCalendarDate(const std::string &text, const std::string &field)
    {
        return calendarDate(Json::Value(text), field);
    }

} // namespace moneymate
