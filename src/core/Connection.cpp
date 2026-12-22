// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "Connection.h"
#include <QDateTime>
#include <chrono>
#include <system_error>

namespace {
qint64 secondsNow() {
    using namespace std::chrono;
    return duration_cast<seconds>(steady_clock::now().time_since_epoch()).count();
}
QString driverError(unsigned long code) {
    if (code == 5 || code == 1314) return "权限不足，请用管理员身份重新连接。";
    if (code == 5010 || code == 183) return "网卡或路由已存在，请关闭其他实例并检查网段冲突。";
    return QString("Windows 网络错误 %1 · %2")
        .arg(code)
        .arg(QString::fromLocal8Bit(std::system_category().message(int(code)).c_str()).trimmed());
}
} // namespace

unsigned long Driver::start(const Invite& invite, bool relay) {
    const auto ip = squad::ipv4(invite.endpoint.toStdString());
    if (!ip || invite.slot < 11 || invite.slot > 17) return 87;
    return profile.api.start(profile.secret(), invite.serverKey, *ip, invite.port,
                             static_cast<unsigned char>(invite.slot), invite.routes(relay));
}

void Connection::release() {
    if (opened) {
        adapter.stop();
        opened = false;
    }
}
void Connection::cancel() {
    release();
    current = {Stage::Idle, "已断开，临时网卡已释放。"};
}
void Connection::begin(const Invite& config, bool useRelay, qint64 now) {
    if (current.active()) return;
    invite = config;
    relay = useRelay && !config.targets.isEmpty();
    retries = 0;
    attempt(now);
}
void Connection::attempt(qint64 now) {
    const auto rc = adapter.start(invite, relay);
    if (rc) {
        if (rc == 5 || rc == 87 || rc == 1314 || rc == 5010 || rc == 183)
            current = {Stage::Failed, driverError(rc)};
        else
            lost(driverError(rc), now);
        return;
    }
    opened = true;
    due = now + 30;
    current = {Stage::Waiting, "网卡已创建，等待服务器握手…"};
}
void Connection::lost(QString why, qint64 now) {
    release();
    if (retries >= 3) {
        current = {Stage::Failed, why + "，请检查服务器配置及 UDP 端口。"};
        return;
    }
    const int delay = 3 << retries++;
    due = now + delay;
    current = {Stage::Retry, QString("%1 · %2 秒后重连（%3/3）").arg(why).arg(delay).arg(retries)};
}
void Connection::tick(qint64 now, qint64 epoch) {
    if (current.stage == Stage::Retry) {
        if (now >= due) attempt(now);
        return;
    }
    if (!opened) return;
    unsigned long long stamp = 0;
    const auto rc = adapter.query(stamp);
    if (rc) {
        lost(driverError(rc), now);
        return;
    }
    const auto age = epoch - (qint64(stamp / 10000000) - 11644473600LL);
    if (stamp && age >= -5 && age < 180) {
        retries = 0;
        current = {Stage::Online, QString("最近握手 %1 秒前 · %2")
                                      .arg(qMax<qint64>(0, age))
                                      .arg(relay ? "游戏网及指定地址中转" : "仅游戏网段")};
    } else if (current.stage == Stage::Online || now >= due) {
        lost(stamp ? "握手已过期" : "握手超时", now);
    } else
        current.text = QString("等待服务器握手 · 剩余 %1 秒").arg(due - now);
}

Worker::Worker(const Profile& p) : driver(p), link(driver), timer(new QTimer(this)) {
    timer->setInterval(1000);
    connect(timer, &QTimer::timeout, this, [this] {
        link.tick(secondsNow(), QDateTime::currentSecsSinceEpoch());
        publish();
    });
}
void Worker::publish() {
    auto s = link.status();
    if (!s.active()) timer->stop();
    emit changed(int(s.stage), s.text);
}
void Worker::begin(const Invite& config, bool relay) {
    link.begin(config, relay, secondsNow());
    timer->start();
    publish();
}
void Worker::stop() {
    timer->stop();
    link.cancel();
    publish();
}

LinkService::LinkService(const Profile& p) : worker(new Worker(p)) {
    worker->moveToThread(&thread);
    connect(&thread, &QThread::finished, worker, &QObject::deleteLater);
    thread.start();
}
LinkService::~LinkService() {
    disconnect(subscription);
    QMetaObject::invokeMethod(worker, &Worker::stop, Qt::BlockingQueuedConnection);
    thread.quit();
    thread.wait();
}
void LinkService::begin(const Invite& config, bool relay) {
    disconnect(subscription);
    subscription =
        connect(worker, &Worker::changed, this, [this, n = ++generation](int stage, const QString& text) {
            if (n == generation) emit changed(stage, text);
        });
    QMetaObject::invokeMethod(
        worker, [w = worker, config, relay] { w->begin(config, relay); }, Qt::QueuedConnection);
}
void LinkService::stop() {
    disconnect(subscription);
    subscription =
        connect(worker, &Worker::changed, this, [this, n = ++generation](int stage, const QString& text) {
            if (n == generation && stage == int(Stage::Idle)) emit changed(stage, text);
        });
    QMetaObject::invokeMethod(worker, &Worker::stop, Qt::QueuedConnection);
}
