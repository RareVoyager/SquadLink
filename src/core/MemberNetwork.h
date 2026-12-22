// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include "Roster.hpp"
#include <functional>

enum class PingState { Reply, NoReply, Unavailable };
struct PingResult {
    PingState state = PingState::Unavailable;
    unsigned long ms = 0;
};

std::optional<squad::roster::Ages> fetchRoster(int self);
unsigned gameInterface(int self, int target);
PingResult pingMember(int self, int target);

struct MemberNetwork {
    std::function<std::optional<squad::roster::Ages>(int)> fetch = fetchRoster;
    std::function<PingResult(int, int)> ping = pingMember;
};
