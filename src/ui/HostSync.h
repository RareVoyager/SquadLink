// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include "Model.h"
#include <QObject>
#include <functional>

using RosterReply = std::function<void(QByteArray)>;
using RosterTransport = std::function<void(QObject*, QString, QByteArray, RosterReply)>;
void sendRoster(QObject*, QString, QByteArray, RosterReply);
struct HostSync {
    bool enabled = false;
    std::optional<Room> pin;
    explicit HostSync(const Profile&);
    bool permits(const Room&) const;
    std::optional<Room> response(const QByteArray&, QString&) const;
};
int checkRosterSync(Profile&);
