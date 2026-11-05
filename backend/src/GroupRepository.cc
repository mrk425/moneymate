/*
This file implements group persistence using SQLite, including transactional group creation,
creator membership, paginated group queries, member lookup, and member insertion.
*/

#include "moneymate/GroupRepository.h"

#include "moneymate/BalanceService.h"
#include "moneymate/Database.h"

#include <drogon/orm/Result.h>

namespace moneymate
{
    namespace
    {
        GroupRecord groupFromRow(const drogon::orm::Row &row)
        {
            return {row["id"].as<std::int64_t>(),
                    row["name"].as<std::string>(),
                    row["created_by"].as<std::int64_t>(),
                    row["created_at"].as<std::string>()};
        }

        GroupMemberRecord memberFromRow(const drogon::orm::Row &row)
        {
            return {row["id"].as<std::int64_t>(),
                    row["username"].as<std::string>(),
                    row["name"].as<std::string>(),
                    row["email"].as<std::string>()};
        }
    } // namespace

    GroupRecord GroupRepository::create(const std::string &name, std::int64_t creator_user_id) const
    {
        auto transaction = Database::instance().transaction();
        try
        {
            const auto rows = transaction->execSqlSync(
                "INSERT INTO groups(name, created_by, created_at) "
                "VALUES (?, ?, strftime('%Y-%m-%dT%H:%M:%SZ', 'now')) "
                "RETURNING id, name, created_by, created_at",
                name, creator_user_id);
            const auto group = groupFromRow(rows[0]);
            transaction->execSqlSync(
                "INSERT INTO group_members(group_id, user_id) VALUES (?, ?)",
                group.id, creator_user_id);
            return group;
        }
        catch (...)
        {
            transaction->rollback();
            throw;
        }
    }

    std::vector<GroupRecord> GroupRepository::listForUser(std::int64_t user_id,
                                                          std::int64_t page,
                                                          std::int64_t page_size) const
    {
        const auto offset = (page - 1) * page_size;
        const auto rows = Database::instance().client()->execSqlSync(
            "SELECT g.id, g.name, g.created_by, g.created_at "
            "FROM groups g "
            "JOIN group_members gm ON gm.group_id = g.id "
            "WHERE gm.user_id = ? "
            "ORDER BY g.created_at DESC, g.id DESC "
            "LIMIT ? OFFSET ?",
            user_id, page_size, offset);
        std::vector<GroupRecord> groups;
        groups.reserve(rows.size());
        for (const auto &row : rows)
            groups.push_back(groupFromRow(row));
        return groups;
    }

    std::optional<GroupRecord> GroupRepository::findById(std::int64_t group_id) const
    {
        const auto rows = Database::instance().client()->execSqlSync(
            "SELECT id, name, created_by, created_at FROM groups WHERE id = ?", group_id);
        if (rows.empty())
            return std::nullopt;
        return groupFromRow(rows[0]);
    }

    std::vector<GroupMemberRecord> GroupRepository::listMembers(std::int64_t group_id) const
    {
        const auto rows = Database::instance().client()->execSqlSync(
            "SELECT u.id, u.username, u.name, u.email "
            "FROM group_members gm "
            "JOIN users u ON u.id = gm.user_id "
            "JOIN groups g ON g.id = gm.group_id "
            "WHERE gm.group_id = ? "
            "ORDER BY CASE WHEN u.id = g.created_by THEN 0 ELSE 1 END, lower(u.name), u.id",
            group_id);
        std::vector<GroupMemberRecord> members;
        members.reserve(rows.size());
        for (const auto &row : rows)
            members.push_back(memberFromRow(row));
        return members;
    }

    bool GroupRepository::hasMember(std::int64_t group_id, std::int64_t user_id) const
    {
        const auto rows = Database::instance().client()->execSqlSync(
            "SELECT 1 FROM group_members WHERE group_id = ? AND user_id = ?", group_id, user_id);
        return !rows.empty();
    }

    void GroupRepository::addMember(std::int64_t group_id, std::int64_t user_id) const
    {
        Database::instance().client()->execSqlSync(
            "INSERT INTO group_members(group_id, user_id) VALUES (?, ?)", group_id, user_id);
    }

    std::optional<GroupRecord> GroupRepository::rename(std::int64_t group_id, const std::string &name) const
    {
        const auto rows = Database::instance().client()->execSqlSync(
            "UPDATE groups SET name = ? WHERE id = ? RETURNING id, name, created_by, created_at",
            name, group_id);
        if (rows.empty())
            return std::nullopt;
        return groupFromRow(rows[0]);
    }

    LeaveResult GroupRepository::leave(std::int64_t group_id, std::int64_t user_id) const
    {
        auto transaction = Database::instance().transaction();
        try
        {
            // rowid follows insertion order, so this lists members from earliest to latest joined.
            const auto members = transaction->execSqlSync(
                "SELECT user_id FROM group_members WHERE group_id = ? ORDER BY rowid", group_id);
            std::optional<std::int64_t> next_owner;
            bool is_member = false;
            for (const auto &row : members)
            {
                const auto member_id = row["user_id"].as<std::int64_t>();
                if (member_id == user_id)
                    is_member = true;
                else if (!next_owner)
                    next_owner = member_id;
            }
            if (!is_member)
                return {LeaveOutcome::NotMember, std::nullopt};
            if (!next_owner)
                return {LeaveOutcome::LastMember, std::nullopt};

            // Same sums as the balances route. Balances only count current members, so leaving
            // with a non-zero balance would make the group's balances stop summing to zero.
            const auto sums = transaction->execSqlSync(
                "SELECT "
                "COALESCE((SELECT SUM(amount_cents) FROM expenses "
                "  WHERE group_id = ? AND paid_by = ?), 0) AS paid_cents, "
                "COALESCE((SELECT SUM(s.share_amount_cents) FROM expense_splits s "
                "  JOIN expenses e ON e.id = s.expense_id "
                "  WHERE e.group_id = ? AND s.user_id = ?), 0) AS share_cents, "
                "COALESCE((SELECT SUM(amount_cents) FROM settlements "
                "  WHERE group_id = ? AND to_user = ?), 0) AS received_cents, "
                "COALESCE((SELECT SUM(amount_cents) FROM settlements "
                "  WHERE group_id = ? AND from_user = ?), 0) AS sent_cents",
                group_id, user_id, group_id, user_id, group_id, user_id, group_id, user_id);
            const MemberLedgerTotals totals{user_id, "", "",
                                            sums[0]["paid_cents"].as<std::int64_t>(),
                                            sums[0]["share_cents"].as<std::int64_t>(),
                                            sums[0]["received_cents"].as<std::int64_t>(),
                                            sums[0]["sent_cents"].as<std::int64_t>()};
            if (netBalanceCents(totals) != 0)
                return {LeaveOutcome::BalanceNotSettled, std::nullopt};

            transaction->execSqlSync(
                "DELETE FROM group_members WHERE group_id = ? AND user_id = ?", group_id, user_id);
            const auto handed_over = transaction->execSqlSync(
                "UPDATE groups SET created_by = ? WHERE id = ? AND created_by = ? RETURNING id",
                *next_owner, group_id, user_id);
            if (handed_over.empty())
                return {LeaveOutcome::Left, std::nullopt};
            return {LeaveOutcome::Left, next_owner};
        }
        catch (...)
        {
            transaction->rollback();
            throw;
        }
    }

} // namespace moneymate
