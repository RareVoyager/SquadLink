// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "Database.h"
#include "SQLiteSchema.h"
#include <cstdlib>
#include <sqlite3.h>

namespace rooms {
namespace {
class SQLiteTransaction final : public Transaction {
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db{nullptr, sqlite3_close};

    void exec(const char* sql) {
        if (sqlite3_exec(db.get(), sql, nullptr, nullptr, nullptr) != SQLITE_OK)
            throw Error{"database"};
    }

  public:
    SQLiteTransaction(const std::string& path, bool write, bool initialize = false) {
        sqlite3* handle = nullptr;
        const int flags = SQLITE_OPEN_READWRITE | (initialize ? SQLITE_OPEN_CREATE : 0);
        const int rc = sqlite3_open_v2(path.c_str(), &handle, flags, nullptr);
        db.reset(handle);
        if (rc != SQLITE_OK || sqlite3_busy_timeout(handle, 5000) != SQLITE_OK)
            throw Error{"database"};
        exec("PRAGMA foreign_keys=ON");
        exec(write ? "BEGIN IMMEDIATE" : "BEGIN");
        if (initialize) {
            auto version = run("PRAGMA user_version", {}).at(0).at(0);
            if (version == "0" &&
                run("SELECT name FROM sqlite_master WHERE type='table' LIMIT 1", {}).empty())
                exec(sqliteSchema);
            else if (version != "1")
                throw Error{"schema"};
        }
    }
    Rows run(const std::string& sql, const Params& args) override {
        sqlite3_stmt* raw = nullptr;
        int rc = sqlite3_prepare_v2(db.get(), sql.c_str(), -1, &raw, nullptr);
        std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> stmt(raw, sqlite3_finalize);
        if (rc != SQLITE_OK || !raw || sqlite3_bind_parameter_count(raw) != int(args.size()))
            throw Error{"database"};
        for (size_t i = 0; i < args.size(); ++i)
            if (sqlite3_bind_text(raw, int(i + 1), args[i].data(), int(args[i].size()), SQLITE_TRANSIENT) !=
                SQLITE_OK)
                throw Error{"database"};
        Rows rows;
        while ((rc = sqlite3_step(raw)) == SQLITE_ROW) {
            if (rows.size() >= 64)
                throw Error{"database"};
            auto& row = rows.emplace_back();
            for (int i = 0; i < sqlite3_column_count(raw); ++i) {
                auto value = reinterpret_cast<const char*>(sqlite3_column_text(raw, i));
                row.emplace_back(value ? value : "", sqlite3_column_bytes(raw, i));
            }
        }
        if (rc != SQLITE_DONE)
            throw Error{rc == SQLITE_CONSTRAINT ? "conflict" : "database"};
        return rows;
    }
    Rows lock(const std::string& sql, const Params& args) override {
        // BEGIN IMMEDIATE already owns the database write lock.
        return run(sql, args);
    }
    std::string insertedId() const override { return std::to_string(sqlite3_last_insert_rowid(db.get())); }
    void commit() override { exec("COMMIT"); }
    // sqlite3_close rolls back outstanding work.
};

class SQLiteDatabase final : public Database {
    std::string path;

  public:
    SQLiteDatabase() {
        const char* file = std::getenv("SL_SQLITE_PATH");
        path = file ? file : "squadlink.db";
        if (path.empty() || path == ":memory:" || path.starts_with("file:"))
            throw Error{"configuration"};
        SQLiteTransaction init(path, true, true);
        init.run("SELECT u.recovery_hash,t.join_code,m.slot,r.previous_key,l.action FROM sl_users u, "
                 "sl_teams t,sl_team_members m,sl_requests r,sl_logs l LIMIT 0",
                 {});
        init.commit();
    }
    std::unique_ptr<Transaction> begin(bool write) const override {
        return std::make_unique<SQLiteTransaction>(path, write);
    }
};
} // namespace
std::unique_ptr<Database> openSQLite() {
    return std::make_unique<SQLiteDatabase>();
}
} // namespace rooms
