// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include "Database.h"
#include <nlohmann/json.hpp>

namespace rooms {
nlohmann::json execute(const Database& db, const std::string& route, const std::string& body);
} // namespace rooms
