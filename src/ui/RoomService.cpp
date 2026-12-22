// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "RoomService.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDialog>
#include <QFile>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QFileDialog>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace lobby {
bool validOrigin(const QString& value) {
    static const QRegularExpression shape(R"(^https://[a-zA-Z0-9.-]+(:[0-9]{1,5})?$)");
    auto url = QUrl(value, QUrl::StrictMode);
    return value.size() <= 255 && shape.match(value).hasMatch() && url.isValid() && !url.host().isEmpty() &&
           url.port(443) > 0;
}
bool validRoom(const QString& code) {
    return code.size() == 6 &&
           std::all_of(code.begin(), code.end(), [](QChar c) { return c >= '0' && c <= '9'; });
}
QString checkCode(const QByteArray& device) {
    return QString::fromLatin1(
        QCryptographicHash::hash(device, QCryptographicHash::Sha256).left(4).toHex().toUpper());
}
QString explain(const QString& code) {
    if (code == "closed")
        return "房间不存在或已暂停申请，请联系房主。";
    if (code == "full")
        return "房间已满，请联系房主释放一个位置。";
    if (code == "busy")
        return "待处理申请已满，请稍后再试。";
    if (code == "conflict")
        return "设备或位置已登记，请刷新名单，或请房主移除旧记录。";
    if (code == "recovery")
        return "恢复码无效或已更新，请确认小队和恢复码。";
    if (code == "missing")
        return "申请已不存在，请刷新后重试。";
    if (code == "invalid")
        return "申请内容无效，请核对房间号、昵称和服务配置。";
    if (code == "database")
        return "房间数据库暂不可用，请联系房主。";
    return "无法确认房间服务的响应，请检查网络和服务配置。";
}

QByteArray Directory::encode() const {
    QJsonObject out{{"server", origin}};
    if (fixed()) {
        out.insert("room", room);
        out.insert("signer", signer);
    }
    return QJsonDocument(out).toJson();
}

Directory Directory::load(const Profile& user) {
    for (const auto& dir : {user.dir, QCoreApplication::applicationDirPath()}) {
        QFile file(dir + "/squadlink-rooms.json");
        if (!file.exists())
            continue;
        return fromFile(file.fileName());
    }
    return {};
}

Directory Directory::fromFile(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 2048)
        return {};
    auto data = QJsonDocument::fromJson(file.readAll()).object();
    Directory d{data["server"].toString(), data["room"].toString(), data["signer"].toString()};
    if (!validOrigin(d.origin))
        return {};
    if (data.contains("room") || data.contains("signer")) {
        const auto raw = QByteArray::fromBase64(d.signer.toLatin1());
        if (!validRoom(d.room) || raw.size() != 32 || raw.toBase64() != d.signer.toLatin1())
            return {};
    }
    return d;
}

// Keep HTTPS and CA checks in the platform curl. Credentials travel over stdin only.
void post(QObject* parent, QString origin, QString action, QJsonObject body, Result reply) {
    if (!validOrigin(origin) || (action != "join" && action != "status" && action != "cancel")) {
        reply({{"error", "invalid"}});
        return;
    }
#ifdef _WIN32
    const auto curl = qEnvironmentVariable("SystemRoot") + "/System32/curl.exe";
#else
    const QString curl = "/usr/bin/curl";
#endif
    auto child = new QProcess(parent);
    auto finish = [child, reply = std::move(reply)](bool ok) {
        child->disconnect();
        child->deleteLater();
        auto bytes = child->readAllStandardOutput();
        auto out = ok && bytes.size() <= 8192 ? QJsonDocument::fromJson(bytes).object() : QJsonObject{};
        reply(out.isEmpty() ? QJsonObject{{"error", "network"}} : out);
    };
    QObject::connect(child, &QProcess::errorOccurred, child, [finish](auto error) {
        if (error == QProcess::FailedToStart)
            finish(false);
    });
    QObject::connect(child, &QProcess::finished, child, [finish](int code, QProcess::ExitStatus status) {
        finish(!code && status == QProcess::NormalExit);
    });
    QObject::connect(child, &QProcess::started, child, [child, body] {
        child->write(QJsonDocument(body).toJson(QJsonDocument::Compact));
        child->closeWriteChannel();
    });
    QObject::connect(child, &QProcess::readyReadStandardOutput, child, [child] {
        if (child->bytesAvailable() > 8192)
            child->kill();
    });
    child->start(curl, {"--disable", "--silent", "--proto", "=https", "--max-time", "12", "--max-filesize",
                        "8192", "--header", "Content-Type: application/json", "--data-binary", "@-",
                        "--url", origin + "/v1/" + action});
}

JoinPanel::JoinPanel(Profile& user, std::function<bool(QByteArray, QString)> callback,
                     GuestTransport transport)
    : profile(user), send(std::move(transport)), receive(std::move(callback)),
      settings(Directory::load(user)) {
    auto column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(11);
    auto tabs = new QHBoxLayout;
    fixed = new QPushButton("固定小队");
    fixed->setObjectName("fixedMode");
    number = new QPushButton("输入房间号");
    number->setObjectName("numberMode");
    for (auto button : {fixed, number}) {
        button->setCheckable(true);
        tabs->addWidget(button);
    }
    fixed->setEnabled(settings.fixed());
    if (!settings.fixed())
        fixed->setToolTip("请使用房主发来的小队配置。");
    column->addLayout(tabs);
    auto field = [column](QString key, QString tip, int size) {
        auto edit = new QLineEdit;
        edit->setObjectName(key);
        edit->setPlaceholderText(tip);
        edit->setMaxLength(size);
        column->addWidget(edit);
        return edit;
    };
    origin = field("roomOrigin", "房主提供的服务地址，如 https://team.example.com", 255);
    origin->setText(settings.origin);
    origin->setVisible(settings.origin.isEmpty());
    room = field("roomNumber", "6 位房间号", 6);
    nickname = field("joinNickname", "输入你的昵称", 24);
    recovery = field("recoveryCode", "粘贴旧电脑保存的 64 位恢复码", 128);
    recovery->setEchoMode(QLineEdit::Password);
    auto accountRow = new QHBoxLayout;
    switchDevice = new QPushButton("换电脑 · 使用恢复码");
    switchDevice->setObjectName("switchDevice");
    switchDevice->setCheckable(true);
    showRecovery = new QPushButton("查看恢复码");
    showRecovery->setObjectName("showRecovery");
    for (auto button : {switchDevice, showRecovery}) {
        button->setCursor(Qt::PointingHandCursor);
        button->setStyleSheet("QPushButton, QPushButton:checked { background:transparent; color:#5746D7;"
                              "border:0; padding:2px 6px; min-height:22px; font-size:13px; }"
                              "QPushButton:hover, QPushButton:focus { background:#f1efff; }");
    }
    accountRow->addWidget(switchDevice);
    accountRow->addWidget(showRecovery);
    column->addLayout(accountRow);
    connect(showRecovery, &QPushButton::clicked, this, [this] { showAccount(); });
    connect(switchDevice, &QPushButton::clicked, this, [this] {
        recovery->clear();
        mode(pinned);
        if (switchDevice->isChecked())
            recovery->setFocus();
    });
    message = new QLabel;
    message->setObjectName("joinStatus");
    message->setTextFormat(Qt::PlainText);
    message->setWordWrap(true);
    column->addWidget(message);
    submit = new QPushButton;
    submit->setObjectName("joinTeam");
    submit->setStyleSheet("QPushButton{background:#5746D7;color:white;min-height:44px;font-size:16px;}"
                          "QPushButton:disabled{background:#d9d7ef;color:#606882;}");
    column->addWidget(submit);
    cancel = new QPushButton("撤回申请");
    cancel->setObjectName("withdrawJoin");
    column->addWidget(cancel);
    importTeam = new QPushButton("导入房主发来的小队配置");
    importTeam->setObjectName("importTeam");
    column->addWidget(importTeam);
    connect(importTeam, &QPushButton::clicked, this, [this] {
        auto file = QFileDialog::getOpenFileName(this, "导入小队配置", {}, "SquadLink (*.json)");
        if (file.isEmpty())
            return;
        auto next = Directory::fromFile(file);
        if (next.origin.isEmpty())
            return report("配置无效，请使用房主导出的 JSON 文件。", true);
        QString summary = "房间服务  " + next.origin;
        if (next.fixed()) {
            Invite owner;
            owner.signer = QByteArray::fromBase64(next.signer.toLatin1());
            summary += "\n房间号  " + next.room + "\n房主指纹\n" + owner.fingerprint();
        }
        if (QMessageBox::question(this, "确认小队配置", summary + "\n\n请通过可信渠道核对后再导入。",
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        if (!writeAtomic(profile.dir + "/squadlink-rooms.json", next.encode()))
            return report("配置保存失败，请检查用户目录。", true);
        recovery->clear();
        settings = next;
        origin->setText(next.origin);
        origin->hide();
        fixed->setToolTip({});
        mode(settings.fixed());
    });
    poll = new QTimer(this);
    poll->setSingleShot(true);
    connect(fixed, &QPushButton::clicked, this, [this] { mode(true); });
    connect(number, &QPushButton::clicked, this, [this] { mode(false); });
    connect(nickname, &QLineEdit::returnPressed, submit, &QPushButton::click);
    connect(recovery, &QLineEdit::returnPressed, submit, &QPushButton::click);
    connect(submit, &QPushButton::clicked, this, [this] { request(waiting() ? "status" : "join"); });
    connect(cancel, &QPushButton::clicked, this, [this] { request("cancel"); });
    connect(poll, &QTimer::timeout, this, [this] {
        if (isVisible() && waiting())
            request("status");
    });
    mode(settings.fixed());
    // A restart may interrupt the wait, including an already successful submission.
    const auto saved = QJsonDocument::fromJson(profile.pendingJoin()).object();
    if (saved["until"].toDouble() > QDateTime::currentSecsSinceEpoch() &&
        saved["ticket"].toString().size() == 64 && validOrigin(saved["server"].toString()) &&
        validRoom(saved["room"].toString())) {
        mode(saved["fixed"].toBool() && settings.fixed() && saved["room"].toString() == settings.room &&
             saved["server"].toString() == settings.origin &&
             saved["signer"].toString() == settings.signer);
        origin->setText(saved["server"].toString());
        origin->setVisible(origin->text() != settings.origin);
        room->setText(saved["room"].toString());
        nickname->setText(saved["nickname"].toString());
        switchDevice->setChecked(saved["rebind"].toBool());
        ticket = saved["ticket"].toString();
        refresh();
        report("已恢复上次申请，正在查询审批进度。");
    }
}

void JoinPanel::showAccount() {
    auto saved = profile.account();
    if (!saved)
        return report("当前邀请没有关联的恢复码。", true);
    QDialog dialog(this);
    dialog.setWindowTitle("我的小队账号");
    dialog.setMinimumWidth(420);
    auto column = new QVBoxLayout(&dialog);
    auto info =
        new QLabel(QString("账号 %1　·　房间 %2\n%3").arg(saved->userId, saved->room, saved->origin));
    info->setTextFormat(Qt::PlainText);
    column->addWidget(info);
    auto code = new QLineEdit(saved->recovery);
    code->setObjectName("savedRecovery");
    code->setReadOnly(true);
    column->addWidget(code);
    auto warning =
        new QLabel("请将恢复码保存到密码管理器，不要发给他人。换电脑时需要房主同意，换绑后请重新备份。");
    warning->setWordWrap(true);
    column->addWidget(warning);
    auto close = new QPushButton("关闭");
    connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    column->addWidget(close);
    code->selectAll();
    dialog.exec();
}

void JoinPanel::mode(bool pin) {
    pinned = pin;
    if (pin)
        origin->setText(settings.origin);
    fixed->setChecked(pin);
    number->setChecked(!pin);
    room->setVisible(!pin);
    if (switchDevice->isChecked())
        report("请核对服务地址。房主同意后保留原昵称和位置，旧电脑会断开。");
    else
        report(pin ? "输入昵称即可申请，房主同意后会记住这台设备。"
                   : "输入房主发来的 6 位房间号，游戏大厅码请在游戏内使用。");
    refresh();
}
void JoinPanel::showEvent(QShowEvent* e) {
    QWidget::showEvent(e);
    refresh();
    if (waiting() && !busy)
        poll->start(100);
}
void JoinPanel::refresh() {
    bool editable = !busy && !waiting();
    fixed->setEnabled(editable && settings.fixed());
    number->setEnabled(editable);
    importTeam->setVisible(editable && !pinned);
    const bool change = switchDevice->isChecked();
    switchDevice->setVisible(editable);
    switchDevice->setText(change ? "返回首次加入" : "换电脑 · 使用恢复码");
    showRecovery->setVisible(editable && profile.account().has_value());
    nickname->setVisible(!change);
    recovery->setVisible(change && editable);
    origin->setVisible(settings.origin.isEmpty() || origin->text() != settings.origin || change);
    origin->setReadOnly(!editable || (pinned && !settings.origin.isEmpty()));
    for (auto edit : {room, nickname, recovery})
        edit->setReadOnly(!editable);
    submit->setEnabled(!busy);
    submit->setText(busy        ? "请稍候…"
                    : waiting() ? "刷新申请进度"
                    : change    ? "申请换绑到这台电脑"
                    : pinned    ? "加入小队"
                                : "申请加入房间");
    cancel->setVisible(waiting());
    cancel->setEnabled(!busy);
}
void JoinPanel::report(const QString& text, bool error) {
    message->setText(text);
    message->setStyleSheet(error ? "color:#a33244;" : "color:#505e80;");
}

void JoinPanel::request(const QString& action) {
    if (busy)
        return;
    poll->stop();
    QJsonObject payload;
    auto url = origin->text().trimmed();
    auto code = pinned ? settings.room : room->text().trimmed();
    if (action == "join") {
        const bool change = switchDevice->isChecked();
        const auto previous = recovery->text().trimmed().toLower();
        if (change && !QRegularExpression("^[0-9a-f]{64}$").match(previous).hasMatch())
            return report("请粘贴完整的 64 位恢复码。", true);
        if (!validOrigin(url))
            return report("请填写完整的 HTTPS 服务地址，不需要路径。", true);
        if (!validRoom(code))
            return report("房间号为 6 位数字。", true);
        const auto name = nickname->text().trimmed();
        if (!change && (name.isEmpty() || name.contains(QRegularExpression("[\\p{Cc}\\p{Cf}]"))))
            return report("请输入有效的昵称。", true);
        std::array<quint32, 8> random{};
        QRandomGenerator::system()->generate(random.begin(), random.end());
        ticket = QString::fromLatin1(
            QByteArray(reinterpret_cast<const char*>(random.data()), sizeof random).toHex());
        payload = {{"room", code}, {"device", QString::fromLatin1(profile.device())}};
        if (!change)
            payload.insert("nickname", name);
        auto pending = payload;
        pending.insert("rebind", change);
        pending.insert("ticket", ticket);
        pending.insert("server", url);
        pending.insert("fixed", pinned);
        pending.insert("signer", settings.signer);
        pending.insert("until", QDateTime::currentSecsSinceEpoch() + 2400);
        if (!profile.savePendingJoin(QJsonDocument(pending).toJson(QJsonDocument::Compact))) {
            ticket.clear();
            return report("无法加密保存申请，请检查用户目录。", true);
        }
        if (change) {
            payload.insert("recovery", previous);
            recovery->clear();
        }
    }
    payload.insert("ticket", ticket);
    busy = true;
    refresh();
    send(this, url, action, payload, [this, action, url, code](QJsonObject reply) {
        busy = false;
        const auto state = reply["state"].toString();
        const auto error = reply["error"].toString();
        if (action == "cancel" && state != "cancelled" && state != "rejected") {
            poll->stop();
            if (QMessageBox::question(
                    this, "停止等待", "不能确认服务端已撤回。仅停止本机等待吗？已获批的设备请由房主移除。",
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes) {
                ticket.clear();
                profile.savePendingJoin({});
                report("已停止本机等待，请联系房主确认申请状态。");
            } else
                poll->start(4000);
            return refresh();
        }
        if (state == "pending" || error == "network" || error == "database" || reply.isEmpty()) {
            report(state == "pending" ? "等待房主同意。请与房主核对设备标识 " + checkCode(profile.device())
                                      : "暂时无法确认，稍后自动重试。");
            poll->start(state == "pending" ? 4000 : 8000);
            return refresh();
        }
        if (state == "approved") {
            const auto recoveryCode = reply["recovery"].toString();
            const auto userId = reply["user_id"].toString();
            if ((reply.contains("recovery") || reply.contains("user_id")) &&
                (!QRegularExpression("^[0-9a-f]{64}$").match(recoveryCode).hasMatch() ||
                 !QRegularExpression("^[0-9]{1,20}$").match(userId).hasMatch())) {
                report("账号信息不完整，请刷新重试。", true);
                return refresh();
            }
            report("房主已同意，请核对专属邀请。");
            if (!isVisible() ||
                !receive(reply["invite"].toString().toLatin1(), pinned ? settings.signer : QString{}))
                return refresh();
            if (!recoveryCode.isEmpty() && !profile.saveAccount({userId, url, code, recoveryCode})) {
                QMessageBox::warning(this, "账号保存失败",
                                     "邀请已保存。请在「管理邀请」刷新申请进度，重新保存恢复码。");
                return refresh();
            }
            switchDevice->setChecked(false);
        }
        ticket.clear();
        profile.savePendingJoin({});
        refresh();
        if (state == "approved")
            return;
        if (state == "rejected")
            report("房主已拒绝本次申请。", true);
        else if (state == "cancelled")
            report("申请已撤回。");
        else if (state == "removed" || state == "removing")
            report("该设备已被移除。", true);
        else if (state == "expired")
            report("申请或邀请已过期，请联系房主。", true);
        else
            report(explain(error), true);
    });
}
} // namespace lobby
