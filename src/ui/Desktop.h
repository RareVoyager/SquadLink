// SPDX-License-Identifier: GPL-3.0-only
#pragma once
namespace squad::desktop {
struct Vault;
}
int desktopCommand(int argc, char** argv);
bool unlockIdentity(squad::desktop::Vault&);
