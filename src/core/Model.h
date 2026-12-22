// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include "Native.h"
#include "Games.h"
#include "Plan.hpp"
#include <QStringList>
#include <optional>

struct Invite {
    QString endpoint;
    unsigned short port{};
    int slot{};
    QByteArray serverKey;
    QByteArray signer;
    QStringList targets;
    QString address() const { return QString("10.77.48.%1").arg(slot); }
    QString fingerprint() const;
    QByteArray routes(bool enabled) const;
    static std::optional<Invite> parse(const Native&, const QByteArray& token, const QByteArray& device,
                                       QString& error);
};

struct Room {
    squad::Plan plan;
    QString endpoint;
    bool valid(QString& error) const;
    QByteArray issue(const Native&, const QByteArray& seed, int slot) const;
    QByteArray encode() const;
    static std::optional<Room> decode(const QByteArray& data, const QByteArray& owner);
};

namespace squad::desktop { struct Vault; }

struct RoomAccount {
    QString userId, origin, room, recovery;
};

class Profile {
public:
#ifdef _WIN32
    explicit Profile(const Native& api, QString dir);
#else
    Profile(const Native& api, squad::desktop::Vault& unlocked);
    squad::desktop::Vault& desktopVault() const { return vault; }
#endif
    Profile(const Profile&) = delete;
    Profile& operator=(const Profile&) = delete;
    ~Profile();
    bool initialize(QString& error);
    bool accept(const QByteArray& token, QString& error);
    bool saveGame(int choice);
    QByteArray pendingJoin() const;
    bool savePendingJoin(const QByteArray&);
    std::optional<RoomAccount> account() const;
    bool saveAccount(const RoomAccount&);
    bool saveRoom(const Room& room, QString& error);
    QByteArray issue(const Room& room, int slot, QString& error);
    std::optional<Room> loadRoom(QString& error) const;
    const QByteArray& secret() const { return key; }
    const QByteArray& device() const { return code; }
    const Native& api;
    const QString dir;
    std::optional<Invite> invite;
    int game = static_cast<int>(games::defaultId);
    const games::Game& selectedGame() const {
        if (auto current = games::find(game)) return *current;
        return *games::find(static_cast<int>(games::defaultId));
    }
    QString warning;

private:
#ifndef _WIN32
    squad::desktop::Vault& vault;
#endif
    QByteArray key, code;
    bool save(const QString& name, const QByteArray& plain) const;
    bool read(const QString& name, QByteArray& plain) const;
    bool exists(const QString& name) const;
};

bool writeAtomic(const QString& path, const QByteArray& data);
QString localFolder();
