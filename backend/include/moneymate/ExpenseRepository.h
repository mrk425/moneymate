#pragma once

#include "moneymate/Validation.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace moneymate {

struct ExpenseSplitRecord {
    std::int64_t user_id;
    std::int64_t share_amount_cents;
};

struct ExpenseRecord {
    std::int64_t id;
    std::int64_t group_id;
    std::string title;
    std::string description;
    std::int64_t amount_cents;
    std::int64_t paid_by_user_id;
    std::string created_at;
    std::vector<ExpenseSplitRecord> splits;
    std::string category;
};

class ExpenseRepository {
  public:
    ExpenseRecord create(std::int64_t group_id, const ExpenseCreateInput& input) const;
    // Empty when the expense does not exist in this group.
    std::optional<std::int64_t> findPayer(std::int64_t group_id, std::int64_t expense_id) const;
    // True when someone in the expense's splits is no longer a member of the group.
    bool hasFormerMember(std::int64_t group_id, std::int64_t expense_id) const;
    // Replaces title, description, amount, and splits in one transaction; the receipt and
    // created_at are kept. Empty when no expense in this group has the input's payer.
    std::optional<ExpenseRecord> update(std::int64_t group_id,
                                        std::int64_t expense_id,
                                        const ExpenseCreateInput& input) const;
    std::vector<ExpenseRecord> listForGroup(std::int64_t group_id,
                                            std::int64_t page,
                                            std::int64_t page_size) const;

    // Empty when the expense does not exist in this group; otherwise its stored receipt path.
    std::optional<std::optional<std::string>> findReceiptPath(std::int64_t group_id,
                                                               std::int64_t expense_id) const;
    // Sets receipt_path only if it still equals expected_path; false means it changed meanwhile.
    bool replaceReceiptPath(std::int64_t group_id,
                            std::int64_t expense_id,
                            const std::optional<std::string>& expected_path,
                            const std::string& new_path) const;
};

}  // namespace moneymate
