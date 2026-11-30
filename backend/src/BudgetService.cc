#include "moneymate/BudgetService.h"

#include "moneymate/BudgetRepository.h"
#include "moneymate/CategoryService.h"
#include "moneymate/Database.h"
#include "moneymate/Errors.h"

#include <trantor/utils/Logger.h>

#include <algorithm>

namespace moneymate {
namespace {

Json::Value budgetJson(const BudgetRecord& budget) {
    Json::Value value(Json::objectValue);
    value["id"] = Json::Int64(budget.id);
    value["name"] = budget.name;
    value["frequency"] = budget.frequency;
    value["categories"] = Json::Value(Json::arrayValue);
    for (const auto& category : budget.categories) {
        Json::Value item(Json::objectValue);
        item["category"] = category.category;
        item["planned_amount_cents"] = Json::Int64(category.planned_amount_cents);
        value["categories"].append(item);
    }
    return value;
}

DomainError budgetNotFound() {
    return DomainError(drogon::k404NotFound, "budget_not_found", "Budget not found");
}

}  // namespace

namespace {
void requireUsableCategories(std::int64_t user_id, const BudgetInput& input) {
    for (const auto& line : input.categories)
        CategoryService::requireUsable(Database::instance().client(), user_id, line.category);
}
}  // namespace

Json::Value BudgetService::create(std::int64_t user_id, const BudgetInput& input) const {
    requireUsableCategories(user_id, input);
    const auto created = BudgetRepository().create(user_id, input);
    LOG_INFO << "budget.created user_id=" << user_id << " budget_id=" << created.id;
    return budgetJson(created);
}

Json::Value BudgetService::list(std::int64_t user_id,
                                std::int64_t page,
                                std::int64_t page_size) const {
    Json::Value response(Json::objectValue);
    response["items"] = Json::Value(Json::arrayValue);
    for (const auto& budget : BudgetRepository().listForUser(user_id, page, page_size)) {
        response["items"].append(budgetJson(budget));
    }
    response["page"] = Json::Int64(page);
    response["page_size"] = Json::Int64(page_size);
    return response;
}

Json::Value BudgetService::get(std::int64_t user_id, std::int64_t budget_id) const {
    const auto budget = BudgetRepository().findForUser(user_id, budget_id);
    if (!budget) {
        throw budgetNotFound();
    }
    return budgetJson(*budget);
}

Json::Value BudgetService::replace(std::int64_t user_id,
                                   std::int64_t budget_id,
                                   const BudgetInput& input) const {
    requireUsableCategories(user_id, input);
    const auto [result, budget] = BudgetRepository().replace(user_id, budget_id, input);
    if (result == BudgetReplaceResult::NotFound) {
        throw budgetNotFound();
    }
    if (result == BudgetReplaceResult::CategoryInUse) {
        throw DomainError(drogon::k409Conflict, "budget_category_in_use",
                          "A category linked to an expense cannot be removed");
    }
    LOG_INFO << "budget.updated user_id=" << user_id << " budget_id=" << budget_id;
    return budgetJson(*budget);
}

void BudgetService::remove(std::int64_t user_id, std::int64_t budget_id) const {
    const auto result = BudgetRepository().remove(user_id, budget_id);
    if (result == BudgetDeleteResult::NotFound) {
        throw budgetNotFound();
    }
    if (result == BudgetDeleteResult::InUse) {
        throw DomainError(drogon::k409Conflict, "budget_in_use",
                          "A budget linked to an expense cannot be deleted");
    }
    LOG_INFO << "budget.deleted user_id=" << user_id << " budget_id=" << budget_id;
}

void BudgetService::requireCategory(std::int64_t user_id,
                                    std::int64_t budget_id,
                                    const std::string& category) const {
    const auto budget = BudgetRepository().findForUser(user_id, budget_id);
    if (!budget) {
        throw budgetNotFound();
    }
    const bool found = std::any_of(
        budget->categories.begin(), budget->categories.end(),
        [&](const BudgetCategoryInput& candidate) { return candidate.category == category; });
    if (!found) {
        throw DomainError(drogon::k422UnprocessableEntity, "category_not_in_budget",
                          "The selected category is not in this budget");
    }
}

}  // namespace moneymate
