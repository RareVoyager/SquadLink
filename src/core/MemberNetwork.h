// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "Roster.hpp"
#include <functional>

enum class PingState { Reply, NoReply, Unavailable };
struct PingResult {
    PingState state = PingState::Unavailable;
    unsigned long ms = 0;
};

std::optional<squad::roster::Ages> fetchRoster(int self);
PingResult pingMember(int self, int target);

struct MemberNetwork {
    std::function<std::optional<squad::roster::Ages>(int)> fetch = fetchRoster;
    std::function<PingResult(int, int)> ping = pingMember;
};
