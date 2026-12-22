// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "Database.h"
#include <cstdlib>

namespace rooms {
std::unique_ptr<Database> openDatabase() {
    const char* driver = std::getenv("SL_DB_DRIVER");
    // Old installations specified only MySQL credentials. Don't silently start an empty SQLite file.
    if (!driver &&
        (std::getenv("SL_DB_USER") || std::getenv("SL_DB_PASSWORD") || std::getenv("SL_DB_NAME")))
        throw Error{"configuration"};
    const std::string name = driver ? driver : "sqlite";
    if (name == "sqlite")
        return openSQLite();
#ifdef SQUADLINK_WITH_MYSQL
    if (name == "mysql")
        return openMySQL();
#endif
    throw Error{"configuration"};
}
} // namespace rooms
