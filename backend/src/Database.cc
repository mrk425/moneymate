/*
This file is resopnsible for generating and updating the SQLite database in the following order:
- opens the SQLite database
- applies numbered SQL migrations
- enables foreign keys
- provides a shared database client and transactions
*/

#include "moneymate/Database.h"

#include <sqlite3.h>

#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace moneymate
{
    namespace
    {

        void execute(sqlite3 *db, const std::string &sql)
        {
            char *message = nullptr;
            if (sqlite3_exec(db, sql.c_str(), nullptr, nullptr, &message) != SQLITE_OK)
            {
                const std::string detail = message ? message : sqlite3_errmsg(db);
                sqlite3_free(message);
                throw std::runtime_error("SQLite migration error: " + detail);
            }
        }

        bool hasMigration(sqlite3 *db, int version)
        {
            sqlite3_stmt *statement = nullptr;
            if (sqlite3_prepare_v2(db, "SELECT 1 FROM schema_migrations WHERE version = ?", -1,
                                   &statement, nullptr) != SQLITE_OK)
            {
                throw std::runtime_error(sqlite3_errmsg(db));
            }
            sqlite3_bind_int(statement, 1, version);
            const bool found = sqlite3_step(statement) == SQLITE_ROW;
            sqlite3_finalize(statement);
            return found;
        }

        std::string escapeConnectionValue(const std::string &value)
        {
            std::string escaped = "'";
            for (char character : value)
            {
                if (character == '\\' || character == '\'')
                    escaped += '\\';
                escaped += character;
            }
            return escaped + "'";
        }

        void migrate(const std::filesystem::path &db_path,
                     const std::filesystem::path &migrations_dir)
        {
            if (!std::filesystem::is_directory(migrations_dir))
            {
                throw std::runtime_error("Migration directory is missing: " + migrations_dir.string());
            }
            std::filesystem::create_directories(db_path.parent_path());
            sqlite3 *db = nullptr;
            if (sqlite3_open_v2(db_path.string().c_str(), &db,
                                SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) != SQLITE_OK)
            {
                const std::string detail = db ? sqlite3_errmsg(db) : "could not allocate connection";
                sqlite3_close(db);
                throw std::runtime_error("Could not open SQLite database: " + detail);
            }
            try
            {
                execute(db, "PRAGMA foreign_keys = ON");
                execute(db, "PRAGMA busy_timeout = 5000");
                execute(db, "CREATE TABLE IF NOT EXISTS schema_migrations ("
                            "version INTEGER PRIMARY KEY, applied_at TEXT NOT NULL)");
                // Numbered SQL files are applied once, in filename order.
                std::vector<std::filesystem::path> migrations;
                for (const auto &entry : std::filesystem::directory_iterator(migrations_dir))
                {
                    if (entry.is_regular_file() && entry.path().extension() == ".sql")
                    {
                        migrations.push_back(entry.path());
                    }
                }
                std::sort(migrations.begin(), migrations.end());
                if (migrations.empty())
                    throw std::runtime_error("No SQL migrations were found");
                for (const auto &path : migrations)
                {
                    const auto name = path.filename().string();
                    const auto separator = name.find('_');
                    if (separator == std::string::npos)
                    {
                        throw std::runtime_error("Invalid migration filename: " + name);
                    }
                    const int version = std::stoi(name.substr(0, separator));
                    if (hasMigration(db, version))
                        continue;
                    std::ifstream file(path);
                    if (!file)
                        throw std::runtime_error("Could not read migration: " + name);
                    const std::string sql((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
                    // Schema changes and their version record must succeed or fail together.
                    execute(db, "BEGIN IMMEDIATE");
                    try
                    {
                        execute(db, sql);
                        execute(db, "INSERT INTO schema_migrations(version, applied_at) VALUES (" +
                                        std::to_string(version) + ", strftime('%Y-%m-%dT%H:%M:%SZ', 'now'))");
                        execute(db, "COMMIT");
                    }
                    catch (...)
                    {
                        sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr);
                        throw;
                    }
                }
            }
            catch (...)
            {
                sqlite3_close(db);
                throw;
            }
            sqlite3_close(db);
            // Drogon selects SQLite's multithread mode when its first connection starts.
            // Migration used the C API first, so reset SQLite before Drogon configures it.
            if (sqlite3_shutdown() != SQLITE_OK)
            {
                throw std::runtime_error("Could not reset SQLite after migrations");
            }
        }

    } // namespace

    Database &Database::instance()
    {
        static Database database;
        return database;
    }

    void Database::initialize(const std::filesystem::path &db_path,
                              const std::filesystem::path &migrations_dir)
    {
        migrate(db_path, migrations_dir);
        // One shared Drogon connection serves the small local SQLite database.
        client_ = drogon::orm::DbClient::newSqlite3Client(
            "filename=" + escapeConnectionValue(db_path.string()), 1);
        client();
    }

    drogon::orm::DbClientPtr Database::client()
    {
        if (!client_)
            throw std::runtime_error("Database is not initialized");
        // SQLite foreign-key checks are per connection; verify them for ORM access too.
        client_->execSqlSync("PRAGMA foreign_keys = ON");
        const auto result = client_->execSqlSync("PRAGMA foreign_keys");
        if (result.empty() || result[0][0].as<int>() != 1)
        {
            throw std::runtime_error("SQLite foreign keys are disabled");
        }
        return client_;
    }

    std::shared_ptr<drogon::orm::Transaction> Database::transaction()
    {
        return client()->newTransaction();
    }

} // namespace moneymate
