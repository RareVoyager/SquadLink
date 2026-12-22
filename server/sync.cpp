// SPDX-License-Identifier: LicenseRef-MITNC-1.0
// One request per authenticated SSH session. No listener and no user-supplied command or path.
#include "RosterSync.hpp"
#include "../src/portable/Process.hpp"
#include <sys/file.h>
#include <sys/stat.h>
#include <cstdlib>
#include <cstdio>
#include <iostream>

namespace {
using squad::Plan;
using squad::desktop::closeFd;
using squad::desktop::run;
constexpr auto planFile = "squadlink.plan";
constexpr auto wg = "/opt/squadlink/bin/wg";
constexpr auto manage = "/opt/squadlink/bin/manage";
constexpr auto service = "squadlink-wg.service";
constexpr auto systemctl = "/usr/bin/systemctl";

std::string readLimited(int fd) {
    char data[2049];
    size_t used = 0;
    for (;;) {
        auto n = read(fd, data + used, sizeof(data) - used);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) throw std::runtime_error("read");
        if (!n) return {data, used};
        used += size_t(n);
        if (used == sizeof(data)) throw std::invalid_argument("oversize");
    }
}

bool writeAtomic(int dir, const char* path, const std::string& text) {
    char tmp[] = ".sync.XXXXXXXX";
    int fd = mkstemp(tmp);
    if (fd < 0) return false;
    bool ok = false;
    try {
        squad::desktop::sendAll(fd, text);
        ok = fsync(fd) == 0;
    } catch (...) {
    }
    closeFd(fd);
    if (!ok || rename(tmp, path) != 0) {
        unlink(tmp);
        return false;
    }
    return fsync(dir) == 0;
}

bool liveMatches(const Plan& plan) {
    auto key = run({wg, "show", "squadlink", "public-key"});
    auto port = run({wg, "show", "squadlink", "listen-port"});
    auto routes = run({wg, "show", "squadlink", "allowed-ips"});
    if (key.status || port.status || routes.status || key.text != plan.server + "\n" ||
        port.text != std::to_string(plan.port) + "\n")
        return false;
    std::istringstream input(routes.text);
    std::string line;
    auto missing = plan.peers;
    while (std::getline(input, line)) {
        std::istringstream row(line);
        std::string pub, route, extra;
        if (!(row >> pub >> route) || row >> extra) return false;
        auto it = std::find(missing.begin(), missing.end(), pub);
        if (it == missing.end() ||
            route != "10.77.48." + std::to_string(11 + (it - missing.begin())) + "/32")
            return false;
        it->clear();
    }
    return std::all_of(missing.begin(), missing.end(), [](const auto& key) { return key.empty(); });
}

std::string process(const std::string& request) {
    if (geteuid() != 0 || chdir("/etc/wireguard")) return "ERR STATE\n";
    // Same lock as the existing administrator's manual update script.
    int dir = open(".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dir < 0 || flock(dir, LOCK_EX | LOCK_NB)) return "ERR BUSY\n";
    if (run({systemctl, "is-active", "--quiet", service}).status || run({manage, "check"}).status)
        return "ERR STATE\n";
    int fd = open(planFile, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    struct stat st{};
    if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid || (st.st_mode & 0777) != 0600)
        return "ERR STATE\n";
    const auto original = readLimited(fd);
    closeFd(fd);
    const auto current = squad::sync::parse(original);
    if (!current.targets.empty() || current.port != 51820 || !liveMatches(current)) return "ERR STATE\n";
    bool backedUp = false;
    return squad::sync::transact(request, current, [&](const Plan& next) {
        if (!backedUp) {
            if (!writeAtomic(dir, "squadlink.plan.previous", original)) throw std::runtime_error("backup");
            backedUp = true;
        }
        try {
            return writeAtomic(dir, planFile, next.encode()) && !run({manage, "check"}).status &&
                   !run({systemctl, "reload", service}, {}, 15000).status && liveMatches(next);
        } catch (...) {
            return false;
        }
    });
}
} // namespace

int main() {
    umask(0077);
    clearenv();
    setenv("PATH", "/usr/sbin:/usr/bin:/sbin:/bin", 1);
    setenv("LC_ALL", "C", 1);
    signal(SIGPIPE, SIG_IGN);
    try {
        alarm(15);
        const auto request = readLimited(STDIN_FILENO);
        alarm(0);
        // Finish verification/rollback if the SSH session is lost after a full request.
        signal(SIGHUP, SIG_IGN);
        std::cout << process(request);
    } catch (...) {
        std::cout << "ERR STATE\n";
    }
}
