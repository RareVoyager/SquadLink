// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "Model.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <wincrypt.h>
#include <bcrypt.h>
#endif

namespace {
QByteArray digest(const QByteArray& data) {
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256);
}
constexpr auto urlOptions = QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals;
constexpr auto strict = QByteArray::AbortOnBase64DecodingErrors;
QByteArray message(const QByteArrayList& fields) {
    return "SquadLink/1|" + fields.mid(0, 6).join('|') + "|" + fields[8];
}
QStringList addresses(const squad::Plan& plan) {
    QStringList out;
    for (auto& s : plan.targets)
        out << QString::fromStdString(s);
    return out;
}
bool validEndpoint(const QString& endpoint) {
    auto ip = squad::ipv4(endpoint.toStdString());
    return ip && (*ip)[0] && (*ip)[0] < 224 && (*ip)[0] != 127 && !endpoint.startsWith("10.77.48.") &&
           !endpoint.startsWith("169.254.");
}
} // namespace

QString Invite::fingerprint() const {
    return QString::fromLatin1(digest(signer).left(16).toHex(':').toUpper());
}

QByteArray Invite::routes(bool enabled) const {
    QByteArray result;
    if (enabled)
        for (auto& target : targets) {
            auto ip = squad::ipv4(target.toStdString());
            if (!ip) return {};
            result.append(reinterpret_cast<const char*>(ip->data()), 4);
        }
    return result;
}

std::optional<Invite> Invite::parse(const Native& api, const QByteArray& token, const QByteArray& device,
                                    QString& error) {
    error = "邀请格式不正确，请粘贴完整的 PL1. 邀请。";
    if (token.size() > 2048 || !token.startsWith("PL1.")) return {};
    auto data = QByteArray::fromBase64(token.mid(4), QByteArray::Base64UrlEncoding | strict);
    if (data.size() < 100 || data.toBase64(urlOptions) != token.mid(4)) return {};
    error = "邀请内容损坏，请重新复制。";
    auto raw = data.chopped(8);
    if (digest(raw).left(8) != data.right(8)) return {};
    auto f = raw.split('|');
    if (f.size() != 9) return {};
    error = "该邀请绑定的是另一台设备，请将本机设备码发给房主。";
    if (f[0] != device || !squad::publicKey(device.toStdString())) return {};
    error = "仅支持本版房主签发的邀请，请核对签名或重新签发。";
    auto signer = QByteArray::fromBase64(f[6], strict);
    auto sig = QByteArray::fromBase64(f[7], strict);
    if (signer.toBase64() != f[6] || sig.toBase64() != f[7] || !api.verify(signer, message(f), sig))
        return {};
    error = "邀请中的服务器、成员地址或中转列表不合法。";
    auto slot = squad::decimal(f[4].toStdString(), 17).value_or(0);
    if (slot < 11 || f[5] != "11") return {};
    Room r;
    r.endpoint = QString::fromLatin1(f[2]);
    r.plan.server = f[1].toStdString();
    r.plan.peers[0] = device.toStdString();
    r.plan.port = squad::decimal(f[3].toStdString(), 65535).value_or(0);
    if (!f[8].isEmpty())
        for (auto& t : f[8].split(','))
            r.plan.targets.push_back(t.toStdString());
    if (!r.valid(error)) return {};
    error.clear();
    return Invite{r.endpoint, static_cast<unsigned short>(r.plan.port),
                  int(slot),  QByteArray::fromBase64(f[1], strict),
                  signer,     addresses(r.plan)};
}

bool Room::valid(QString& error) const {
    if (!validEndpoint(endpoint)) {
        error = "请填写可达的服务器 IPv4，不能使用游戏网段或回环地址。";
        return false;
    }
    if (addresses(plan).contains(endpoint)) {
        error = "中转目标不能包含服务器自身的地址。";
        return false;
    }
    try {
        plan.validate();
    } catch (const std::invalid_argument&) {
        error = "请检查公钥、设备码和地址。成员不能重复，中转仅允许最多 4 个不同的公网 IPv4。";
        return false;
    }
    error.clear();
    return true;
}

QByteArray Room::issue(const Native& api, const QByteArray& seed, int slot) const {
    QString error;
    if (!valid(error) || slot < 11 || slot > 17 || plan.peers[slot - 11].empty()) return {};
    QByteArrayList fields{QByteArray::fromStdString(plan.peers[slot - 11]),
                          QByteArray::fromStdString(plan.server),
                          endpoint.toLatin1(),
                          QByteArray::number(plan.port),
                          QByteArray::number(slot),
                          "11",
                          {},
                          {},
                          addresses(plan).join(',').toLatin1()};
    QByteArray id, sig;
    if (!api.sign(seed, message(fields), id, sig)) return {};
    fields[6] = id.toBase64();
    fields[7] = sig.toBase64();
    auto raw = fields.join('|');
    return "PL1." + (raw + digest(raw).left(8)).toBase64(urlOptions);
}

QByteArray Room::encode() const {
    return endpoint.toLatin1() + '\n' + QByteArray::fromStdString(plan.encode());
}
std::optional<Room> Room::decode(const QByteArray& data, const QByteArray& owner) {
    auto i = data.indexOf('\n');
    if (i < 1 || data.size() > 4096) return {};
    try {
        std::istringstream input(data.mid(i + 1).toStdString());
        Room r{squad::Plan::parse(input), QString::fromLatin1(data.left(i))};
        QString error;
        if (r.valid(error) && r.plan.peers.front() == owner.toStdString()) return r;
    } catch (const std::invalid_argument&) {
    }
    return {};
}

QString localFolder() { return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation); }

bool writeAtomic(const QString& path, const QByteArray& data) {
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit();
}

#ifdef _WIN32
Profile::Profile(const Native& native, QString folder) : api(native), dir(std::move(folder)) {}


bool Profile::exists(const QString& name) const { return QFile::exists(dir + "/" + name); }

bool Profile::save(const QString& name, const QByteArray& plain) const {
    DATA_BLOB in{DWORD(plain.size()), (BYTE*)plain.constData()}, out{};
    QByteArray label = ("SquadLink/1/" + name).toUtf8();
    DATA_BLOB entropy{DWORD(label.size()), reinterpret_cast<BYTE*>(label.data())};
    if (!CryptProtectData(&in, L"SquadLink", &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
        return false;
    const bool ok = writeAtomic(
        dir + "/" + name, QByteArray::fromRawData(reinterpret_cast<const char*>(out.pbData), out.cbData));
    LocalFree(out.pbData);
    return ok;
}

bool Profile::read(const QString& name, QByteArray& plain) const {
    QFile file(dir + "/" + name);
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > 16384) return false;
    auto encrypted = file.readAll();
    DATA_BLOB in{DWORD(encrypted.size()), reinterpret_cast<BYTE*>(encrypted.data())}, out{};
    QByteArray label = ("SquadLink/1/" + name).toUtf8();
    DATA_BLOB entropy{DWORD(label.size()), reinterpret_cast<BYTE*>(label.data())};
    if (!CryptUnprotectData(&in, nullptr, &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
        return false;
    plain = QByteArray(reinterpret_cast<const char*>(out.pbData), out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return true;
}

#endif
Profile::~Profile() { wipe(key); }

bool Profile::initialize(QString& error) {
    error = "无法打开本机身份，已保留原文件。请检查当前账号和配置目录。";
    if (!api.ready() || dir.isEmpty() || !QDir().mkpath(dir)) return false;
    if (exists("device.bin")) {
        if (!read("device.bin", key) || key.size() != 32) return false;
    } else {
        if (exists("invite.bin") || exists("room.bin") || exists("owner.bin")) return false;
        key = api.newKey();
        if (key.size() != 32 || !save("device.bin", key)) return false;
    }
    code = api.publicCode(key);
    if (code.isEmpty()) return false;
    QByteArray data;
    if (exists("invite.bin")) {
        if (!read("invite.bin", data))
            warning = "本地邀请无法解密，请重新导入。";
        else
            invite = Invite::parse(api, data, code, warning);
    }
    if (read("choice.bin", data) && data.size() == 1 && games::find(quint8(data[0])))
        game = quint8(data[0]);
    error.clear();
    return true;
}

bool Profile::accept(const QByteArray& token, QString& error) {
    auto candidate = Invite::parse(api, token, code, error);
    if (!candidate) return false;
    if (!save("invite.bin", token)) {
        error = "无法保存邀请，原邀请未变。";
        return false;
    }
    invite = candidate;
    warning.clear();
    return true;
}

QByteArray Profile::pendingJoin() const {
    QByteArray out;
    return read("join.bin", out) ? out : QByteArray{};
}
bool Profile::savePendingJoin(const QByteArray& data) {
    return save("join.bin", data.isEmpty() ? QByteArray("{}") : data);
}

// Bind the recovery record to the currently verified invitation and device.
// Switching to an unrelated manually imported room must not show its predecessor's code.
std::optional<RoomAccount> Profile::account() const {
    QByteArray data;
    if (!invite || !read("account.bin", data)) return {};
    auto json = QJsonDocument::fromJson(data).object();
    if (json["key"].toString().toLatin1() != device() ||
        json["signer"].toString().toLatin1() != invite->signer.toBase64() ||
        json["server"].toString().toLatin1() != invite->serverKey.toBase64() ||
        json["slot"].toInt() != invite->slot) return {};
    return RoomAccount{json["user_id"].toString(), json["origin"].toString(), json["room"].toString(),
                       json["recovery"].toString()};
}

bool Profile::saveAccount(const RoomAccount& account) {
    if (!invite || invite->slot == 11 || account.recovery.size() != 64 || account.userId.isEmpty())
        return false;
    QJsonObject json{{"user_id", account.userId}, {"origin", account.origin}, {"room", account.room},
                     {"recovery", account.recovery}, {"key", QString::fromLatin1(device())},
                     {"server", QString::fromLatin1(invite->serverKey.toBase64())},
                     {"signer", QString::fromLatin1(invite->signer.toBase64())}, {"slot", invite->slot}};
    return save("account.bin", QJsonDocument(json).toJson(QJsonDocument::Compact));
}

bool Profile::saveGame(int choice) {
    if (!games::find(choice) || !save("choice.bin", QByteArray(1, char(choice)))) return false;
    game = choice;
    return true;
}

bool Profile::saveRoom(const Room& room, QString& error) {
    if (!room.valid(error)) return false;
    if (room.plan.peers.front() != code.toStdString() || !save("room.bin", room.encode())) {
        error = "无法保存房主配置。";
        return false;
    }
    return true;
}

std::optional<Room> Profile::loadRoom(QString& error) const {
    error.clear();
    if (!exists("room.bin")) return {};
    QByteArray data;
    if (read("room.bin", data)) {
        if (auto r = Room::decode(data, code)) return r;
    }
    error = "房主配置无法解密或损坏，原文件已保留。";
    return {};
}

QByteArray Profile::issue(const Room& room, int slot, QString& error) {
    if (!room.valid(error)) return {};
    error = "无法读取房主签名身份，或该位置没有成员。";
    if (room.plan.peers.front() != code.toStdString()) return {};
    QByteArray seed;
    if (exists("owner.bin")) {
        if (!read("owner.bin", seed) || seed.size() != 32) {
            wipe(seed);
            return {};
        }
    } else {
#ifdef _WIN32
        seed.resize(32);
        if (BCryptGenRandom(nullptr, reinterpret_cast<BYTE*>(seed.data()), 32,
                            BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0 ||
            !save("owner.bin", seed)) {
            wipe(seed);
            return {};
        }
#else
        return {};
#endif
    }
    auto token = room.issue(api, seed, slot);
    wipe(seed);
    if (!token.isEmpty()) error.clear();
    return token;
}
