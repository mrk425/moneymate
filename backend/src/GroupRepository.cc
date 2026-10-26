/*
This file implements group persistence using SQLite, including transactional group creation,
creator membership, paginated group queries, member lookup, and member insertion.
*/

#include "moneymate/GroupRepository.h"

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

} // namespace moneymate
