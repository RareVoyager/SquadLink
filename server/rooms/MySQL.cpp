// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "Database.h"
#include <mysql.h>
#include <array>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include <cstdlib>
#include <type_traits>

namespace rooms {
namespace {
inline const char* setting(const char* name) {
    auto value = std::getenv(name);
    if (!value || !*value)
        throw Error{"configuration"};
    return value;
}

// One short transaction per operation. All external data uses bound parameters.
class MySQLTransaction final : public Transaction {
    unsigned long long lastId = 0;
    std::unique_ptr<MYSQL, decltype(&mysql_close)> db{mysql_init(nullptr), mysql_close};
    using Flag = std::remove_pointer_t<decltype(MYSQL_BIND{}.is_null)>;
    using Stmt = std::unique_ptr<MYSQL_STMT, decltype(&mysql_stmt_close)>;

  public:
    MySQLTransaction() {
        unsigned timeout = 5;
        const char* port = std::getenv("SL_DB_PORT");
        if (!db || mysql_options(db.get(), MYSQL_OPT_CONNECT_TIMEOUT, &timeout) ||
            mysql_options(db.get(), MYSQL_OPT_READ_TIMEOUT, &timeout) ||
            mysql_options(db.get(), MYSQL_OPT_WRITE_TIMEOUT, &timeout) ||
            !mysql_real_connect(db.get(), "127.0.0.1", setting("SL_DB_USER"), setting("SL_DB_PASSWORD"),
                                setting("SL_DB_NAME"), port ? std::stoul(port) : 3306, nullptr, 0) ||
            mysql_set_character_set(db.get(), "utf8mb4") || mysql_autocommit(db.get(), false))
            throw Error{"database"};
    }

    Rows run(const std::string& sql, const Params& args) override {
        Stmt s(mysql_stmt_init(db.get()), mysql_stmt_close);
        if (!s || mysql_stmt_prepare(s.get(), sql.data(), static_cast<unsigned long>(sql.size())) ||
            mysql_stmt_param_count(s.get()) != args.size())
            throw Error{"database"};
        std::vector<MYSQL_BIND> input(args.size());
        for (size_t i = 0; i < args.size(); ++i) {
            input[i].buffer_type = MYSQL_TYPE_STRING;
            input[i].buffer = const_cast<char*>(args[i].data());
            input[i].buffer_length = static_cast<unsigned long>(args[i].size());
        }
        if ((!args.empty() && mysql_stmt_bind_param(s.get(), input.data())) || mysql_stmt_execute(s.get()))
            throw Error{mysql_stmt_errno(s.get()) == 1062 ? "conflict" : "database"};
        lastId = mysql_stmt_insert_id(s.get());
        unsigned n = mysql_stmt_field_count(s.get());
        if (!n)
            return {};
        std::vector<MYSQL_BIND> output(n);
        struct Column {
            char data[2048];
            unsigned long length;
            Flag null;
        };
        std::vector<Column> value(n);
        for (unsigned i = 0; i < n; ++i) {
            output[i].buffer_type = MYSQL_TYPE_STRING;
            output[i].buffer = value[i].data;
            output[i].buffer_length = sizeof(value[i].data);
            output[i].length = &value[i].length;
            output[i].is_null = &value[i].null;
        }
        if (mysql_stmt_bind_result(s.get(), output.data()))
            throw Error{"database"};
        Rows rows;
        for (;;) {
            int rc = mysql_stmt_fetch(s.get());
            if (rc == MYSQL_NO_DATA)
                return rows;
            if (rc || rows.size() >= 64)
                throw Error{"database"};
            auto& row = rows.emplace_back();
            for (const auto& col : value)
                row.emplace_back(col.data, col.null ? 0 : col.length);
        }
    }
    Rows lock(const std::string& sql, const Params& args) override {
        return run(sql + " FOR UPDATE", args);
    }
    std::string insertedId() const override { return std::to_string(lastId); }
    void commit() override {
        if (mysql_commit(db.get()))
            throw Error{"database"};
    }
    ~MySQLTransaction() override { mysql_rollback(db.get()); }
};
class MySQLDatabase final : public Database {
  public:
    MySQLDatabase() {
        if (mysql_library_init(0, nullptr, nullptr))
            throw Error{"database"};
    }
    ~MySQLDatabase() override { mysql_library_end(); }
    std::unique_ptr<Transaction> begin(bool) const override { return std::make_unique<MySQLTransaction>(); }
};
} // namespace
std::unique_ptr<Database> openMySQL() {
    auto db = std::make_unique<MySQLDatabase>();
    auto tx = db->begin(false);
    // Fail fast on a missing schema, including the former MySQL-only layout.
    tx->run("SELECT u.recovery_hash,t.join_code,m.slot,r.previous_key FROM sl_users u, "
            "sl_teams t,sl_team_members m,sl_requests r LIMIT 0");
    tx->commit();
    return db;
}
} // namespace rooms
