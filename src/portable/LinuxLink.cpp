// SPDX-License-Identifier: LicenseRef-MITNC-1.0
// Linux-only pkexec entry. No file paths, commands or hooks are accepted from the caller.
#include "Access.hpp"
#include "Process.hpp"
#include <net/if.h>
#include <ctime>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>

using namespace squad::desktop;
namespace {
constexpr auto gameNic = "slgame0";
constexpr auto ip = "/sbin/ip";
constexpr auto wg = "/usr/bin/wg";
volatile sig_atomic_t stopping = 0;
void stop(int) {
    stopping = 1;
}

struct Link {
    unsigned index = 0;
    bool same() const { return index && if_nametoindex(gameNic) == index; }
    ~Link() {
        if (!same()) return;
        try {
            if (run({ip, "link", "del", "dev", gameNic, "type", "wireguard"}).status && same())
                run({ip, "link", "del", "dev", gameNic});
        } catch (...) {
        }
    }
    void up(const Access& access, const Key& key) {
        auto prior = run({ip, "-4", "route", "show", "table", "all", "root", "10.77.48.0/24"});
        require(!prior.status && prior.text.empty() && !if_nametoindex(gameNic), "CONFLICT");
        require(!run({ip, "link", "add", "dev", gameNic, "type", "wireguard"}).status, "DRIVER");
        index = if_nametoindex(gameNic);
        require(same(), "DRIVER");
        auto config = access.configuration(key, false);
        // wg gets the key via an anonymous pipe. Never create a wg-quick script.
        const int configured = run({wg, "setconf", gameNic, "/dev/stdin"}, config).status;
        sodium_memzero(config.data(), config.size());
        require(!configured && same(), "CONFIG");
        require(!run({ip, "-4", "address", "add", address(access.slot) + "/32", "dev", gameNic}).status &&
                    same() && !run({ip, "link", "set", "dev", gameNic, "mtu", "1380", "up"}).status &&
                    same() && !run({ip, "-4", "route", "add", "10.77.48.0/24", "dev", gameNic}).status,
                "ROUTE");
    }
};

std::string receive() {
    std::string request;
    for (;;) {
        pollfd p{0, POLLIN, 0};
        require(!stopping && poll(&p, 1, 5000) > 0, "CANCEL");
        char buf[2100];
        auto n = read(0, buf, sizeof buf);
        require(n > 0 && request.size() + n < 2100, "CANCEL");
        request.append(buf, static_cast<size_t>(n));
        sodium_memzero(buf, sizeof buf);
        if (request.size() > 32 && request.back() == '\n') return request;
    }
}
} // namespace
int main(int argc, char**) try {
    if (argc != 1 || geteuid() != 0 || sodium_init() < 0) return 2;
    clearenv();
    setenv("PATH", "/usr/sbin:/usr/bin:/sbin:/bin", 1);
    setenv("LC_ALL", "C", 1);
    umask(0077);
    if (chdir("/") || prctl(PR_SET_DUMPABLE, 0)) return 2;
    rlimit limit{0, 0};
    setrlimit(RLIMIT_CORE, &limit);
    signal(SIGPIPE, SIG_IGN);
    struct sigaction sa{};
    sa.sa_handler = stop;
    sigemptyset(&sa.sa_mask);
    for (int sig : {SIGTERM, SIGINT, SIGHUP})
        sigaction(sig, &sa, nullptr);
    auto request = receive();
    Key key{};
    std::copy_n(dataOf(request), key.size(), key.begin());
    auto access = Access::verify(request.substr(32, request.size() - 33), deviceCode(key));
    sodium_memzero(request.data(), request.size());
    Link link;
    link.up(access, key);
    sodium_memzero(key.data(), key.size());
    bool connected = false;
    for (int tick = 0; !stopping && link.same(); ++tick) {
        pollfd p{0, POLLIN, 0};
        if (poll(&p, 1, connected ? 1000 : 400) != 0) break;
        if (connected) continue;
        const auto reply = run({wg, "show", gameNic, "latest-handshakes"});
        std::istringstream status(reply.text);
        std::string pub;
        long long stamp = 0;
        if (!reply.status && status >> pub >> stamp && pub == access.server && stamp > 0 &&
            std::abs(static_cast<long long>(std::time(nullptr)) - stamp) < 180) {
            sendAll(1, "READY\n");
            connected = true;
        } else if (tick >= 74) {
            sendAll(1, "TIMEOUT\n");
            return 1;
        }
    }
    return 0;
} catch (const std::exception& e) {
    std::string_view error = e.what();
    if (error != "CONFLICT" && error != "DRIVER" && error != "CONFIG" && error != "ROUTE") error = "REJECT";
    try {
        sendAll(1, std::string(error) + "\n");
    } catch (...) {
    }
    return 1;
}
