// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include "HostSync.h"
#include <QJsonObject>
#include <QWidget>
#include <functional>
class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;

namespace lobby {
using Result = std::function<void(QJsonObject)>;
using GuestTransport = std::function<void(QObject*, QString, QString, QJsonObject, Result)>;
void post(QObject*, QString, QString, QJsonObject, Result);
void sendAdmin(QObject*, QString, QByteArray, RosterReply);
bool validOrigin(const QString&);
bool validRoom(const QString&);
QString explain(const QString&);
QString checkCode(const QByteArray& device);

struct Directory {
    QString origin, room, signer;
    bool fixed() const { return !room.isEmpty(); }
    QByteArray encode() const;
    static Directory load(const Profile&);
    static Directory fromFile(const QString&);
};

struct JoinPanel : QWidget {
    JoinPanel(Profile&, std::function<bool(QByteArray, QString)> receive, GuestTransport transport = post);
    bool waiting() const { return !ticket.isEmpty(); }
    void showEvent(QShowEvent*) override;

  private:
    Profile& profile;
    GuestTransport send;
    std::function<bool(QByteArray, QString)> receive;
    Directory settings;
    QString ticket;
    QLineEdit *origin, *room, *nickname, *recovery;
    QPushButton *switchDevice, *showRecovery;
    void showAccount();
    QPushButton *fixed, *number, *submit, *cancel, *importTeam;
    QLabel* message;
    QTimer* poll;
    bool busy = false;
    bool pinned = false;
    void mode(bool);
    void refresh();
    void request(const QString&);
    void report(const QString&, bool error = false);
};

struct Action {
    QString room, id, device;
    int slot{};
    bool remove{};
    QString previous{};
};
using ChangeResult = std::function<void(bool, QString)>;
void change(QObject*, Profile&, const Action&, ChangeResult, RosterTransport admin = sendAdmin,
            RosterTransport roster = sendRoster);
void manage(Profile&, QWidget*, RosterTransport admin = sendAdmin, RosterTransport roster = sendRoster);
} // namespace lobby
