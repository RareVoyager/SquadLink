// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 小狗琦士
// 本文件遵循 GNU GPLv3 开源协议（见根目录 LICENSE），并附带针对官方预编译
// wireguard.dll 的 GPLv3 第 7 条附加许可（见根目录 COPYING.EXCEPTION）。
// ============================================================================
// SquadLink（开黑链）- 原生 WireGuardNT 隧道桥接库 (SquadTunnel.dll)
// ----------------------------------------------------------------------------
// 仅支持 Windows x64。
// 本库负责：
//   1. 动态加载官方 WireGuardNT 驱动桥接库 (wireguard.dll) 并解析 API；
//   2. 使用 libsodium (Curve25519) 由 32 字节设备私钥推导公钥（设备码）；
//   3. 创建属于当前进程的临时虚拟网卡，配置虚拟 IP (10.77.48.x/32)、MTU 1380
//      及指定子网/中继路由，并在断开或进程关闭时清理适配器与临时路由；
//   4. 查询最近一次 WireGuard 握手时间戳，供前端界面判断连通状态。
// ============================================================================

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "TunnelPlatform.h"
#include "AdapterId.h"
#include <sodium.h>
#include <cstddef>

#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ws2_32.lib")

#define API extern "C" __declspec(dllexport)

#ifdef SQUADLINK_TESTING
extern TunnelPlatform platform;
#else
static TunnelPlatform platform;
#endif

// 当前活动虚拟网卡句柄（未连接时为 nullptr）
static WIREGUARD_ADAPTER_HANDLE adapter = nullptr;

// 固定适配器 GUID，确保重复连接时复用同一虚拟网卡实例而不残留孤儿网卡
static constexpr auto& identity = squadLinkAdapterId;

// 单款游戏允许附加的最大公网中继 /32 目标数
static constexpr unsigned maxTargets = 4;

// WireGuardNT 扁平配置结构体：Interface + 1 个 Peer + (1 个内网 /24 + 至多 4 个中继 /32)
struct Config {
    WIREGUARD_INTERFACE device;
    WIREGUARD_PEER peer;
    WIREGUARD_ALLOWED_IP networks[1 + maxTargets];
};

// 编译期断言内存布局紧邻，满足 WireGuardSetConfiguration 的序列化协议要求
static_assert(offsetof(Config, peer) == sizeof(WIREGUARD_INTERFACE));
static_assert(offsetof(Config, networks) == sizeof(WIREGUARD_INTERFACE) + sizeof(WIREGUARD_PEER));

// 初始化 libsodium 并加载指定路径的 wireguard.dll
API DWORD Prepare(const wchar_t* path) {
    if (sodium_init() < 0) return ERROR_GEN_FAILURE;

    // 仅从系统目录搜索其依赖 DLL，防止 DLL 搜索路径劫持
    HMODULE lib = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!lib) return GetLastError();

#define RESOLVE(field, name)                                                                               \
    field = reinterpret_cast<decltype(field)>(GetProcAddress(lib, "WireGuard" #name));                     \
    if (!field) return ERROR_PROC_NOT_FOUND
    RESOLVE(platform.createAdapter, CreateAdapter);
    RESOLVE(platform.closeAdapter, CloseAdapter);
    RESOLVE(platform.getLuid, GetAdapterLUID);
    RESOLVE(platform.configure, SetConfiguration);
    RESOLVE(platform.getConfig, GetConfiguration);
    RESOLVE(platform.setState, SetAdapterState);
#undef RESOLVE
    return 0;
}

// 由 32 字节 WireGuard 私钥计算对应的 Curve25519 公钥（设备码原始字节）
API int PublicKey(const BYTE* privateKey, BYTE* publicKey) {
    return crypto_scalarmult_curve25519_base(publicKey, privateKey);
}

// Device keys and invitation signatures use separate material. No secret crosses a command line.
API int NewDevice(BYTE* key) {
    if (!key) return -1;
    randombytes_buf(key, 32);
    key[0] &= 248;
    key[31] = (key[31] & 127) | 64;
    return 0;
}

API int SignInvitation(const BYTE* seed, const BYTE* message, DWORD length, BYTE* id, BYTE* signature) {
    if (!seed || !message || !id || !signature) return -1;
    BYTE secret[crypto_sign_SECRETKEYBYTES]{};
    int rc = crypto_sign_seed_keypair(id, secret, seed);
    if (!rc) rc = crypto_sign_detached(signature, nullptr, message, length, secret);
    sodium_memzero(secret, sizeof secret);
    return rc;
}

API int VerifyInvitation(const BYTE* id, const BYTE* message, DWORD length, const BYTE* signature) {
    if (!id || !message || !signature) return -1;
    return crypto_sign_verify_detached(signature, message, length, id);
}

// 组装 WireGuard 接口、服务端 Peer 与 AllowedIPs 路由表项
static void fillConfig(Config& c, const BYTE* key, const BYTE* server, const BYTE* ip, USHORT port,
                       const BYTE* targets, unsigned count) {
    c.device.Flags = WIREGUARD_INTERFACE_HAS_PRIVATE_KEY;
    memcpy(c.device.PrivateKey, key, 32);
    c.device.PeersCount = 1;

    c.peer.Flags = WIREGUARD_PEER_HAS_PUBLIC_KEY | WIREGUARD_PEER_HAS_ENDPOINT |
                   WIREGUARD_PEER_HAS_PERSISTENT_KEEPALIVE;
    memcpy(c.peer.PublicKey, server, 32);
    c.peer.PersistentKeepalive = 25; // 每 25 秒发一次保活包，维持家用 NAT 映射
    c.peer.Endpoint.Ipv4.sin_family = AF_INET;
    c.peer.Endpoint.Ipv4.sin_port = htons(port);
    memcpy(&c.peer.Endpoint.Ipv4.sin_addr, ip, 4);

    // 第 0 条固定为私有游戏网段 10.77.48.0/24，后续为可选的 /32 中继目标 IP
    c.peer.AllowedIPsCount = 1 + count;
    const BYTE subnet[] = {10, 77, 48, 0};
    for (unsigned n = 0; n <= count; ++n) {
        auto& network = c.networks[n];
        network.AddressFamily = AF_INET;
        network.Cidr = (n == 0) ? 24 : 32;
        memcpy(&network.Address.V4, (n == 0) ? subnet : targets + 4 * (n - 1), 4);
    }
}

// 离线自检接口：不创建网卡、不修改系统网络，仅验证配置结构体填充是否正确
API int CheckLayout() {
    Config c{};
    BYTE key[32] = {1}, host[] = {192, 0, 2, 7}, relay[] = {198, 51, 100, 4};
    fillConfig(c, key, key, host, 51820, relay, 1);
    return c.device.PeersCount == 1 && c.peer.AllowedIPsCount == 2 &&
           ntohs(c.peer.Endpoint.Ipv4.sin_port) == 51820 && c.networks[0].Cidr == 24 &&
           c.networks[0].Address.V4.S_un.S_un_b.s_b3 == 48 && c.networks[1].Cidr == 32 &&
           memcmp(&c.networks[1].Address.V4, relay, 4) == 0;
}

// 关闭隧道并销毁本次创建的虚拟网卡（同时释放关联的临时路由）
API void StopLink() {
    if (!adapter) return;
    platform.setState(adapter, WIREGUARD_ADAPTER_STATE_DOWN);
    platform.closeAdapter(adapter);
    adapter = nullptr;
}

// 配置接口 MTU、静态虚拟 IPv4 地址及路由表，并启动虚拟网卡
static DWORD install(const Config& c, BYTE number) {
    NET_LUID luid{};
    platform.getLuid(adapter, &luid);

    // 1. 设置接口 MTU = 1380，避免外层 UDP/PPPoE 封装后产生分片
    MIB_IPINTERFACE_ROW iface{};
    InitializeIpInterfaceEntry(&iface);
    iface.InterfaceLuid = luid;
    iface.Family = AF_INET;
    DWORD error = platform.readInterface(&iface);
    if (error) return error;
    iface.SitePrefixLength = 0;
    iface.NlMtu = 1380;
    iface.DadTransmits = 0;
    error = platform.writeInterface(&iface);
    if (error) return error;

    // 2. 为虚拟网卡绑定本机私有 IP (10.77.48.<number>/32)
    MIB_UNICASTIPADDRESS_ROW address{};
    InitializeUnicastIpAddressEntry(&address);
    address.InterfaceLuid = luid;
    address.Address.Ipv4.sin_family = AF_INET;
    BYTE local[] = {10, 77, 48, number};
    memcpy(&address.Address.Ipv4.sin_addr, local, 4);
    address.OnLinkPrefixLength = 32;
    address.DadState = IpDadStatePreferred;
    error = platform.addAddress(&address);
    if (error) return error;

    // 3. 写入 AllowedIPs 对应的路由表项（高优先级 Metric = 5）
    for (unsigned i = 0; i < c.peer.AllowedIPsCount; ++i) {
        MIB_IPFORWARD_ROW2 row{};
        InitializeIpForwardEntry(&row);
        row.InterfaceLuid = luid;
        row.DestinationPrefix.Prefix.Ipv4.sin_family = AF_INET;
        row.DestinationPrefix.Prefix.Ipv4.sin_addr = c.networks[i].Address.V4;
        row.DestinationPrefix.PrefixLength = c.networks[i].Cidr;
        row.NextHop.Ipv4.sin_family = AF_INET;
        row.Metric = 5;
        row.Protocol = MIB_IPPROTO_NETMGMT;
        error = platform.addRoute(&row);
        if (error) return error;
    }

    // 4. 下发 WireGuard 密钥/Peer 配置并将接口置为 UP 状态
    const DWORD size = static_cast<DWORD>(offsetof(Config, networks) +
                                          sizeof(WIREGUARD_ALLOWED_IP) * c.peer.AllowedIPsCount);
    if (!platform.configure(adapter, &c.device, size) ||
        !platform.setState(adapter, WIREGUARD_ADAPTER_STATE_UP)) {
        const DWORD rc = GetLastError();
        return rc ? rc : ERROR_GEN_FAILURE;
    }
    return 0;
}

// Refuse collisions with another interface instead of overriding its /24 or /32.
static DWORD checkRoutes(const BYTE* targets, unsigned count) {
    MIB_IPFORWARD_TABLE2* table = nullptr;
    const DWORD rc = platform.readRoutes(AF_INET, &table);
    if (rc) return rc;
    bool conflict = false;
    const BYTE subnet[] = {10, 77, 48};
    for (ULONG i = 0; i < table->NumEntries && !conflict; ++i) {
        const auto& dest = table->Table[i].DestinationPrefix;
        const auto& ip = dest.Prefix.Ipv4.sin_addr;
        if (dest.PrefixLength >= 24 && memcmp(&ip, subnet, 3) == 0) conflict = true;
        if (dest.PrefixLength == 32) {
            for (unsigned n = 0; n < count; ++n)
                if (memcmp(&ip, targets + 4 * n, 4) == 0) conflict = true;
        }
    }
    platform.freeTable(table);
    return conflict ? ERROR_ALREADY_EXISTS : 0;
}

// 启动虚拟局域网连接（需管理员权限，由调用方通过 UAC 申请）
API DWORD StartLink(const BYTE* key, const BYTE* server, const BYTE* ip, USHORT port, BYTE number,
                    const BYTE* targets, unsigned count) {
    if (!platform.createAdapter || !platform.closeAdapter || !platform.getLuid || !platform.setState ||
        !platform.configure || !platform.getConfig)
        return ERROR_NOT_READY;
    if (!key || !server || !ip || (count && !targets) || adapter || count > maxTargets || number < 11 ||
        number > 17 || !port) {
        return ERROR_INVALID_PARAMETER;
    }
    if (const auto conflict = checkRoutes(targets, count)) return conflict;
    adapter = platform.createAdapter(L"SquadLink", L"SquadLink", &identity);
    if (!adapter) {
        const DWORD rc = GetLastError();
        return rc ? rc : ERROR_GEN_FAILURE;
    }

    Config c{};
    fillConfig(c, key, server, ip, port, targets, count);
    DWORD error = install(c, number);
    SecureZeroMemory(&c, sizeof c); // 擦除栈上的私钥副本
    if (error) StopLink();
    return error;
}

// 查询当前 Peer 的最近一次握手时间（Windows FILETIME 格式，0 表示尚未握手）
API DWORD Handshake(ULONGLONG* last) {
    if (!last) return ERROR_INVALID_PARAMETER;
    *last = 0;
    if (!adapter) return ERROR_INVALID_HANDLE;
    Config c{};
    DWORD size = sizeof c;
    DWORD error = platform.getConfig(adapter, &c.device, &size) ? 0 : GetLastError();
    if (!error) *last = c.peer.LastHandshake;
    SecureZeroMemory(&c, sizeof c);
    return error;
}
