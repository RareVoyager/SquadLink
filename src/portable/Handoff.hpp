// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include "Vault.hpp"

namespace squad::desktop {
inline bool clearHandoff(const Vault& vault) {
    auto file = vault.dir + "/SquadLink.conf";
    int fd = open(file.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return errno == ENOENT;
    struct stat st{};
    char buf[1024]{};
    auto n = (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == getuid() &&
              st.st_size < ssize_t(sizeof buf))
                 ? read(fd, buf, sizeof buf)
                 : -1;
    closeFd(fd);
    if (n <= 0 || vault.token.empty()) {
        sodium_memzero(buf, sizeof buf);
        return false;
    }
    auto expected = vault.access().configuration(vault.secret);
    bool same = size_t(n) == expected.size() && sodium_memcmp(buf, expected.data(), expected.size()) == 0;
    sodium_memzero(buf, sizeof buf);
    erase(expected);
    return same && unlink(file.c_str()) == 0;
}

inline std::string prepareHandoff(const Vault& vault) {
    const auto file = vault.dir + "/SquadLink.conf";
    require(clearHandoff(vault), "已有同名配置与当前身份不符，已保留原文件。");
    auto text = vault.access().configuration(vault.secret);
    try {
        atomicFile(file, text);
    } catch (...) {
        erase(text);
        throw;
    }
    erase(text);
    return file;
}
} // namespace squad::desktop
