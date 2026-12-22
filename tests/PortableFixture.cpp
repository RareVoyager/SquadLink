// SPDX-License-Identifier: LicenseRef-MITNC-1.0
// Create fresh synthetic identities in the disposable Linux VM only.
#include "Access.hpp"
#include <fstream>
#include <sys/stat.h>
using namespace squad::desktop;
int main(int argc, char** argv) {
    if (sodium_init() < 0) return 1;
    umask(0077);
    Key seed{};
    randombytes_buf(seed.data(), 32);
    auto host = newDevice(), client = newDevice(), server = newDevice();
    squad::Plan room;
    room.server = deviceCode(server);
    room.peers[0] = deviceCode(host);
    room.peers[1] = argc == 2 ? argv[1] : deviceCode(client);
    auto token = issue(room, "192.0.2.2", 12, seed);
    std::ofstream("/tmp/generated") << token << "\n";
    std::ofstream("/tmp/test-server") << encode(server.data(), 32) << "\n";
    std::ofstream("/tmp/test-peer") << room.peers[1] << "\n";
    std::ofstream("/tmp/test-request", std::ios::binary).write((char*)client.data(), 32) << token << "\n";
    squad::roster::Ages ages;
    ages.fill(squad::roster::absent);
    ages[0] = 9;
    ages[1] = 2;
    std::ofstream("/tmp/test-ages", std::ios::binary).write((char*)ages.data(), sizeof ages);
}
