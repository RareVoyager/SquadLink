// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <icmpapi.h>
#include <QRandomGenerator>
#include "../tunnel/AdapterId.h"
#include "MemberNetwork.h"

namespace {
using namespace squad::roster;
constexpr DWORD timeoutMs = 1400;

struct Winsock {
    WSADATA data{};
    bool ready = WSAStartup(MAKEWORD(2, 2), &data) == 0;
    ~Winsock() {
        if (ready) WSACleanup();
    }
};
struct Socket {
    SOCKET value = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ~Socket() {
        if (value != INVALID_SOCKET) closesocket(value);
    }
};

SOCKADDR_INET address(int slot, uint16_t service = 0) {
    SOCKADDR_INET addr{};
    addr.Ipv4.sin_family = AF_INET;
    addr.Ipv4.sin_port = htons(service);
    addr.Ipv4.sin_addr.s_addr = htonl(0x0a4d3000U | static_cast<unsigned>(slot));
    return addr;
}

} // namespace

// A stale dialog must never use an arbitrary route after disconnect.
unsigned gameInterface(int self, int target) {
    NET_LUID id{};
    MIB_IPFORWARD_ROW2 route{};
    SOCKADDR_INET chosen{};
    const auto dst = address(target);
    if (!canPing(self, target) || ConvertInterfaceGuidToLuid(&squadLinkAdapterId, &id) ||
        GetBestRoute2(nullptr, 0, nullptr, &dst, 0, &route, &chosen) ||
        route.InterfaceLuid.Value != id.Value || route.DestinationPrefix.PrefixLength != 24 ||
        chosen.Ipv4.sin_addr.s_addr != address(self).Ipv4.sin_addr.s_addr)
        return 0;
    return route.InterfaceIndex;
}

std::optional<squad::roster::Ages> fetchRoster(int self) {
    using namespace squad::roster;
    if (!member(self)) return {};
    Winsock wsa;
    if (!wsa.ready) return {};
    const auto index = gameInterface(self, 1);
    if (!index) return {};
    const auto local = address(self);
    const auto gateway = address(1, port);
    const DWORD bound = htonl(index);
    Socket fd;
    const SOCKET s = fd.value;
    if (s == INVALID_SOCKET ||
        setsockopt(s, IPPROTO_IP, IP_UNICAST_IF, reinterpret_cast<const char*>(&bound), sizeof(bound)) ||
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeoutMs),
                   sizeof(timeoutMs)) ||
        bind(s, reinterpret_cast<const sockaddr*>(&local.Ipv4), sizeof(sockaddr_in)) ||
        connect(s, reinterpret_cast<const sockaddr*>(&gateway.Ipv4), sizeof(sockaddr_in)))
        return {};
    const auto id = QRandomGenerator::system()->generate64();
    const auto request = query(id);
    Packet response{};
    constexpr int n = static_cast<int>(Packet{}.size());
    if (send(s, reinterpret_cast<const char*>(request.data()), n, 0) != n ||
        recv(s, reinterpret_cast<char*>(response.data()), n, 0) != n || gameInterface(self, 1) != index)
        return {};
    return decode(response, id, self);
}

PingResult pingMember(int self, int target) {
    if (!squad::roster::canPing(self, target)) return {};
    Winsock wsa;
    if (!wsa.ready) return {};
    const auto index = gameInterface(self, target);
    if (!index) return {};
    HANDLE h = IcmpCreateFile();
    if (h == INVALID_HANDLE_VALUE) return {};
    const auto src = address(self).Ipv4.sin_addr.s_addr;
    const auto dst = address(target).Ipv4.sin_addr.s_addr;
    unsigned char payload[32]{};
    alignas(ICMP_ECHO_REPLY) unsigned char buffer[sizeof(ICMP_ECHO_REPLY) + sizeof(payload) + 8]{};
    const DWORD n = IcmpSendEcho2Ex(h, nullptr, nullptr, nullptr, src, dst, payload, sizeof(payload),
                                    nullptr, buffer, sizeof(buffer), timeoutMs);
    const auto error = n ? ERROR_SUCCESS : GetLastError();
    IcmpCloseHandle(h);
    if (gameInterface(self, target) != index) return {};
    if (!n && error != IP_REQ_TIMED_OUT && error != ERROR_TIMEOUT) return {};
    const auto* reply = reinterpret_cast<const ICMP_ECHO_REPLY*>(buffer);
    if (!n || reply->Status != IP_SUCCESS || reply->Address != dst) return {PingState::NoReply};
    return {PingState::Reply, reply->RoundTripTime};
}
