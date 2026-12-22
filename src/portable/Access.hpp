// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include "Roster.hpp"
#include <sodium.h>
#include <iomanip>
#include <string_view>

namespace squad::desktop {
using Bytes = std::vector<unsigned char>;
using Key = std::array<unsigned char, 32>;
inline const unsigned char* dataOf(std::string_view value) {
    return reinterpret_cast<const unsigned char*>(value.data());
}
inline void require(bool ok, const char* reason = "邀请无效，请核对房主、设备码和完整的 PL1. 内容。") {
    if (!ok) throw std::runtime_error(reason);
}
inline std::string encode(const unsigned char* bytes, size_t count,
                          int variant = sodium_base64_VARIANT_ORIGINAL) {
    std::string out(sodium_base64_encoded_len(count, variant), '\0');
    sodium_bin2base64(out.data(), out.size(), bytes, count, variant);
    out.pop_back();
    return out;
}
inline Bytes decode(std::string_view text, int variant = sodium_base64_VARIANT_ORIGINAL) {
    require(!text.empty() && text.size() <= 2048);
    Bytes bytes(text.size());
    size_t n = 0;
    require(!sodium_base642bin(bytes.data(), bytes.size(), text.data(), text.size(), nullptr, &n, nullptr,
                               variant));
    bytes.resize(n);
    require(encode(bytes.data(), n, variant) == text);
    return bytes;
}
inline Key digest(std::string_view text) {
    Key sum{};
    crypto_hash_sha256(sum.data(), dataOf(text), text.size());
    return sum;
}
inline std::vector<std::string> split(std::string_view text, char sep) {
    std::vector<std::string> parts;
    for (;;) {
        const auto pos = text.find(sep);
        parts.emplace_back(text.substr(0, pos));
        if (pos == text.npos) return parts;
        text.remove_prefix(pos + 1);
    }
}
inline bool endpointOK(const std::string& value) {
    const auto a = ipv4(value);
    return a && (*a)[0] && (*a)[0] < 224 && (*a)[0] != 127 && !value.starts_with("10.77.48.") &&
           !value.starts_with("169.254.");
}
inline std::string deviceCode(const Key& key) {
    Key pub{};
    require(crypto_scalarmult_curve25519_base(pub.data(), key.data()) == 0, "设备身份不可用。");
    return encode(pub.data(), pub.size());
}
inline std::string address(int slot) {
    return "10.77.48." + std::to_string(slot);
}
inline constexpr auto url = sodium_base64_VARIANT_URLSAFE_NO_PADDING;
inline Key newDevice() {
    Key key{};
    randombytes_buf(key.data(), key.size());
    key[0] &= 248;
    key[31] = (key[31] & 127) | 64;
    return key;
}
inline std::string issue(const Plan& plan, const std::string& endpoint, int slot, const Key& seed) {
    plan.validate();
    require(endpointOK(endpoint) && roster::member(slot) && !plan.peers[slot - 11].empty() &&
            std::find(plan.targets.begin(), plan.targets.end(), endpoint) == plan.targets.end());
    std::string prefix = plan.peers[slot - 11] + "|" + plan.server + "|" + endpoint + "|" +
                         std::to_string(plan.port) + "|" + std::to_string(slot) + "|11|";
    std::string routes;
    for (auto& t : plan.targets)
        routes += (routes.empty() ? "" : ",") + t;
    auto msg = "SquadLink/1|" + prefix + routes;
    Key id{};
    unsigned char secret[crypto_sign_SECRETKEYBYTES]{}, sig[crypto_sign_BYTES]{};
    bool ok = !crypto_sign_seed_keypair(id.data(), secret, seed.data()) &&
              !crypto_sign_detached(sig, nullptr, dataOf(msg), msg.size(), secret);
    sodium_memzero(secret, sizeof secret);
    require(ok, "生成邀请失败。");
    auto payload = prefix + encode(id.data(), id.size()) + "|" + encode(sig, sizeof sig) + "|" + routes;
    auto hash = digest(payload);
    payload.append(reinterpret_cast<const char*>(hash.data()), 8);
    return "PL1." + encode(dataOf(payload), payload.size(), url);
}
struct Access {
    std::string endpoint, server, fingerprint;
    unsigned port{};
    int slot{};
    std::vector<std::string> targets;
    // The portable clients always opt out of Internet relaying. No DNS or shell hooks.
    std::string configuration(const Key& key, bool full = true) const {
        require(endpointOK(endpoint) && publicKey(server) && port > 0 && port <= 65535 &&
                roster::member(slot));
        std::string value = "[Interface]\n";
        if (full) value += "Address = " + address(slot) + "/32\nMTU = 1380\n";
        auto secret = encode(key.data(), key.size());
        value.reserve(340);
        value += "PrivateKey = ";
        value += secret;
        sodium_memzero(secret.data(), secret.size());
        value += "\n\n[Peer]\nPublicKey = " + server + "\nEndpoint = " + endpoint + ":" +
                 std::to_string(port) + "\nAllowedIPs = 10.77.48.0/24\nPersistentKeepalive = 25\n";
        return value;
    }
    static Access verify(const std::string& token, const std::string& device) {
        require(token.starts_with("PL1.") && token.size() <= 2048);
        const auto blob = decode(std::string_view(token).substr(4), url);
        require(blob.size() >= 100);
        std::string_view raw(reinterpret_cast<const char*>(blob.data()), blob.size() - 8);
        require(sodium_memcmp(digest(raw).data(), blob.data() + raw.size(), 8) == 0);
        const auto f = split(raw, '|');
        require(f.size() == 9 && f[5] == "11");
        require(device == f[0] && publicKey(device), "邀请与本机不匹配，请把这台设备的设备码发给房主。");
        auto pub = decode(f[6]), sig = decode(f[7]);
        require(pub.size() == 32 && sig.size() == 64);
        const auto msg =
            "SquadLink/1|" + f[0] + "|" + f[1] + "|" + f[2] + "|" + f[3] + "|" + f[4] + "|11|" + f[8];
        require(!crypto_sign_verify_detached(sig.data(), dataOf(msg), msg.size(), pub.data()),
                "邀请的房主签名无效。");
        const auto number = static_cast<int>(decimal(f[4], 17).value_or(0));
        require(roster::member(number) && endpointOK(f[2]));
        Plan plan;
        plan.peers[0] = device;
        plan.port = decimal(f[3], 65535).value_or(0);
        plan.server = f[1];
        if (!f[8].empty()) plan.targets = split(f[8], ',');
        plan.validate();
        require(std::find(plan.targets.begin(), plan.targets.end(), f[2]) == plan.targets.end());
        auto hash = digest({reinterpret_cast<const char*>(pub.data()), pub.size()});
        std::ostringstream info;
        info << std::hex << std::uppercase << std::setfill('0');
        for (int i = 0; i < 16; ++i)
            info << (i ? ":" : "") << std::setw(2) << int(hash[i]);
        return {f[2], plan.server, info.str(), plan.port, number, plan.targets};
    }
};
} // namespace squad::desktop
