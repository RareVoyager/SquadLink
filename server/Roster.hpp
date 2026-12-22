// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include "Plan.hpp"
#include <cstdint>

namespace squad::roster {
constexpr uint16_t port = 51821;
constexpr uint32_t absent = UINT32_MAX;
constexpr uint32_t never = absent - 1;
using Ages = std::array<uint32_t, 7>;
using Packet = std::array<unsigned char, 40>;

inline bool member(int slot) { return slot >= 11 && slot <= 17; }
inline int sourceSlot(uint32_t host) {
    return host >= 0x0a4d300b && host <= 0x0a4d3011 ? static_cast<int>(host & 255) : 0;
}
inline bool canPing(int self, int target) {
    return member(self) && self != target && (target == 1 || member(target));
}

// Only query "wg show ... allowed-ips" and "latest-handshakes". Join on the
// public key locally; never place keys or Internet endpoints on the wire.
inline std::optional<Ages> snapshot(const std::string& allowed, const std::string& times, int64_t now) {
    if (allowed.size() > 1024 || times.size() > 1024 || now <= 0) return {};
    std::array<std::string, 7> keys;
    std::istringstream routes(allowed), stamps(times);
    std::string line, key, addr, extra;
    while (std::getline(routes, line)) {
        std::istringstream row(line);
        if (!(row >> key >> addr) || row >> extra || !publicKey(key) ||
            std::find(keys.begin(), keys.end(), key) != keys.end()) return {};
        size_t i = 0;
        for (; i < keys.size(); ++i)
            if (addr == "10.77.48." + std::to_string(i + 11) + "/32") break;
        if (i == keys.size() || !keys[i].empty()) return {};
        keys[i] = key;
    }
    if (keys[0].empty()) return {};
    Ages ages;
    ages.fill(absent);
    while (std::getline(stamps, line)) {
        std::istringstream row(line);
        int64_t ts{};
        if (!(row >> key >> ts) || row >> extra || ts < 0 || ts > now + 5) return {};
        const auto it = std::find(keys.begin(), keys.end(), key);
        if (it == keys.end()) return {};
        auto& age = ages[it - keys.begin()];
        if (age != absent) return {};
        age = ts ? static_cast<uint32_t>(std::clamp<int64_t>(now - ts, 0, INT32_MAX)) : never;
    }
    for (size_t i = 0; i < ages.size(); ++i)
        if ((ages[i] == absent) != keys[i].empty()) return {};
    return ages;
}

// Fixed size in both directions: version, request id and seven 32-bit ages.
inline Packet query(uint64_t id) {
    Packet p{'S', 'L', 'Q', 1};
    for (int i = 0; i < 8; ++i) p[4+i] = static_cast<unsigned char>(id >> (56 - 8*i));
    return p;
}
inline std::optional<Packet> answer(Packet p, const Ages& ages, int sender) {
    if (!member(sender) || ages[sender-11] == absent || ages[0] == absent ||
        p[0] != 'S' || p[1] != 'L' || p[2] != 'Q' || p[3] != 1 ||
        std::any_of(p.begin()+12, p.end(), [](unsigned char v) { return v != 0; })) return {};
    p[2] = 'R';
    size_t offset = 12;
    for (uint32_t age : ages)
        for (int shift = 24; shift >= 0; shift -= 8)
            p[offset++] = static_cast<unsigned char>(age >> shift);
    return p;
}
inline std::optional<Ages> decode(const Packet& reply, uint64_t id, int self) {
    auto header = query(id);
    header[2] = 'R';
    if (!member(self) || !std::equal(header.begin(), header.begin()+12, reply.begin())) return {};
    Ages ages{};
    size_t offset = 12;
    for (auto& age : ages) {
        for (int i = 0; i < 4; ++i) age = (age << 8) | reply[offset++];
        if (age > INT32_MAX && age < never) return {};
    }
    if (ages[0] == absent || ages[self-11] == absent) return {};
    return ages;
}
} // namespace squad::roster
