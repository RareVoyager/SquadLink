// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include "Access.hpp"
#include "Process.hpp"
#include <pwd.h>
#include <filesystem>
#include <sys/file.h>
#include <sys/stat.h>

namespace squad::desktop {
namespace fs = std::filesystem;
inline void erase(std::string& s) {
    sodium_memzero(s.data(), s.size());
    s.clear();
}
inline void atomicFile(const std::string& path, std::string_view content) {
    auto tmp = path + ".XXXXXX";
    int fd = mkstemp(tmp.data());
    require(fd >= 0, "无法创建本地数据。");
    try {
        sendAll(fd, content);
        require(!fsync(fd), "无法写入文件。");
        closeFd(fd);
        require(!rename(tmp.c_str(), path.c_str()), "保存失败，保留原文件。");
    } catch (...) {
        closeFd(fd);
        unlink(tmp.c_str());
        throw;
    }
}
inline std::string folder() {
    const auto user = getpwuid(getuid());
    require(user && user->pw_dir[0] == '/' && geteuid() == getuid() && getuid() != 0,
            "请用普通桌面用户启动 SquadLink。");
    std::string dir = user->pw_dir;
#ifdef __APPLE__
    dir += "/Library/Application Support/SquadLink";
#else
    dir += "/.local/share/SquadLink";
#endif
    fs::create_directories(dir);
    struct stat st{};
    require(lstat(dir.c_str(), &st) == 0 && S_ISDIR(st.st_mode) && st.st_uid == getuid() &&
                (st.st_mode & 0077) == 0,
            "数据目录必须为当前用户私有目录（0700）。");
    return dir;
}
struct Vault {
    const std::string dir, file;
    int lock = -1;
    Key secret{}, seed{}, master{};
    unsigned char salt[crypto_pwhash_SALTBYTES]{};
    std::string token;
    Vault() : Vault(folder()) {}
    explicit Vault(std::string root) : dir(std::move(root)), file(dir + "/identity.slv") {
        lock = open((dir + "/session.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB)) {
            closeFd(lock);
            throw std::runtime_error("已有客户端在运行。");
        }
    }
    Vault(const Vault&) = delete;
    ~Vault() {
        sodium_memzero(secret.data(), secret.size());
        sodium_memzero(master.data(), master.size());
        sodium_memzero(seed.data(), seed.size());
        closeFd(lock);
    }
    bool exists() const { return fs::symlink_status(file).type() != fs::file_type::not_found; }
    std::string code() const { return deviceCode(secret); }
    void unlock(std::string& pass, bool fresh) {
        unsigned char blob[4096]{};
        constexpr size_t header = 4 + sizeof salt + crypto_secretbox_NONCEBYTES;
        ssize_t count = 0;
        require(!pass.empty() && pass.size() <= 1024, "请填写本机解锁密码。");
        if (fresh) {
            for (const char* name :
                 {"/identity.slv", "/room.plan", "/SquadLink.conf", "/room.bin", "/choice.bin"})
                require(fs::symlink_status(dir + name).type() == fs::file_type::not_found,
                        "旧的身份文件缺失或已存在，请先核对备份。");
            randombytes_buf(salt, sizeof salt);
        } else {
            int fd = open(file.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
            struct stat st{};
            if (fd >= 0 && !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == getuid() &&
                !(st.st_mode & 0077))
                count = read(fd, blob, sizeof blob);
            closeFd(fd);
            require(count >= ssize_t(header + crypto_secretbox_MACBYTES + 64) &&
                        count < ssize_t(sizeof blob) &&
                        std::string_view(reinterpret_cast<char*>(blob), 4) == "SLV1",
                    "身份文件损坏或权限异常，已保留原文件。");
            std::copy_n(blob + 4, sizeof salt, salt);
        }
        auto rc = crypto_pwhash(master.data(), master.size(), pass.data(), pass.size(), salt,
                                crypto_pwhash_OPSLIMIT_INTERACTIVE, crypto_pwhash_MEMLIMIT_INTERACTIVE,
                                crypto_pwhash_ALG_ARGON2ID13);
        erase(pass);
        require(!rc, "本机内存不足，无法解锁。");
        if (fresh) {
            secret = newDevice();
            randombytes_buf(seed.data(), seed.size());
            save({});
            return;
        }
        unsigned char plain[4096]{};
        require(!crypto_secretbox_open_easy(plain, blob + header, count - header, blob + 4 + sizeof salt,
                                            master.data()),
                "密码不正确或本机数据已损坏，未覆盖原文件。");
        std::copy_n(plain, 32, secret.begin());
        std::copy_n(plain + 32, 32, seed.begin());
        token.assign(reinterpret_cast<char*>(plain + 64), count - header - crypto_secretbox_MACBYTES - 64);
        sodium_memzero(plain, sizeof plain);
        if (!token.empty()) Access::verify(token, code());
    }
    void save(const std::string& invite) {
        if (!invite.empty()) Access::verify(invite, code());
        std::string blob = "SLV1";
        blob.append(reinterpret_cast<const char*>(salt), sizeof salt);
        unsigned char nonce[crypto_secretbox_NONCEBYTES]{};
        randombytes_buf(nonce, sizeof nonce);
        blob.append(reinterpret_cast<const char*>(nonce), sizeof nonce);
        Bytes body(64 + invite.size());
        std::copy(secret.begin(), secret.end(), body.begin());
        std::copy(seed.begin(), seed.end(), body.begin() + 32);
        std::copy(invite.begin(), invite.end(), body.begin() + 64);
        Bytes sealed(body.size() + crypto_secretbox_MACBYTES);
        int rc = crypto_secretbox_easy(sealed.data(), body.data(), body.size(), nonce, master.data());
        sodium_memzero(body.data(), body.size());
        require(!rc, "保存身份失败。");
        blob.append(reinterpret_cast<const char*>(sealed.data()), sealed.size());
        atomicFile(file, blob);
        token = invite;
    }
    Access access() const {
        require(!token.empty(), "请先导入本机的专属邀请。");
        return Access::verify(token, code());
    }
};
} // namespace squad::desktop
