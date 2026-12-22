// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "Access.hpp"
#include <iostream>
using namespace squad::desktop;

int main() try {
    require(sodium_init() >= 0);
    squad::Plan plan;
    Key seed{};
    randombytes_buf(seed.data(), seed.size());
    plan.server = deviceCode(newDevice());
    plan.targets = {"1.1.1.1"};
    std::array<Key, 7> devices;
    for (size_t i = 0; i < devices.size(); i++) {
        devices[i] = newDevice();
        plan.peers[i] = deviceCode(devices[i]);
    }
    for (int slot = 11; slot <= 17; slot++) {
        const auto token = issue(plan, "192.0.2.2", slot, seed);
        const auto device = plan.peers[slot - 11];
        auto a = Access::verify(token, device);
        require(a.slot == slot && a.server == plan.server && a.port == 51820);
        auto cfg = a.configuration(devices[slot - 11]);
        require(cfg.find("Address = 10.77.48." + std::to_string(slot) + "/32\n") != cfg.npos);
        require(cfg.find("AllowedIPs = 10.77.48.0/24\n") != cfg.npos);
        require(cfg.find("1.1.1.1") == cfg.npos && cfg.find("DNS") == cfg.npos);
        for (auto pair : {std::pair{token, plan.peers[(slot - 10) % 7]}, std::pair{token + "!", device}}) {
            bool rejected = false;
            try {
                Access::verify(pair.first, pair.second);
            } catch (const std::exception&) {
                rejected = true;
            }
            require(rejected);
        }
        // Recompute the transport checksum after changing a signed field.
        auto changed = decode(token.substr(4), url);
        changed[0] = changed[0] == 'A' ? 'B' : 'A';
        std::string payload(changed.begin(), changed.end() - 8);
        auto hash = digest(payload);
        std::copy_n(hash.begin(), 8, changed.end() - 8);
        bool rejected = false;
        try {
            Access::verify("PL1." + encode(changed.data(), changed.size(), url), payload.substr(0, 44));
        } catch (const std::exception&) {
            rejected = true;
        }
        require(rejected);
    }
    std::cout << "7 device-bound invitations and split routes passed\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
