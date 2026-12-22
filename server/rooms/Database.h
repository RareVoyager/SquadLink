// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include <memory>
#include <string>
#include <vector>

namespace rooms {
using Params = std::vector<std::string>;
using Rows = std::vector<Params>;
struct Error {
    std::string code;
};

// A request owns one connection. Dropping an uncommitted transaction rolls it back.
class Transaction {
  public:
    virtual ~Transaction() = default;
    virtual Rows run(const std::string& sql, const Params& args = {}) = 0;
    // Serialize changes to the same team, including independent --admin processes.
    virtual Rows lock(const std::string& sql, const Params& args) = 0;
    virtual std::string insertedId() const = 0;
    virtual void commit() = 0;
};
class Database {
  public:
    virtual ~Database() = default;
    virtual std::unique_ptr<Transaction> begin(bool write) const = 0;
};
std::unique_ptr<Database> openDatabase();
std::unique_ptr<Database> openSQLite();
#ifdef SQUADLINK_WITH_MYSQL
std::unique_ptr<Database> openMySQL();
#endif
} // namespace rooms
