// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "Plan.hpp"
#include <fstream>
#include <iostream>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "Usage: squadctl check|list|render room.plan\n"
                     "       squadctl remove room.plan 12..17 > updated.plan\n";
        return 2;
    }
    try {
#ifdef _WIN32
        _setmode(_fileno(stdout), _O_BINARY);
#endif
        const std::string op(argv[1]);
        std::ifstream file(argv[2], std::ios::binary | std::ios::ate);
        if (!file || file.tellg() > 4096) throw std::runtime_error("Invalid file or size");
        file.seekg(0);
        auto plan = squad::Plan::parse(file);
        if (op == "check" && argc == 3)
            std::cout << "OK\n";
        else if (op == "render" && argc == 3)
            std::cout << plan.config();
        else if (op == "list" && argc == 3) {
            for (size_t i = 0; i < plan.peers.size(); ++i)
                if (!plan.peers[i].empty())
                    std::cout << "10.77.48." << i + 11 << "  " << plan.peers[i] << '\n';
        } else if (op == "remove" && argc == 4) {
            unsigned slot = squad::decimal(argv[3], 17).value_or(0);
            if (slot < 12 || plan.peers[slot - 11].empty()) throw std::runtime_error("Invalid guest slot");
            plan.peers[slot - 11].clear();
            std::cout << plan.encode();
        } else
            throw std::runtime_error("Unknown command or arguments");
        return std::cout.flush() ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << "squadctl: " << e.what() << '\n';
        return 1;
    }
}
