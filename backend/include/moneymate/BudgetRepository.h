#pragma once

#include "moneymate/Validation.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace moneymate {

struct BudgetRecord {
    std::int64_t id;
    std::int64_t user_id;
    std::string name;
    std::vector<BudgetCategoryInput> categories;
    std::string frequency;
};

enum class BudgetDeleteResult { Deleted, NotFound, InUse };
enum class BudgetReplaceResult { Replaced, NotFound, CategoryInUse };

class BudgetRepository {
  public:
    BudgetRecord create(std::int64_t user_id, const BudgetInput& input) const;
    std::vector<BudgetRecord> listForUser(std::int64_t user_id,
                                          std::int64_t page,
                                          std::int64_t page_size) const;
    std::optional<BudgetRecord> findForUser(std::int64_t user_id, std::int64_t budget_id) const;
    std::pair<BudgetReplaceResult, std::optional<BudgetRecord>> replace(
        std::int64_t user_id, std::int64_t budget_id, const BudgetInput& input) const;
    BudgetDeleteResult remove(std::int64_t user_id, std::int64_t budget_id) const;
};

}  // namespace moneymate
