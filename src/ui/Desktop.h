// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
namespace squad::desktop {
struct Vault;
}
int desktopCommand(int argc, char** argv);
bool unlockIdentity(squad::desktop::Vault&);
