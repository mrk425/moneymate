/*
This file stores immutable settlement rows and aggregates each group member's paid expenses,
split shares, and settlements so balances can be calculated without touching ledger rows.
*/

#include "moneymate/SettlementRepository.h"

#include "moneymate/Database.h"

namespace moneymate
{

    SettlementRecord SettlementRepository::create(std::int64_t group_id,
                                                  const SettlementCreateInput &input) const
    {
        auto transaction = Database::instance().transaction();
        try
        {
            // Settlements are append-only: only a proof file can be attached later (replaceProofPath).
            const auto rows = transaction->execSqlSync(
                "INSERT INTO settlements(group_id, from_user, to_user, amount_cents, created_at) "
                "VALUES (?, ?, ?, ?, strftime('%Y-%m-%dT%H:%M:%SZ', 'now')) "
                "RETURNING id, group_id, from_user, to_user, amount_cents, created_at",
                group_id, input.from_user_id, input.to_user_id, input.amount_cents);
            const auto &row = rows[0];
            const SettlementRecord settlement{row["id"].as<std::int64_t>(),
                                              row["group_id"].as<std::int64_t>(),
                                              row["from_user"].as<std::int64_t>(),
                                              row["to_user"].as<std::int64_t>(),
                                              row["amount_cents"].as<std::int64_t>(),
                                              row["created_at"].as<std::string>()};
            // Settlements transfer a group debt. The original expense shares are spending.
            return settlement;
        }
        catch (...)
        {
            transaction->rollback();
            throw;
        }
    }

    std::vector<MemberLedgerTotals> SettlementRepository::memberTotals(std::int64_t group_id) const
    {
        // Every sum is scoped to this group so other groups' ledgers never affect the result.
        const auto rows = Database::instance().client()->execSqlSync(
            "SELECT u.id, u.username, u.name, "
            "COALESCE((SELECT SUM(e.amount_cents) FROM expenses e "
            "  WHERE e.group_id = gm.group_id AND e.paid_by = gm.user_id), 0) AS paid_cents, "
            "COALESCE((SELECT SUM(s.share_amount_cents) FROM expense_splits s "
            "  JOIN expenses e ON e.id = s.expense_id "
            "  WHERE e.group_id = gm.group_id AND s.user_id = gm.user_id), 0) AS share_cents, "
            "COALESCE((SELECT SUM(st.amount_cents) FROM settlements st "
            "  WHERE st.group_id = gm.group_id AND st.to_user = gm.user_id), 0) AS received_cents, "
            "COALESCE((SELECT SUM(st.amount_cents) FROM settlements st "
            "  WHERE st.group_id = gm.group_id AND st.from_user = gm.user_id), 0) AS sent_cents "
            "FROM group_members gm "
            "JOIN users u ON u.id = gm.user_id "
            "WHERE gm.group_id = ? "
            "ORDER BY u.id",
            group_id);

        std::vector<MemberLedgerTotals> totals;
        totals.reserve(rows.size());
        for (const auto &row : rows)
        {
            totals.push_back({row["id"].as<std::int64_t>(),
                              row["username"].as<std::string>(),
                              row["name"].as<std::string>(),
                              row["paid_cents"].as<std::int64_t>(),
                              row["share_cents"].as<std::int64_t>(),
                              row["received_cents"].as<std::int64_t>(),
                              row["sent_cents"].as<std::int64_t>()});
        }
        return totals;
    }

    std::vector<SettlementHistoryItem> SettlementRepository::listForGroup(std::int64_t group_id) const
    {
        const auto rows = Database::instance().client()->execSqlSync(
            "SELECT st.id, st.group_id, st.from_user, st.to_user, st.amount_cents, st.created_at, "
            "st.proof_path IS NOT NULL AS has_proof, "
            "f.name AS from_name, f.username AS from_username, t.name AS to_name, t.username AS to_username "
            "FROM settlements st "
            "JOIN users f ON f.id = st.from_user "
            "JOIN users t ON t.id = st.to_user "
            "WHERE st.group_id = ? "
            "ORDER BY st.created_at DESC, st.id DESC",
            group_id);
        std::vector<SettlementHistoryItem> items;
        items.reserve(rows.size());
        for (const auto &row : rows)
        {
            items.push_back({{row["id"].as<std::int64_t>(),
                              row["group_id"].as<std::int64_t>(),
                              row["from_user"].as<std::int64_t>(),
                              row["to_user"].as<std::int64_t>(),
                              row["amount_cents"].as<std::int64_t>(),
                              row["created_at"].as<std::string>()},
                             row["from_name"].as<std::string>(),
                             row["from_username"].as<std::string>(),
                             row["to_name"].as<std::string>(),
                             row["to_username"].as<std::string>(),
                             row["has_proof"].as<std::int64_t>() != 0});
        }
        return items;
    }

    std::optional<SettlementProofRef> SettlementRepository::findProof(std::int64_t group_id,
                                                                      std::int64_t settlement_id) const
    {
        // Scoping by group_id makes a settlement from another group look nonexistent.
        const auto rows = Database::instance().client()->execSqlSync(
            "SELECT from_user, proof_path FROM settlements WHERE id = ? AND group_id = ?",
            settlement_id, group_id);
        if (rows.empty())
            return std::nullopt;
        SettlementProofRef ref{rows[0]["from_user"].as<std::int64_t>(), std::nullopt};
        if (!rows[0]["proof_path"].isNull())
            ref.proof_path = rows[0]["proof_path"].as<std::string>();
        return ref;
    }

    bool SettlementRepository::replaceProofPath(std::int64_t group_id,
                                                std::int64_t settlement_id,
                                                const std::optional<std::string> &expected_path,
                                                const std::string &new_path) const
    {
        // Only the proof column changes; the amount and people stay append-only.
        const auto result = expected_path
                                ? Database::instance().client()->execSqlSync(
                                      "UPDATE settlements SET proof_path = ? "
                                      "WHERE id = ? AND group_id = ? AND proof_path = ?",
                                      new_path, settlement_id, group_id, *expected_path)
                                : Database::instance().client()->execSqlSync(
                                      "UPDATE settlements SET proof_path = ? "
                                      "WHERE id = ? AND group_id = ? AND proof_path IS NULL",
                                      new_path, settlement_id, group_id);
        return result.affectedRows() == 1;
    }

} // namespace moneymate
