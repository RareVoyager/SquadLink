// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include <array>
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// Shared between the Windows room editor and the standalone C++20 administrator tool.
// This format contains public keys only. Never pass free-form text to wg-quick hooks.
namespace squad {
using IPv4 = std::array<unsigned char, 4>;

inline std::optional<unsigned> decimal(std::string_view s, unsigned limit) {
    unsigned n{};
    if (s.empty() || (s.size() > 1 && s.front() == '0')) return {};
    auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), n);
    if (ec != std::errc{} || end != s.data() + s.size() || n > limit) return {};
    return n;
}

inline std::optional<IPv4> ipv4(std::string_view s) {
    IPv4 result{};
    for (int i = 0; i < 4; ++i) {
        auto split = s.find('.');
        if ((split == s.npos) != (i == 3)) return {};
        const auto octet = decimal(s.substr(0, split), 255);
        if (!octet) return {};
        result[i] = static_cast<unsigned char>(*octet);
        if (i < 3) s.remove_prefix(split + 1);
    }
    return result;
}

inline bool relayAddress(std::string_view addr) {
    auto ip = ipv4(addr);
    if (!ip) return false;
    const auto [a, b, c, d] = *ip;
    return a && a < 224 && a != 10 && a != 127 && !(a == 100 && b >= 64 && b <= 127) &&
           !(a == 169 && b == 254) && !(a == 172 && b >= 16 && b <= 31) &&
           !(a == 192 && (b == 168 || (b == 0 && (c == 0 || c == 2)) || (b == 88 && c == 99))) &&
           !(a == 198 && (b == 18 || b == 19 || (b == 51 && c == 100))) &&
           !(a == 203 && b == 0 && c == 113);
}

inline bool publicKey(std::string_view key) {
    constexpr std::string_view alphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    return key.size() == 44 && key.back() == '=' &&
           key.substr(0, 43).find_first_not_of(alphabet) == key.npos && alphabet.find(key[42]) % 4 == 0 &&
           key.substr(0, 43) != std::string(43, 'A');
}

struct Plan {
    std::string server;
    unsigned port = 51820;
    std::array<std::string, 7> peers{}; // slots 11 (owner) through 17
    std::vector<std::string> targets;

    void validate() const {
        if (!publicKey(server) || port == 0 || port > 65535 || peers.front().empty())
            throw std::invalid_argument("Invalid server, port or owner");
        for (auto& key : peers) {
            if (key.empty()) continue;
            if (!publicKey(key) || key == server || std::count(peers.begin(), peers.end(), key) != 1)
                throw std::invalid_argument("Invalid or duplicate peer");
        }
        if (targets.size() > 4) throw std::invalid_argument("Too many relay addresses");
        for (auto& target : targets)
            if (!relayAddress(target) || std::count(targets.begin(), targets.end(), target) != 1)
                throw std::invalid_argument("Invalid or duplicate relay address");
    }

    std::string encode() const {
        validate();
        std::ostringstream out;
        out << "SQUADLINK/1 " << server << ' ' << port << '\n';
        for (size_t i = 0; i < peers.size(); ++i)
            if (!peers[i].empty()) out << "peer " << i + 11 << ' ' << peers[i] << '\n';
        for (auto& target : targets)
            out << "relay " << target << '\n';
        return out.str();
    }

    static Plan parse(std::istream& input) {
        Plan plan;
        std::string op, value;
        if (!(input >> op >> plan.server >> value) || op != "SQUADLINK/1")
            throw std::invalid_argument("Invalid plan header");
        plan.port = decimal(value, 65535).value_or(0);
        while (input >> op) {
            if (!(input >> value)) throw std::invalid_argument("Incomplete entry");
            if (op == "peer") {
                unsigned slot = decimal(value, 17).value_or(0);
                if (slot < 11 || !plan.peers[slot - 11].empty() || !(input >> plan.peers[slot - 11]))
                    throw std::invalid_argument("Invalid member slot");
            } else if (op == "relay" && plan.targets.size() < 4) {
                plan.targets.push_back(value);
            } else
                throw std::invalid_argument("Invalid plan entry");
        }
        if (input.bad()) throw std::invalid_argument("Cannot read plan");
        plan.validate();
        return plan;
    }

    std::string config() const {
        validate();
        std::ostringstream out;
        out << "# Managed by SquadLink. Keep the private key on the server.\n"
               "[Interface]\nAddress = 10.77.48.1/24\nMTU = 1380\nListenPort = "
            << port << "\nPreUp = test \"$(wg pubkey < /etc/wireguard/squadlink.key)\" = '" << server
            << "'\nPreUp = test \"$(cat /proc/sys/net/ipv4/ip_forward)\" = 1\n"
               "PreUp = command -v iptables >/dev/null\n";

        // Restrict forwarding to this interface. Insert deny rules first, exceptions above.
        std::vector<std::string> rules{"INPUT -i %i -j DROP",
                                       "INPUT -i %i -p icmp --icmp-type echo-request -j ACCEPT",
                                       "FORWARD -i %i -j DROP", "FORWARD -o %i -j DROP",
                                       "FORWARD -i %i -o %i -s 10.77.48.0/24 -d 10.77.48.0/24 -j ACCEPT"};
        for (auto& target : targets) {
            rules.push_back("FORWARD -i %i -s 10.77.48.0/24 -d " + target + "/32 -j ACCEPT");
            rules.push_back("FORWARD -o %i -d 10.77.48.0/24 -s " + target +
                            "/32 -m conntrack --ctstate ESTABLISHED,RELATED -j ACCEPT");
            rules.push_back("POSTROUTING -s 10.77.48.0/24 -d " + target + "/32 -j MASQUERADE");
        }
        auto rule = [&](const std::string& r, bool add) {
            out << (add ? "PostUp" : "PostDown") << " = iptables -w 5 "
                << (r.starts_with("POSTROUTING") ? "-t nat " : "") << (add ? "-I " : "-D ") << r
                << (add ? "" : " || echo 'Check remaining SquadLink rules' >&2") << '\n';
        };
        for (auto& r : rules) {
            // Keep the same selector on removal, even if the machine hosts other services.
            r.insert(r.find(" -j "), " -m comment --comment squadlink-%i");
            rule(r, true);
        }
        // Leave the key unset until every forwarding restriction succeeded.
        out << "PostUp = wg set %i private-key /etc/wireguard/squadlink.key\n";
        for (auto it = rules.rbegin(); it != rules.rend(); ++it)
            rule(*it, false);
        for (size_t i = 0; i < peers.size(); ++i) {
            if (peers[i].empty()) continue;
            out << "\n[Peer]\nPublicKey = " << peers[i] << "\nAllowedIPs = 10.77.48." << i + 11 << "/32\n";
        }
        return out.str();
    }
};
} // namespace squad
