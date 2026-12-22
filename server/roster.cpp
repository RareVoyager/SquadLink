// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "Roster.hpp"
#include <arpa/inet.h>
#include <net/if.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <array>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <cerrno>

namespace {
using namespace squad::roster;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

// Commands are constants. No request or peer-controlled data enters the command line.
std::string readTable(const char* cmd) {
    FILE* f = popen(cmd, "r");
    if (!f) return {};
    std::array<char, 1025> buf{};
    const auto n = fread(buf.data(), 1, buf.size(), f);
    const bool ok = feof(f) && !ferror(f);
    if (pclose(f) || !ok || n == buf.size()) return {};
    return {buf.data(), n};
}

int publish() {
    for (;;) {
        const auto allowed = readTable("/opt/squadlink/bin/wg show squadlink allowed-ips");
        const auto times = readTable("/opt/squadlink/bin/wg show squadlink latest-handshakes");
        auto ages = snapshot(allowed, times, std::time(nullptr));
        if (!ages) {
            ages.emplace();
            ages->fill(absent);
        }
        if (write(STDOUT_FILENO, ages->data(), sizeof(Ages)) != sizeof(Ages)) return 1;
        sleep(5);
    }
}

int serve() {
    if (geteuid() == 0 || !if_nametoindex("squadlink")) return 1;
    const int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return 1;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (inet_pton(AF_INET, "10.77.48.1", &addr.sin_addr) != 1 ||
        bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) return 1;

    pollfd channels[] = {{STDIN_FILENO, POLLIN, 0}, {fd, POLLIN, 0}};
    Ages ages{};
    ages.fill(absent);
    Clock::time_point last{}, next[7]{};
    for (;;) {
        const int ready = poll(channels, 2, 16000);
        if (ready < 0 && errno == EINTR) continue;
        if (ready <= 0 || (channels[0].revents & (POLLHUP | POLLERR | POLLNVAL)) ||
            (channels[1].revents & (POLLHUP | POLLNVAL))) return 1;
        if (channels[0].revents & POLLIN) {
            if (read(STDIN_FILENO, ages.data(), sizeof(ages)) != sizeof(ages)) return 1;
            last = Clock::now();
        }
        if (channels[1].revents & POLLERR) {
            int err{};
            socklen_t len = sizeof(err);
            getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len);
        }
        if (!(channels[1].revents & POLLIN)) continue;
        Packet request{};
        sockaddr_in peer{};
        socklen_t len = sizeof(peer);
        const auto n = recvfrom(fd, request.data(), request.size(), MSG_TRUNC | MSG_DONTWAIT,
                                reinterpret_cast<sockaddr*>(&peer), &len);
        if (n != static_cast<ssize_t>(request.size())) continue;
        const int slot = sourceSlot(ntohl(peer.sin_addr.s_addr));
        const auto now = Clock::now();
        if (!slot || now < next[slot-11] || now - last > 12s) continue;
        const auto response = answer(request, ages, slot);
        if (!response) continue;
        next[slot-11] = now + 250ms;
        sendto(fd, response->data(), response->size(), MSG_DONTWAIT,
               reinterpret_cast<sockaddr*>(&peer), len);
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "serve") return serve();
    if (argc == 2 && std::string_view(argv[1]) == "publish") return publish();
    std::fputs("Usage: squadlink-roster publish | squadlink-roster serve\n", stderr);
    return 2;
}
