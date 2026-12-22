// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "HostSync.h"
#include "RoomService.h"
#include "RosterSync.hpp"
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTimer>

HostSync::HostSync(const Profile& profile) {
    QFile file(profile.dir + "/sync.host");
    const QFileInfo info(file);
    enabled = info.exists() || info.isSymLink();
    if (!enabled || !info.isFile() || info.isSymLink() || info.size() > 1024 ||
        !file.open(QIODevice::ReadOnly))
        return;
    auto r = Room::decode(file.readAll(), profile.device());
    if (r && r->plan.port == 51820 && r->plan.targets.empty() &&
        std::all_of(r->plan.peers.begin() + 1, r->plan.peers.end(),
                    [](const auto& k) { return k.empty(); }))
        pin = std::move(r);
}

bool HostSync::permits(const Room& r) const {
    return pin && pin->endpoint == r.endpoint && squad::sync::sameRoom(pin->plan, r.plan);
}

std::optional<Room> HostSync::response(const QByteArray& data, QString& why) const {
    why = "同步未确认，请检查 SSH 密钥、主机指纹和网络，重试或读取服务器名单。";
    if (!pin) return {};
    if (data == "ERR CONFLICT\n")
        why = "服务器名单已变化，未覆盖。请先读取服务器名单并核对。";
    else if (data == "ERR IDENTITY\n")
        why = "网关或房主身份与服务器不符，已拒绝同步。";
    else if (data == "ERR RESTORED\n")
        why = "网关更新失败，已恢复并核对原名单。";
    else if (data == "ERR RECOVERY\n")
        why = "网关未能确认恢复，请暂停操作并由管理员核对。";
    else if (data == "ERR STATE\n")
        why = "服务器配置与实际状态不一致或不可用，请管理员核对。";
    else if (data == "ERR BUSY\n")
        why = "其他管理员正在更新名单，请稍后重试。";
    else if (data == "ERR INVALID\n")
        why = "服务器拒绝了名单格式，请核对客户端和服务端版本。";
    else if (data.startsWith("OK\n") && data.size() <= 1024) {
        try {
            Room r{squad::sync::parse(data.mid(3).toStdString()), pin->endpoint};
            if (permits(r)) {
                why.clear();
                return r;
            }
        } catch (const std::invalid_argument&) {
        }
        why = "服务器回执与当前房间不符。";
    }
    return {};
}

// Only the local pin supplies a host. No text from a form or invitation is a command.
// OpenSSH reads the existing user's key itself. No agent forwarding or interactive prompts.
static void runHostCommand(QObject* owner, QString host, QByteArray input, RosterReply reply,
                           bool rooms) {
    if (!squad::ipv4(host.toStdString())) {
        reply({});
        return;
    }
#ifdef _WIN32
    const QString ssh = qEnvironmentVariable("SystemRoot") + "/System32/OpenSSH/ssh.exe";
#else
    const QString ssh = "/usr/bin/ssh";
#endif
    auto child = new QProcess(owner);
    auto timer = new QTimer(child);
    timer->setSingleShot(true);
    auto finish = [child, timer, reply = std::move(reply)](QByteArray result) {
        timer->stop();
        child->disconnect();
        child->deleteLater();
        reply(result);
    };
    QObject::connect(timer, &QTimer::timeout, child, [child] { child->kill(); });
    QObject::connect(child, &QProcess::errorOccurred, child, [finish](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) finish({});
    });
    QObject::connect(
        child, &QProcess::finished, child, [child, finish](int code, QProcess::ExitStatus status) {
            finish(!code && status == QProcess::NormalExit ? child->readAllStandardOutput() : QByteArray{});
        });
    QObject::connect(child, &QProcess::started, child, [child, input] {
        child->write(input);
        child->closeWriteChannel();
    });
    timer->start(55000);
    child->start(ssh, {"-F",
                       "none",
                       "-T",
                       "-p",
                       "22",
                       "-i",
                       QDir::homePath() + "/.ssh/id_ed25519",
                       "-o",
                       "IdentitiesOnly=yes",
                       "-o",
                       "PreferredAuthentications=publickey",
                       "-o",
                       "BatchMode=yes",
                       "-o",
                       "StrictHostKeyChecking=yes",
                       "-o",
                       "UpdateHostKeys=no",
                       "-o",
                       "ClearAllForwardings=yes",
                       "-o",
                       "ForwardAgent=no",
                       "-o",
                       "ForwardX11=no",
                       "-o",
                       "ConnectTimeout=10",
                       "-o",
                       "ConnectionAttempts=1",
                       "root@" + host,
                       rooms ? "/opt/squadlink/bin/squadlink-rooms-admin"
                             : "/opt/squadlink/bin/squadlink-sync"});
}

void sendRoster(QObject* owner, QString host, QByteArray input, RosterReply reply) {
    runHostCommand(owner, host, input, std::move(reply), false);
}

void lobby::sendAdmin(QObject* owner, QString host, QByteArray input, RosterReply reply) {
    runHostCommand(owner, host, input, std::move(reply), true);
}

// Read-only diagnostic used to verify installation. Never submits an update.
int checkRosterSync(Profile& profile) {
    HostSync sync(profile);
    QString error;
    auto saved = profile.loadRoom(error);
    if (!saved || !sync.permits(*saved)) return 10;
    QEventLoop loop;
    int result = 11;
    sendRoster(&loop, sync.pin->endpoint, QByteArray::fromStdString(squad::sync::readRequest(saved->plan)),
               [&](QByteArray data) {
                   if (auto current = sync.response(data, error))
                       result = current->encode() == saved->encode() ? 0 : 12;
                   loop.quit();
               });
    loop.exec();
    return result;
}
