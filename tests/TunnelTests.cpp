// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "TunnelPlatform.h"
#include <array>
#include <cstdlib>
#include <iostream>
#include <vector>

extern "C" DWORD StartLink(const BYTE*, const BYTE*, const BYTE*, USHORT, BYTE, const BYTE*, unsigned);
extern "C" DWORD Handshake(ULONGLONG*);
extern "C" void StopLink();
TunnelPlatform platform;
namespace {
#define REQUIRE(cond)                                                                                      \
    do {                                                                                                   \
        if (!(cond)) {                                                                                     \
            std::cerr << "line " << __LINE__ << ": " #cond << '\n';                                        \
            std::exit(1);                                                                                  \
        }                                                                                                  \
    } while (false)

struct Probe {
    int created = 0, closed = 0, down = 0, up = 0;
    int failRoute = 0;
    bool failConfigure = false, failUp = false;
    unsigned allowed = 0;
    MIB_IPFORWARD_TABLE2 existing{};
    std::vector<MIB_IPFORWARD_ROW2> routes;
} probe;

constexpr BYTE server[32] = {2}, device[32] = {3}, address[] = {192, 0, 2, 12};
constexpr BYTE targets[] = {8, 8, 8, 8, 1, 1, 1, 1, 8, 8, 4, 4, 1, 0, 0, 1};
constexpr ULONGLONG stamp = 133700000000000000ULL;

void recordCalls() {
    platform.createAdapter = [](LPCWSTR name, LPCWSTR, const GUID*) -> WIREGUARD_ADAPTER_HANDLE {
        REQUIRE(wcscmp(name, L"SquadLink") == 0);
        probe.created++;
        return reinterpret_cast<WIREGUARD_ADAPTER_HANDLE>(&probe);
    };
    platform.closeAdapter = [](WIREGUARD_ADAPTER_HANDLE) { ++probe.closed; };
    platform.getLuid = [](WIREGUARD_ADAPTER_HANDLE, NET_LUID* luid) { luid->Value = 42; };
    platform.readInterface = [](MIB_IPINTERFACE_ROW* row) -> DWORD {
        REQUIRE(row->InterfaceLuid.Value == 42 && row->Family == AF_INET);
        return 0;
    };
    platform.writeInterface = [](MIB_IPINTERFACE_ROW* row) -> DWORD {
        REQUIRE(row->NlMtu == 1380 && !row->DadTransmits);
        return 0;
    };
    platform.addAddress = [](const MIB_UNICASTIPADDRESS_ROW* row) -> DWORD {
        constexpr BYTE expected[] = {10, 77, 48, 12};
        REQUIRE(row->OnLinkPrefixLength == 32 && row->InterfaceLuid.Value == 42);
        REQUIRE(memcmp(&row->Address.Ipv4.sin_addr, expected, 4) == 0);
        return 0;
    };
    platform.readRoutes = [](ADDRESS_FAMILY family, MIB_IPFORWARD_TABLE2** table) -> DWORD {
        REQUIRE(family == AF_INET);
        *table = &probe.existing;
        return 0;
    };
    platform.freeTable = [](void* table) { REQUIRE(table == &probe.existing); };
    platform.addRoute = [](const MIB_IPFORWARD_ROW2* row) -> DWORD {
        REQUIRE(row->Metric == 5 && row->InterfaceLuid.Value == 42);
        probe.routes.push_back(*row);
        return probe.routes.size() == static_cast<size_t>(probe.failRoute) ? ERROR_ACCESS_DENIED : 0;
    };
    platform.configure = [](WIREGUARD_ADAPTER_HANDLE, const WIREGUARD_INTERFACE* dev, DWORD bytes) -> BOOL {
        REQUIRE(dev->PeersCount == 1 && memcmp(dev->PrivateKey, device, 32) == 0);
        auto peer = reinterpret_cast<const WIREGUARD_PEER*>(dev + 1);
        REQUIRE(peer->PersistentKeepalive == 25 && memcmp(peer->PublicKey, server, 32) == 0);
        REQUIRE(ntohs(peer->Endpoint.Ipv4.sin_port) == 51820);
        REQUIRE(memcmp(&peer->Endpoint.Ipv4.sin_addr, address, 4) == 0);
        REQUIRE(peer->AllowedIPsCount == probe.routes.size());
        probe.allowed = peer->AllowedIPsCount;
        auto ips = reinterpret_cast<const WIREGUARD_ALLOWED_IP*>(peer + 1);
        REQUIRE(bytes == sizeof(*dev) + sizeof(*peer) + sizeof(*ips) * probe.allowed);
        constexpr BYTE subnet[] = {10, 77, 48, 0};
        for (unsigned i = 0; i < probe.allowed; ++i) {
            const auto& route = probe.routes[i].DestinationPrefix;
            const BYTE* expected = i ? targets + 4 * (i - 1) : subnet;
            REQUIRE(ips[i].Cidr == (i ? 32 : 24) && ips[i].Cidr == route.PrefixLength);
            REQUIRE(memcmp(&ips[i].Address.V4, expected, 4) == 0);
            REQUIRE(memcmp(&route.Prefix.Ipv4.sin_addr, expected, 4) == 0);
        }
        if (probe.failConfigure) {
            SetLastError(ERROR_INVALID_DATA);
            return FALSE;
        }
        return TRUE;
    };
    platform.getConfig = [](WIREGUARD_ADAPTER_HANDLE, WIREGUARD_INTERFACE* dev, DWORD*) -> BOOL {
        reinterpret_cast<WIREGUARD_PEER*>(dev + 1)->LastHandshake = stamp;
        return TRUE;
    };
    platform.setState = [](WIREGUARD_ADAPTER_HANDLE, WIREGUARD_ADAPTER_STATE state) -> BOOL {
        if (state == WIREGUARD_ADAPTER_STATE_UP) {
            ++probe.up;
            if (probe.failUp) {
                SetLastError(ERROR_GEN_FAILURE);
                return FALSE;
            }
        } else
            ++probe.down;
        return TRUE;
    };
}

DWORD start(unsigned n) { return StartLink(device, server, address, 51820, 12, n ? targets : nullptr, n); }
} // namespace

int main() {
    REQUIRE(start(0) == ERROR_NOT_READY);
    recordCalls();
    REQUIRE(start(5) == ERROR_INVALID_PARAMETER);
    REQUIRE(probe.created == 0);
    for (unsigned count : {0u, 1u, 4u}) {
        probe = {};
        REQUIRE(start(count) == 0);
        REQUIRE(probe.allowed == count + 1 && probe.up == 1);
        REQUIRE(start(0) == ERROR_INVALID_PARAMETER);
        ULONGLONG last = 0;
        REQUIRE(!Handshake(&last) && last == stamp);
        StopLink();
        StopLink();
        REQUIRE(probe.closed == 1 && probe.down == 1);
        REQUIRE(Handshake(&last) == ERROR_INVALID_HANDLE && !last);
    }
    probe = {};
    probe.existing.NumEntries = 1;
    auto& dest = probe.existing.Table[0].DestinationPrefix;
    dest.PrefixLength = 32;
    memcpy(&dest.Prefix.Ipv4.sin_addr, targets, 4);
    REQUIRE(start(1) == ERROR_ALREADY_EXISTS && probe.created == 0);
    constexpr BYTE subnet[] = {10, 77, 48, 0};
    memcpy(&dest.Prefix.Ipv4.sin_addr, subnet, 4);
    dest.PrefixLength = 24;
    REQUIRE(start(0) == ERROR_ALREADY_EXISTS && probe.created == 0);
    for (int failure = 0; failure < 3; ++failure) {
        probe = {};
        probe.failRoute = failure == 0 ? 2 : 0;
        probe.failConfigure = failure == 1;
        probe.failUp = failure == 2;
        constexpr DWORD errors[] = {ERROR_ACCESS_DENIED, ERROR_INVALID_DATA, ERROR_GEN_FAILURE};
        REQUIRE(start(4) == errors[failure]);
        REQUIRE(probe.created == 1 && probe.down == 1 && probe.closed == 1);
        ULONGLONG last;
        REQUIRE(Handshake(&last) == ERROR_INVALID_HANDLE);
    }
    std::cout << "Tunnel lifecycle, allowed IPs and rollback passed\n";
}
