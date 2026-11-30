#pragma once

#include "moneymate/Validation.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace moneymate {

struct PersonalExpenseRecord {
    std::int64_t id;
    std::int64_t user_id;
    std::string title;
    std::string category;
    std::int64_t amount_cents;
    std::string date;
    std::string created_at;
    std::string type;
    std::optional<std::int64_t> budget_id;
    std::optional<std::int64_t> source_settlement_id;
    std::optional<std::int64_t> source_group_expense_id;
    std::optional<std::int64_t> source_recurring_expense_id;
};

struct PersonalExpenseFilter {
    std::optional<std::int64_t> budget_id;
    std::optional<std::string> month;
    std::optional<std::string> category;
    std::optional<std::string> type;    // "expense" or "income"
    std::optional<std::string> source;  // "personal", "recurring", "group_share" or "group_settlement"
    std::optional<std::string> from;    // YYYY-MM-DD, inclusive
    std::optional<std::string> to;      // YYYY-MM-DD, inclusive
};

// Every method is scoped by user_id, so one user's expenses are invisible to everyone else.
class PersonalExpenseRepository {
  public:
    PersonalExpenseRecord create(std::int64_t user_id, const PersonalExpenseInput& input) const;
    // Newest date first; ties broken by newest id.
    std::vector<PersonalExpenseRecord> listForUser(std::int64_t user_id,
                                                   std::int64_t page,
                                                   std::int64_t page_size,
                                                   const PersonalExpenseFilter& filter = {}) const;
    std::optional<PersonalExpenseRecord> findForUser(std::int64_t user_id,
                                                     std::int64_t expense_id) const;
    // Empty when the expense does not exist or belongs to another user.
    std::optional<PersonalExpenseRecord> update(std::int64_t user_id,
                                                std::int64_t expense_id,
                                                const PersonalExpenseInput& input) const;
    std::optional<PersonalExpenseRecord> updateBudgetLink(std::int64_t user_id,
                                                          std::int64_t expense_id,
                                                          const BudgetLinkInput& input) const;
    // False when the expense does not exist or belongs to another user.
    bool remove(std::int64_t user_id, std::int64_t expense_id) const;
};

}  // namespace moneymate
