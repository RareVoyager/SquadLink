// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include "Access.hpp"
#include "Process.hpp"
#include <arpa/inet.h>
#include <cstring>
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/socket.h>
#include <memory>
#include <mutex>
#include <cmath>
#include <cstdlib>

namespace squad::desktop {
inline std::string interfaceFor(int slot) {
    if (!roster::member(slot)) return {};
    ifaddrs* list = nullptr;
    if (getifaddrs(&list)) return {};
    std::string name;
    for (auto p = list; p; p = p->ifa_next) {
        if (!p->ifa_addr || !(p->ifa_flags & IFF_UP) || p->ifa_addr->sa_family != AF_INET) continue;
        auto ip = reinterpret_cast<const sockaddr_in*>(p->ifa_addr);
        if (roster::sourceSlot(ntohl(ip->sin_addr.s_addr)) != slot) continue;
        std::string found = p->ifa_name;
#ifdef __APPLE__
        if (!found.starts_with("utun") || found.size() <= 4 ||
            found.find_first_not_of("0123456789", 4) != found.npos)
            continue;
#else
        if (found != "slgame0") continue;
#endif
        if (!name.empty()) {
            name.clear();
            break;
        }
        name = found;
    }
    freeifaddrs(list);
    return name;
}
inline std::optional<roster::Ages> members(int self) {
    // The gateway limits each member to one successful query every 250 ms.
    static std::mutex requestGuard;
    std::lock_guard lock(requestGuard);
    using namespace std::chrono;
    static steady_clock::time_point next{};
    auto delay = duration_cast<microseconds>(next - steady_clock::now()).count();
    if (delay > 0) usleep(static_cast<useconds_t>(delay));
    auto nic = interfaceFor(self);
    if (nic.empty()) return {};
    const auto idx = if_nametoindex(nic.c_str());
    if (!idx) return {};
    struct Socket {
        int fd = socket(AF_INET, SOCK_DGRAM, 0);
        ~Socket() { closeFd(fd); }
    } sock;
    const int fd = sock.fd;
    if (fd < 0 || fcntl(fd, F_SETFD, FD_CLOEXEC) < 0) return {};
#ifdef __APPLE__
    if (setsockopt(fd, IPPROTO_IP, IP_BOUND_IF, &idx, sizeof idx)) return {};
#else
    if (setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, nic.c_str(), nic.size() + 1)) return {};
#endif
    sockaddr_in src{}, dst{};
#ifdef __APPLE__
    src.sin_len = sizeof src;
    dst.sin_len = sizeof dst;
#endif
    src.sin_family = dst.sin_family = AF_INET;
    src.sin_addr.s_addr = htonl(0x0a4d3000u + static_cast<unsigned>(self));
    dst.sin_addr.s_addr = htonl(0x0a4d3001u);
    dst.sin_port = htons(roster::port);
    if (bind(fd, reinterpret_cast<sockaddr*>(&src), sizeof src) ||
        connect(fd, reinterpret_cast<sockaddr*>(&dst), sizeof dst))
        return {};
    uint64_t id;
    randombytes_buf(&id, sizeof id);
    auto packet = roster::query(id);
    if (send(fd, packet.data(), packet.size(), 0) != ssize_t(packet.size())) return {};
    pollfd p{fd, POLLIN, 0};
    std::array<unsigned char, roster::Packet{}.size() + 1> response{};
    if (poll(&p, 1, 1400) <= 0 || recv(fd, response.data(), response.size(), 0) != ssize_t(packet.size()) ||
        interfaceFor(self) != nic || if_nametoindex(nic.c_str()) != idx)
        return {};
    std::copy_n(response.begin(), packet.size(), packet.begin());
    next = steady_clock::now() + milliseconds(300);
    return roster::decode(packet, id, self);
}
inline bool probe(int self, int target, unsigned long& ms) {
    require(roster::canPing(self, target), "只可 Ping 网关和其他成员。");
    auto dev = interfaceFor(self);
    require(!dev.empty(), "尚未连接游戏网。");
    const auto index = if_nametoindex(dev.c_str());
    require(index != 0, "游戏网卡已断开。");
#ifdef __APPLE__
    Args args = {"/sbin/ping", "-n", "-c", "1", "-t", "2", "-b", dev, "-S", address(self), address(target)};
#else
    Args args = {"/bin/ping", "-n", "-c", "1", "-W", "2", "-I", dev, address(target)};
#endif
    auto result = run(args, {}, 3500);
    require(interfaceFor(self) == dev && if_nametoindex(dev.c_str()) == index, "连接已断开。");
    if (result.status) return false;
    auto i = result.text.find("time=");
    if (i == std::string::npos) {ms=0;return true;}
    auto val = result.text.substr(i + 5, 18);
    val.resize(std::min(val.size(), val.find_first_not_of("0123456789.,")));
    std::replace(val.begin(),val.end(),',','.');
    ms=static_cast<unsigned long>(std::round(std::strtod(val.c_str(),nullptr)));
    return true;
}
inline std::string pingGame(int self,int target){
    unsigned long ms=0;
    return probe(self,target,ms)?std::to_string(ms)+" ms":"未响应（对方可能禁用了 ICMP 回显）";
}

#ifdef __linux__
struct Session {
    Process child{{"/usr/bin/pkexec", "--disable-internal-agent", "/usr/libexec/squadlink-link"}};
    Session(const Key& key, const std::string& token) {
        sendAll(child.input, {reinterpret_cast<const char*>(key.data()), key.size()});
        sendAll(child.input, token + "\n");
        auto status = child.readText(120000, true);
        require(status != "CONFLICT\n", "已存在同名网卡或游戏网路由，保留原网络。");
        require(status != "TIMEOUT\n", "网关握手超时，请检查服务器授权与 UDP 端口。");
        require(status != "DRIVER\n", "内核不支持 WireGuard 或无创建权限。");
        require(status == "READY\n", "授权取消或连接失败，请检查系统授权服务及 WireGuard 工具。");
    }
    bool active() const {
        pollfd p{child.output, POLLIN, 0};
        return poll(&p, 1, 0) == 0;
    }
};
#endif
} // namespace squad::desktop
