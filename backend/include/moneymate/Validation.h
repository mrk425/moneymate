#pragma once

#include <json/json.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace moneymate {

struct RegistrationInput {
    std::string name;
    std::string email;
    std::string password;
    std::optional<std::string> username;
};

struct ProfileInput {
    bool has_name = false;
    std::string name;
    bool has_username = false;
    std::string username;
    bool has_preferences = false;
    Json::Value preferences;
};

struct GroupCreateInput {
    std::string name;
};

struct MemberLookupInput {
    std::optional<std::string> email;
    std::optional<std::string> username;
};

struct ExpenseSplitInput {
    std::int64_t user_id;
    std::int64_t share_amount_cents;
};

struct ExpenseCreateInput {
    std::string title;
    std::string description;
    std::int64_t amount_cents;
    std::int64_t paid_by_user_id;
    std::vector<ExpenseSplitInput> splits;
    std::optional<std::string> category;
};

struct PersonalExpenseInput {
    std::string title;
    std::string category;  // personalExpenseCategories(), a custom key, or personalIncomeCategories()
    std::int64_t amount_cents;
    std::string date;      // YYYY-MM-DD
    std::string type = "expense";  // "expense" or "income"
    std::optional<std::int64_t> budget_id;
};

struct RecurringExpenseInput {
    std::string title;
    std::string category;   // one of personalExpenseCategories() or a custom key
    std::int64_t amount_cents;
    std::string frequency;  // one of recurringFrequencies()
    std::string start_date; // YYYY-MM-DD, the first due date
};

struct SavingsGoalInput {
    std::string name;
    std::int64_t target_amount_cents;
    std::string target_date;  // YYYY-MM-DD
};

struct GoalContributionInput {
    std::int64_t amount_cents;
    std::string date;                 // YYYY-MM-DD
    std::optional<std::string> note;  // trimmed; empty means no note
};

struct BudgetLinkInput {
    std::string category;
    std::optional<std::int64_t> budget_id;
};

struct BudgetCategoryInput {
    std::string category;
    std::int64_t planned_amount_cents;
};

struct BudgetInput {
    std::string name;
    std::vector<BudgetCategoryInput> categories;
    std::optional<std::string> frequency;
};

struct CategoryInput {
    std::string name;   // trimmed, 1 to 30 characters
    std::string icon;   // one of categoryIcons()
    std::string color;  // one of categoryColors()
};

struct SettlementCreateInput {
    std::int64_t from_user_id;
    std::int64_t to_user_id;
    std::int64_t amount_cents;
    std::string category = "other";
    std::optional<std::int64_t> budget_id;
};

RegistrationInput validateRegistration(const Json::Value& json);
ProfileInput validateProfile(const Json::Value& json);
GroupCreateInput validateGroupCreate(const Json::Value& json);
MemberLookupInput validateMemberLookup(const Json::Value& json);
ExpenseCreateInput validateExpenseCreate(const Json::Value& json);
SettlementCreateInput validateSettlementCreate(const Json::Value& json);
// Used for both creating and editing; an edit replaces every field.
PersonalExpenseInput validatePersonalExpense(const Json::Value& json);
RecurringExpenseInput validateRecurringExpense(const Json::Value& json);
const std::vector<std::string>& recurringFrequencies();
// Checks the fields only; whether a new goal's date is in the past is checked by SavingsGoalService.
SavingsGoalInput validateSavingsGoal(const Json::Value& json);
// Checks the fields only; whether the date is in the future is checked by GoalContributionService.
GoalContributionInput validateGoalContribution(const Json::Value& json);
BudgetLinkInput validateBudgetLink(const Json::Value& json);
BudgetInput validateBudget(const Json::Value& json);
// Matches the iOS app's spending categories (TransactionCategory without income).
const std::vector<std::string>& personalExpenseCategories();
const std::vector<std::string>& personalIncomeCategories();
// A user's own category is stored as "custom_<id>" (see CategoryService).
bool isCustomCategoryKey(const std::string& category);
const std::vector<std::string>& categoryIcons();
const std::vector<std::string>& categoryColors();
CategoryInput validateCategory(const Json::Value& json);
std::string validateEmail(const std::string& email);
std::string validateName(const std::string& name);
std::string validateUsername(const std::string& username, bool allow_generated = false);
std::int64_t positiveCents(const Json::Value& value, const std::string& field);
// Throws DomainError 400 invalid_date unless text is a real date written as YYYY-MM-DD.
std::string validateCalendarDate(const std::string& text, const std::string& field);

}  // namespace moneymate
