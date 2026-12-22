// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include "Plan.hpp"

namespace squad::sync {
inline std::string request(const Plan& expected, const Plan& desired) {
    return "SYNC/1 APPLY\n" + expected.encode() + "--\n" + desired.encode();
}

inline std::string readRequest(const Plan& known) {
    return "SYNC/1 READ\n" + known.encode();
}

inline bool sameRoom(const Plan& a, const Plan& b) {
    return a.peers[0] == b.peers[0] && a.server == b.server && a.port == b.port && a.targets.empty() &&
           b.targets.empty();
}

inline Plan parse(std::string_view encoded) {
    std::istringstream in{std::string(encoded)};
    auto plan = Plan::parse(in);
    if (plan.encode() != encoded) throw std::invalid_argument("Non-canonical plan");
    return plan;
}

template <class Apply> std::string transact(std::string_view input, Plan current, Apply apply) {
    try {
        constexpr std::string_view prefix = "SYNC/1 APPLY\n";
        constexpr std::string_view read = "SYNC/1 READ\n";
        if (input.size() > 2048) return "ERR INVALID\n";
        if (input.starts_with(read)) {
            const auto known = parse(input.substr(read.size()));
            if (!sameRoom(known, current)) return "ERR IDENTITY\n";
            return "OK\n" + current.encode();
        }
        if (!input.starts_with(prefix)) return "ERR INVALID\n";
        input.remove_prefix(prefix.size());
        const auto sep = input.find("--\n");
        if (sep == input.npos) return "ERR INVALID\n";
        const auto before = parse(input.substr(0, sep));
        const auto next = parse(input.substr(sep + 3));
        if (!sameRoom(current, before) || !sameRoom(current, next)) return "ERR IDENTITY\n";
        // Lost acknowledgements are safe to retry. Other stale snapshots cannot overwrite the live roster.
        if (current.encode() == next.encode()) return "OK\n" + current.encode();
        if (before.encode() != current.encode()) return "ERR CONFLICT\n";
        if (!apply(next)) return apply(current) ? "ERR RESTORED\n" : "ERR RECOVERY\n";
        return "OK\n" + next.encode();
    } catch (const std::invalid_argument&) {
        return "ERR INVALID\n";
    }
}
} // namespace squad::sync
