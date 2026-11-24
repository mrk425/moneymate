#include "moneymate/BudgetRepository.h"

#include "moneymate/Database.h"
#include "moneymate/BudgetAlertService.h"

#include <drogon/orm/DbClient.h>
#include <drogon/orm/Result.h>

#include <algorithm>

namespace moneymate {
namespace {

std::vector<BudgetCategoryInput> loadCategories(const drogon::orm::DbClientPtr& client,
                                                 std::int64_t budget_id) {
    const auto rows = client->execSqlSync(
        "SELECT category, planned_amount_cents FROM budget_categories "
        "WHERE budget_id = ? ORDER BY category",
        budget_id);
    std::vector<BudgetCategoryInput> categories;
    categories.reserve(rows.size());
    for (const auto& row : rows) {
        categories.push_back({row["category"].as<std::string>(),
                              row["planned_amount_cents"].as<std::int64_t>()});
    }
    return categories;
}

BudgetRecord recordFromRow(const drogon::orm::DbClientPtr& client,
                           const drogon::orm::Row& row) {
    const auto id = row["id"].as<std::int64_t>();
    return {id,
            row["user_id"].as<std::int64_t>(),
            row["name"].as<std::string>(),
            loadCategories(client, id),
            row["frequency"].as<std::string>()};
}

}  // namespace

BudgetRecord BudgetRepository::create(std::int64_t user_id, const BudgetInput& input) const {
    auto transaction = Database::instance().transaction();
    try {
        const auto rows = transaction->execSqlSync(
            "INSERT INTO budgets(user_id, name, frequency) VALUES (?, ?, ?) "
            "RETURNING id, user_id, name, frequency",
            user_id, input.name, input.frequency.value_or("monthly"));
        const auto budget_id = rows[0]["id"].as<std::int64_t>();
        for (const auto& category : input.categories) {
            transaction->execSqlSync(
                "INSERT INTO budget_categories(budget_id, category, planned_amount_cents) "
                "VALUES (?, ?, ?)",
                budget_id, category.category, category.planned_amount_cents);
        }
        for (const auto& category : input.categories) {
            BudgetAlertService().evaluateCurrentPeriod(
                transaction, user_id, budget_id, category.category);
        }
        BudgetAlertService().evaluateOverall(transaction, user_id,
                                             input.frequency.value_or("monthly"));
        return recordFromRow(transaction, rows[0]);
    } catch (...) {
        transaction->rollback();
        throw;
    }
}

std::vector<BudgetRecord> BudgetRepository::listForUser(std::int64_t user_id,
                                                         std::int64_t page,
                                                         std::int64_t page_size) const {
    const auto client = Database::instance().client();
    const auto offset = (page - 1) * page_size;
    const auto rows = client->execSqlSync(
        "SELECT id, user_id, name, frequency FROM budgets WHERE user_id = ? "
        "ORDER BY id DESC LIMIT ? OFFSET ?",
        user_id, page_size, offset);
    std::vector<BudgetRecord> budgets;
    budgets.reserve(rows.size());
    for (const auto& row : rows) {
        budgets.push_back(recordFromRow(client, row));
    }
    return budgets;
}

std::optional<BudgetRecord> BudgetRepository::findForUser(std::int64_t user_id,
                                                           std::int64_t budget_id) const {
    const auto client = Database::instance().client();
    const auto rows = client->execSqlSync(
        "SELECT id, user_id, name, frequency FROM budgets WHERE id = ? AND user_id = ?",
        budget_id, user_id);
    if (rows.empty()) {
        return std::nullopt;
    }
    return recordFromRow(client, rows[0]);
}

std::pair<BudgetReplaceResult, std::optional<BudgetRecord>> BudgetRepository::replace(
    std::int64_t user_id, std::int64_t budget_id, const BudgetInput& input) const {
    auto transaction = Database::instance().transaction();
    try {
        const auto rows = transaction->execSqlSync(
            "SELECT id, user_id, name, frequency FROM budgets WHERE id = ? AND user_id = ?",
            budget_id, user_id);
        if (rows.empty()) {
            transaction->rollback();
            return {BudgetReplaceResult::NotFound, std::nullopt};
        }

        const auto existing = loadCategories(transaction, budget_id);
        for (const auto& old_category : existing) {
            const bool retained = std::any_of(
                input.categories.begin(), input.categories.end(),
                [&](const BudgetCategoryInput& candidate) {
                    return candidate.category == old_category.category;
                });
            if (!retained) {
                const auto used = transaction->execSqlSync(
                    "SELECT 1 FROM user_expenses WHERE user_id = ? AND budget_id = ? "
                    "AND category = ? LIMIT 1",
                    user_id, budget_id, old_category.category);
                if (!used.empty()) {
                    transaction->rollback();
                    return {BudgetReplaceResult::CategoryInUse, std::nullopt};
                }
            }
        }

        const auto old_frequency = rows[0]["frequency"].as<std::string>();
        const auto frequency = input.frequency.value_or(old_frequency);
        transaction->execSqlSync("UPDATE budgets SET name = ?, frequency = ? WHERE id = ?",
                                 input.name, frequency, budget_id);
        for (const auto& category : input.categories) {
            transaction->execSqlSync(
                "INSERT INTO budget_categories(budget_id, category, planned_amount_cents) "
                "VALUES (?, ?, ?) ON CONFLICT(budget_id, category) DO UPDATE SET "
                "planned_amount_cents = excluded.planned_amount_cents",
                budget_id, category.category, category.planned_amount_cents);
        }
        for (const auto& old_category : existing) {
            const bool retained = std::any_of(
                input.categories.begin(), input.categories.end(),
                [&](const BudgetCategoryInput& candidate) {
                    return candidate.category == old_category.category;
                });
            if (!retained) {
                transaction->execSqlSync(
                    "DELETE FROM budget_categories WHERE budget_id = ? AND category = ?",
                    budget_id, old_category.category);
            }
        }

        for (const auto& category : input.categories) {
            BudgetAlertService().evaluateCurrentPeriod(
                transaction, user_id, budget_id, category.category);
        }
        BudgetAlertService().evaluateOverall(transaction, user_id, frequency);
        if (frequency != old_frequency)
            BudgetAlertService().evaluateOverall(transaction, user_id, old_frequency);

        const auto updated = transaction->execSqlSync(
            "SELECT id, user_id, name, frequency FROM budgets WHERE id = ?", budget_id);
        return {BudgetReplaceResult::Replaced, recordFromRow(transaction, updated[0])};
    } catch (...) {
        transaction->rollback();
        throw;
    }
}

BudgetDeleteResult BudgetRepository::remove(std::int64_t user_id,
                                             std::int64_t budget_id) const {
    auto transaction = Database::instance().transaction();
    try {
        const auto found = transaction->execSqlSync(
            "SELECT frequency FROM budgets WHERE id = ? AND user_id = ?", budget_id, user_id);
        if (found.empty()) {
            transaction->rollback();
            return BudgetDeleteResult::NotFound;
        }
        const auto used = transaction->execSqlSync(
            "SELECT 1 FROM user_expenses WHERE user_id = ? AND budget_id = ? LIMIT 1",
            user_id, budget_id);
        if (!used.empty()) {
            transaction->rollback();
            return BudgetDeleteResult::InUse;
        }
        transaction->execSqlSync("DELETE FROM budgets WHERE id = ?", budget_id);
        BudgetAlertService().evaluateOverall(transaction, user_id,
                                             found[0]["frequency"].as<std::string>());
        return BudgetDeleteResult::Deleted;
    } catch (...) {
        transaction->rollback();
        throw;
    }
}

}  // namespace moneymate
