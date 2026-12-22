// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include <winsock2.h>
#include <windows.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include "wireguard.h"

// Only these calls can create or modify an adapter. The native test target supplies
// a private table of recording functions, with no interface in the shipping DLL.
struct TunnelPlatform {
    WIREGUARD_CREATE_ADAPTER_FUNC* createAdapter = nullptr;
    WIREGUARD_CLOSE_ADAPTER_FUNC* closeAdapter = nullptr;
    WIREGUARD_GET_ADAPTER_LUID_FUNC* getLuid = nullptr;
    WIREGUARD_SET_CONFIGURATION_FUNC* configure = nullptr;
    WIREGUARD_GET_CONFIGURATION_FUNC* getConfig = nullptr;
    WIREGUARD_SET_ADAPTER_STATE_FUNC* setState = nullptr;
    decltype(&GetIpInterfaceEntry) readInterface = ::GetIpInterfaceEntry;
    decltype(&SetIpInterfaceEntry) writeInterface = ::SetIpInterfaceEntry;
    decltype(&CreateUnicastIpAddressEntry) addAddress = ::CreateUnicastIpAddressEntry;
    decltype(&CreateIpForwardEntry2) addRoute = ::CreateIpForwardEntry2;
    decltype(&GetIpForwardTable2) readRoutes = ::GetIpForwardTable2;
    decltype(&FreeMibTable) freeTable = ::FreeMibTable;
};
