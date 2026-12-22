// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "Vault.hpp"
#include "Model.h"
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

namespace {
const unsigned char* bytes(const QByteArray& a) {
    return reinterpret_cast<const unsigned char*>(a.constData());
}
unsigned char* buffer(QByteArray& a) {
    return reinterpret_cast<unsigned char*>(a.data());
}
QByteArray copyKey(const squad::desktop::Key& k) {
    return {reinterpret_cast<const char*>(k.data()), 32};
}
} // namespace

void wipe(QByteArray& a) {
    if (!a.isEmpty()) sodium_memzero(a.data(), a.size());
    a.clear();
}
bool Native::load(QString& why) {
    loaded = sodium_init() >= 0;
    if (!loaded) why = "安全组件初始化失败。";
    return loaded;
}
QByteArray Native::newKey() const {
    if (!loaded) return {};
    auto k = squad::desktop::newDevice();
    auto out = copyKey(k);
    sodium_memzero(k.data(), k.size());
    return out;
}
QByteArray Native::publicCode(const QByteArray& key) const {
    QByteArray pub(32, 0);
    if (!loaded || key.size() != 32 || crypto_scalarmult_curve25519_base(buffer(pub), bytes(key)))
        return {};
    return pub.toBase64();
}
bool Native::sign(const QByteArray& seed, const QByteArray& msg, QByteArray& id, QByteArray& sig) const {
    if (!loaded || seed.size() != 32 || msg.size() >= 4096) return false;
    id.resize(32);
    sig.resize(64);
    unsigned char secret[crypto_sign_SECRETKEYBYTES]{};
    bool ok = !crypto_sign_seed_keypair(buffer(id), secret, bytes(seed)) &&
              !crypto_sign_detached(buffer(sig), nullptr, bytes(msg), msg.size(), secret);
    sodium_memzero(secret, sizeof secret);
    return ok;
}
bool Native::verify(const QByteArray& id, const QByteArray& msg, const QByteArray& sig) const {
    return loaded && id.size() == 32 && sig.size() == 64 && msg.size() < 4096 &&
           !crypto_sign_verify_detached(bytes(sig), bytes(msg), msg.size(), bytes(id));
}

Profile::Profile(const Native& native, squad::desktop::Vault& unlocked)
    : api(native), dir(QString::fromStdString(unlocked.dir)), vault(unlocked) {
}

// SLV1 stays the only identity and invitation store for both Qt and the CLI.
bool Profile::exists(const QString& name) const {
    if (name == "device.bin" || name == "owner.bin") return true;
    if (name == "invite.bin") return !vault.token.empty();
    return QFileInfo::exists(dir + "/" + name) ||
           (name == "room.bin" && QFileInfo::exists(dir + "/room.plan"));
}

bool Profile::save(const QString& name, const QByteArray& plain) const {
    if (name == "invite.bin") {
        try {
            vault.save(plain.toStdString());
            return true;
        } catch (const std::exception&) {
            return false;
        }
    }
    if (name != "room.bin" && name != "choice.bin" && name != "join.bin" && name != "account.bin") return false;
    // New preferences use authenticated, separately labelled records.
    unsigned char nonce[crypto_secretbox_NONCEBYTES];
    randombytes_buf(nonce, sizeof nonce);
    auto payload = name.toUtf8() + '\0' + plain;
    QByteArray sealed(payload.size() + crypto_secretbox_MACBYTES, 0);
    if (crypto_secretbox_easy(buffer(sealed), bytes(payload), payload.size(), nonce, vault.master.data()))
        return false;
    QSaveFile file(dir + "/" + name);
    return file.open(QIODevice::WriteOnly) &&
           file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) &&
           file.write(reinterpret_cast<const char*>(nonce), sizeof nonce) == sizeof nonce &&
           file.write(sealed) == sealed.size() && file.commit();
}

bool Profile::read(const QString& name, QByteArray& plain) const {
    if (name == "device.bin") {
        plain = copyKey(vault.secret);
        return true;
    }
    if (name == "owner.bin") {
        plain = copyKey(vault.seed);
        return true;
    }
    if (name == "invite.bin") {
        plain = QByteArray::fromStdString(vault.token);
        return !plain.isEmpty();
    }
    QFile file(dir + "/" + name);
    if (name == "room.bin" && !file.exists()) {
        // 1.2 stores the endpoint in the owner's verified invitation and peers in room.plan.
        QFile plan(dir + "/room.plan");
        if (!invite || invite->slot != 11 || !plan.open(QIODevice::ReadOnly) || plan.size() > 4096)
            return false;
        auto legacy = Room::decode(invite->endpoint.toLatin1() + '\n' + plan.readAll(), device());
        if (!legacy || legacy->plan.server != invite->serverKey.toBase64().toStdString() ||
            legacy->plan.port != invite->port)
            return false;
        plain = legacy->encode();
        return true;
    }
    constexpr int n = crypto_secretbox_NONCEBYTES, mac = crypto_secretbox_MACBYTES;
    if (!file.open(QIODevice::ReadOnly) || file.size() <= n + mac || file.size() > 8192) return false;
    const auto blob = file.readAll();
    if (blob.size() <= n + mac) return false;
    QByteArray out(blob.size() - n - mac, 0);
    if (crypto_secretbox_open_easy(buffer(out), bytes(blob) + n, blob.size() - n, bytes(blob),
                                   vault.master.data()))
        return false;
    const auto prefix = name.toUtf8() + '\0';
    if (!out.startsWith(prefix)) return false;
    plain = out.mid(prefix.size());
    return true;
}
