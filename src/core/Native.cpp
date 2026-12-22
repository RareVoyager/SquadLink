// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "Native.h"
#include "Digest.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>

namespace {
constexpr auto wgHash = "b1b85e072c45d81358be29d94c599dc76652f912be8c0f0a41e2d5d89a6461d3";
const BYTE* bytes(const QByteArray& x) { return reinterpret_cast<const BYTE*>(x.constData()); }
BYTE* buffer(QByteArray& x) { return reinterpret_cast<BYTE*>(x.data()); }

class LockedFile {
    HANDLE file = INVALID_HANDLE_VALUE;

public:
    ~LockedFile() {
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    }
    bool check(const std::wstring& path, const char* expected) {
        file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        QCryptographicHash hash(QCryptographicHash::Sha256);
        char block[16384];
        DWORD n;
        do {
            if (!ReadFile(file, block, sizeof block, &n, nullptr)) return false;
            hash.addData(QByteArrayView(block, n));
        } while (n);
        return hash.result().toHex() == expected;
    }
};
} // namespace

void wipe(QByteArray& data) {
    if (!data.isEmpty()) SecureZeroMemory(data.data(), static_cast<size_t>(data.size()));
    data.clear();
}

bool Native::load(QString& why) {
    if (loaded) return true;
    const auto base = QDir::toNativeSeparators(QCoreApplication::applicationDirPath() + "/");
    const auto tunnel = (base + "SquadTunnel.dll").toStdWString();
    const auto wg = (base + "wireguard.dll").toStdWString();
    LockedFile a, b;
    if (!a.check(tunnel, TUNNEL_HASH) || !b.check(wg, wgHash)) {
        why = "网络组件缺失或校验失败，请从完整安装包重新安装。";
        return false;
    }
    HMODULE lib = LoadLibraryExW(tunnel.c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!lib) {
        why = QString("隧道库加载失败（%1）").arg(GetLastError());
        return false;
    }
    auto prepare = reinterpret_cast<D (*)(const wchar_t*)>(GetProcAddress(lib, "Prepare"));
    auto check = reinterpret_cast<int (*)()>(GetProcAddress(lib, "CheckLayout"));
#define BIND(member, name) member = reinterpret_cast<decltype(member)>(GetProcAddress(lib, name))
    BIND(generate, "NewDevice");
    BIND(derive, "PublicKey");
    BIND(signMsg, "SignInvitation");
    BIND(verifyMsg, "VerifyInvitation");
    BIND(openLink, "StartLink");
    BIND(closeLink, "StopLink");
    BIND(getHandshake, "Handshake");
#undef BIND
    loaded = prepare && check && generate && derive && signMsg && verifyMsg && openLink && closeLink &&
             getHandshake && prepare(wg.c_str()) == 0 && check() == 1;
    if (!loaded) why = "WireGuard 组件初始化或自检失败，请检查安装文件。";
    return loaded;
}

QByteArray Native::newKey() const {
    QByteArray key(32, 0);
    if (!loaded || generate(buffer(key))) return {};
    return key;
}

QByteArray Native::publicCode(const QByteArray& key) const {
    QByteArray pub(32, 0);
    if (!loaded || key.size() != 32 || derive(bytes(key), buffer(pub))) return {};
    return pub.toBase64();
}

bool Native::sign(const QByteArray& seed, const QByteArray& msg, QByteArray& id, QByteArray& sig) const {
    id.resize(32);
    sig.resize(64);
    return loaded && seed.size() == 32 && msg.size() < 4096 &&
           signMsg(bytes(seed), bytes(msg), static_cast<D>(msg.size()), buffer(id), buffer(sig)) == 0;
}

bool Native::verify(const QByteArray& id, const QByteArray& msg, const QByteArray& sig) const {
    return loaded && id.size() == 32 && sig.size() == 64 && msg.size() < 4096 &&
           verifyMsg(bytes(id), bytes(msg), static_cast<D>(msg.size()), bytes(sig)) == 0;
}

unsigned long Native::start(const QByteArray& key, const QByteArray& server,
                            const std::array<unsigned char, 4>& ip, unsigned short port,
                            unsigned char number, const QByteArray& targets) const {
    if (!loaded || key.size() != 32 || server.size() != 32 || targets.size() > 16 || targets.size() % 4)
        return ERROR_INVALID_PARAMETER;
    return openLink(bytes(key), bytes(server), ip.data(), port, number, bytes(targets),
                    static_cast<unsigned>(targets.size() / 4));
}
unsigned long Native::handshake(unsigned long long& last) const {
    return loaded ? getHandshake(&last) : ERROR_NOT_READY;
}
void Native::stop() const {
    if (loaded) closeLink();
}
