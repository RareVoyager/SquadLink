// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "Access.hpp"
#include <iostream>

using namespace squad::desktop;
int main(int argc, char** argv) try {
    if (sodium_init() < 0 || argc != 2) return 2;
    std::string action = argv[1], device, token;
    if (!std::getline(std::cin, device) || !std::getline(std::cin, token)) return 2;
    if (action == "issue") {
        squad::Plan plan;
        plan.server = token;
        plan.peers[0] = deviceCode(newDevice());
        plan.peers[1] = device;
        Key seed{};
        randombytes_buf(seed.data(), seed.size());
        std::cout << issue(plan, "192.0.2.2", 12, seed) << '\n';
        return 0;
    }
    const auto access = Access::verify(token, device);
    if (action == "invite")
        std::cout << access.fingerprint << '\n';
    else if (action == "routes") {
        Key placeholder{};
        randombytes_buf(placeholder.data(), placeholder.size());
        std::cout << access.configuration(placeholder);
        sodium_memzero(placeholder.data(), placeholder.size());
    } else
        return 2;
    return 0;
} catch (const std::exception&) {
    return 1;
}
