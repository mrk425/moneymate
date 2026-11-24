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
            // Settlements are append-only: there is deliberately no update or delete path.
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

} // namespace moneymate
