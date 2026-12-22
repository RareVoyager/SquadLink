// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "Window.h"
#include "RosterSync.hpp"
#include <QApplication>
#include <QClipboard>
#include <QDialog>
#include <QFile>
#include <QFileDialog>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QStandardPaths>
#include <QVBoxLayout>

namespace {
class HostDialog final : public QDialog {
    Profile& profile;
    HostSync sync;
    RosterTransport transport;
    std::optional<Room> baseline;
    bool pending = false;
    void done(int result) override {
        if (!pending) QDialog::done(result);
    }
    void busy(bool active);
    void publish(const Room&, int, const QByteArray&, const QString&);
    void readServer();
    void setMembers(const Room&);
    QLineEdit *endpoint, *server, *targets;
    QSpinBox* port;
    std::array<QLineEdit*, 7> members{};
    QLabel *note, *identity;
    void notice(const QString& text, bool error = false);
    std::optional<Room> collect();
    void copyFor(int slot);
    void exportPlan(bool config);
    void useRoom();

  public:
    HostDialog(Profile&, const std::optional<Room>&, QWidget*, RosterTransport);
};

HostDialog::HostDialog(Profile& p, const std::optional<Room>& saved, QWidget* parent,
                       RosterTransport submit)
    : QDialog(parent), profile(p), sync(p), transport(std::move(submit)),
      baseline(saved ? saved : sync.pin) {
    setObjectName("owner");
    setWindowTitle("房主管理 · SquadLink");
    setMinimumWidth(638);
    auto root = new QVBoxLayout(this);
    root->setContentsMargins(23, 19, 23, 19);
    root->setSpacing(9);
    auto title = new QLabel(sync.enabled ? "管理游戏网  ·  自动同步" : "管理游戏网");
    title->setObjectName("heading");
    root->addWidget(title);
    auto form = new QGridLayout;
    endpoint = new QLineEdit;
    endpoint->setObjectName("endpoint");
    endpoint->setPlaceholderText("服务器 IPv4");
    port = new QSpinBox;
    port->setRange(1, 65535);
    port->setPrefix("UDP  ");
    port->setValue(51820);
    form->addWidget(new QLabel("服务器"), 0, 0);
    form->addWidget(endpoint, 0, 1);
    form->addWidget(port, 0, 2);
    server = new QLineEdit;
    server->setObjectName("publicKey");
    server->setPlaceholderText("服务器 WireGuard 公钥（不要填写私钥）");
    targets = new QLineEdit;
    targets->setObjectName("targets");
    targets->setPlaceholderText("可选，最多 4 个公网 IPv4，用逗号分隔");
    form->addWidget(new QLabel("公钥"), 1, 0);
    form->addWidget(server, 1, 1, 1, 2);
    form->addWidget(new QLabel("中转地址"), 2, 0);
    form->addWidget(targets, 2, 1, 1, 2);
    form->setColumnStretch(1, 1);
    root->addLayout(form);
    auto help =
        new QLabel(sync.enabled ? "成员  /  共 7 个位置　　清空设备码后保存即可移除，提交前会请你确认。"
                                : "成员  /  共 7 个位置　　清空设备码并重新部署配置可移除成员");
    help->setObjectName("muted");
    root->addWidget(help);
    auto rows = new QGridLayout;
    rows->setVerticalSpacing(5);
    rows->setColumnStretch(1, 1);
    for (int i = 0; i < 7; ++i) {
        rows->addWidget(new QLabel(i ? QString("好友 %1  ·  .%2").arg(i).arg(i + 11) : "房主  ·  .11"), i,
                        0);
        auto input = members[i] = new QLineEdit;
        input->setObjectName(QString("member%1").arg(i + 11));
        input->setPlaceholderText("粘贴好友设备码");
        input->setClearButtonEnabled(i != 0);
        input->setReadOnly(i == 0);
        rows->addWidget(input, i, 1);
        auto copy = new QPushButton(i ? "复制邀请" : "本机");
        copy->setObjectName(QString("issue%1").arg(i + 11));
        copy->setEnabled(i != 0);
        connect(copy, &QPushButton::clicked, this, [this, i] { copyFor(11 + i); });
        rows->addWidget(copy, i, 2);
    }
    root->addLayout(rows);
    members[0]->setText(QString::fromLatin1(p.device()));
    if (saved) {
        endpoint->setText(saved->endpoint);
        port->setValue(static_cast<int>(saved->plan.port));
        server->setText(QString::fromStdString(saved->plan.server));
        QStringList ips;
        for (auto& s : saved->plan.targets)
            ips << QString::fromStdString(s);
        targets->setText(ips.join(", "));
        for (int i = 1; i < 7; ++i)
            members[i]->setText(QString::fromStdString(saved->plan.peers[i]));
    } else {
        QFile hint(profile.dir + "/endpoint.txt");
        if (hint.open(QIODevice::ReadOnly)) {
            const auto address = hint.read(64).trimmed();
            if (squad::ipv4(address.toStdString())) endpoint->setText(QString::fromLatin1(address));
        }
    }
    identity = new QLabel("首次签发时生成房主指纹，请通过可信渠道与好友核对。");
    identity->setObjectName("muted");
    identity->setTextInteractionFlags(Qt::TextSelectableByMouse);
    root->addWidget(identity);
    note = new QLabel;
    note->setObjectName("syncNotice");
    note->setWordWrap(true);
    note->setMinimumHeight(36);
    root->addWidget(note);
    notice("复制邀请、导出或使用房间都会保存名单。修改后需将新配置部署到服务器。");
    auto actions = new QHBoxLayout;
    auto plan = new QPushButton("导出名单");
    auto config = new QPushButton("导出服务器配置");
    auto use = new QPushButton("保存并使用此房间");
    use->setObjectName("go");
    connect(plan, &QPushButton::clicked, this, [this] { exportPlan(false); });
    connect(config, &QPushButton::clicked, this, [this] { exportPlan(true); });
    connect(use, &QPushButton::clicked, this, [this] { useRoom(); });
    actions->addWidget(plan);
    actions->addWidget(config);
    if (sync.enabled) {
        auto read = new QPushButton("读取服务器名单");
        read->setObjectName("readRoster");
        connect(read, &QPushButton::clicked, this, [this] { readServer(); });
        actions->addWidget(read);
        if (sync.pin) {
            setMembers(saved && sync.permits(*saved) ? *saved : *sync.pin);
            endpoint->setReadOnly(true);
            port->setEnabled(false);
            server->setReadOnly(true);
            targets->setEnabled(false);
            notice(saved && !sync.permits(*saved)
                       ? "本机房间与同步设置不符，请先读取服务器名单。"
                       : "复制邀请或保存时自动同步整份名单。服务器确认生效后才会复制邀请。");
        } else {
            read->setEnabled(false);
            use->setEnabled(false);
            notice("本机同步设置异常或房主身份不符，已停止自动同步。", true);
        }
    }
    actions->addStretch();
    actions->addWidget(use);
    root->addLayout(actions);
    if (saved) {
        QString error;
        auto own = profile.issue(*saved, 11, error);
        if (auto v = Invite::parse(profile.api, own, p.device(), error))
            identity->setText("房主指纹  " + v->fingerprint());
        else
            notice(error, true);
    }
}

void HostDialog::notice(const QString& text, bool error) {
    note->setStyleSheet(error ? "color:#a33244;" : "color:#505e80;");
    note->setText(text);
}

std::optional<Room> HostDialog::collect() {
    Room r;
    r.endpoint = endpoint->text().trimmed();
    r.plan.server = server->text().trimmed().toStdString();
    r.plan.port = port->value();
    for (int i = 0; i < 7; ++i)
        r.plan.peers[i] = members[i]->text().trimmed().toStdString();
    for (auto& s : targets->text().split(QRegularExpression("[,，\\s]+"), Qt::SkipEmptyParts))
        r.plan.targets.push_back(s.toStdString());
    QString error;
    if (!r.valid(error)) {
        notice(error, true);
        return {};
    }
    return r;
}

void HostDialog::copyFor(int slot) {
    auto r = collect();
    if (!r) return;
    if (r->plan.peers[slot - 11].empty()) {
        notice("请先填写该位置的设备码。", true);
        return;
    }
    QString error;
    auto token = profile.issue(*r, slot, error);
    if (token.isEmpty()) {
        notice(error, true);
        return;
    }
    auto check =
        Invite::parse(profile.api, token, QByteArray::fromStdString(r->plan.peers[slot - 11]), error);
    if (!check) {
        notice(error, true);
        return;
    }
    publish(*r, slot, token, check->fingerprint());
}

void HostDialog::setMembers(const Room& r) {
    endpoint->setText(r.endpoint);
    port->setValue(static_cast<int>(r.plan.port));
    server->setText(QString::fromStdString(r.plan.server));
    targets->clear();
    for (int i = 1; i < 7; ++i)
        members[i]->setText(QString::fromStdString(r.plan.peers[i]));
}

void HostDialog::busy(bool active) {
    pending = active;
    setEnabled(!active);
    if (active) notice("正在通过 SSH 核对服务器名单，请稍候…");
}

void HostDialog::readServer() {
    if (pending || !sync.pin) return;
    if (QMessageBox::question(this, "读取服务器名单",
                              "将用服务器的名单替换本机房间名单和未保存的编辑，不会修改服务器。继续吗？",
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    busy(true);
    transport(this, sync.pin->endpoint, QByteArray::fromStdString(squad::sync::readRequest(sync.pin->plan)),
              [this](QByteArray response) {
                  busy(false);
                  QString error;
                  const auto room = sync.response(response, error);
                  if (!room || !profile.saveRoom(*room, error)) {
                      notice(error, true);
                      return;
                  }
                  baseline = room;
                  setMembers(*room);
                  notice("已读取并保存服务器名单，请核对各位置。");
              });
}

void HostDialog::publish(const Room& r, int slot, const QByteArray& token, const QString& fingerprint) {
    if (pending) return;
    auto complete = [this, r, slot, token, fingerprint] {
        QString error;
        if (!profile.saveRoom(r, error)) {
            notice(sync.enabled ? "服务器已同步，本机保存失败。请先读取服务器名单。" : error, true);
            return;
        }
        baseline = r;
        if (slot == 11) {
            if (!profile.accept(token, error)) {
                notice(error, true);
                return;
            }
            accept();
            return;
        }
        identity->setText("房主指纹  " + fingerprint);
        QApplication::clipboard()->setText(QString::fromLatin1(token));
        notice((sync.enabled ? QString("服务器已同步，已复制 .%1 的专属邀请。")
                             : QString("已复制 .%1 的专属邀请。新成员需在服务器更新配置后才能联机。"))
                   .arg(slot));
    };
    if (!sync.enabled) {
        complete();
        return;
    }
    if (!baseline || !sync.permits(*baseline) || !sync.permits(r)) {
        notice("房主或网关与同步设置不符，未发送。请核对本机设置或读取服务器名单。", true);
        return;
    }
    QStringList changes;
    bool confirm = false;
    for (int i = 1; i < 7; ++i) {
        const auto& old = baseline->plan.peers[i];
        const auto& key = r.plan.peers[i];
        if (old == key) continue;
        confirm |= !old.empty() || (slot != 11 && slot != i + 11);
        changes << QString("%1  10.77.48.%2")
                       .arg(key.empty()   ? "移除"
                            : old.empty() ? "新增"
                                          : "替换")
                       .arg(i + 11);
    }
    if (confirm &&
        QMessageBox::question(this, "确认同步成员",
                              "以下变更会立即生效，移除或替换的设备将失去访问权限。\n\n" +
                                  changes.join("\n") + "\n\n继续同步吗？",
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    busy(true);
    auto payload = QByteArray::fromStdString(squad::sync::request(baseline->plan, r.plan));
    transport(this, sync.pin->endpoint, payload, [this, r, complete](QByteArray response) {
        busy(false);
        QString error;
        const auto actual = sync.response(response, error);
        if (!actual || actual->encode() != r.encode()) {
            notice(error.isEmpty() ? "服务器返回的名单不一致，请读取服务器名单再核对。" : error, true);
            return;
        }
        complete();
    });
}

void HostDialog::exportPlan(bool config) {
    auto r = collect();
    if (!r) return;
    auto filename =
        QFileDialog::getSaveFileName(this, "保存到本机",
                                     QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) +
                                         (config ? "/squadlink.conf" : "/room.plan"),
                                     config ? "WireGuard 配置 (*.conf)" : "SquadLink 名单 (*.plan)");
    if (filename.isEmpty()) return;
    QString error;
    if (!sync.enabled && !profile.saveRoom(*r, error)) {
        notice(error, true);
        return;
    }
    if (!writeAtomic(filename, QByteArray::fromStdString(config ? r->plan.config() : r->plan.encode())))
        notice("写入失败，请检查文件权限。", true);
    else
        notice(sync.enabled ? "仅导出到本机，未修改服务器。"
                            : "已导出到本机，不含私钥。请按部署说明在服务器上应用配置。");
}

void HostDialog::useRoom() {
    auto r = collect();
    if (!r) return;
    QString error;
    auto token = profile.issue(*r, 11, error);
    if (token.isEmpty()) {
        notice(error, true);
        return;
    }
    publish(*r, 11, token, {});
}
} // namespace

bool editHost(Profile& p, QWidget* parent, RosterTransport submit) {
    QString error;
    const auto saved = p.loadRoom(error);
    if (!error.isEmpty()) {
        QMessageBox::warning(parent, "房主管理", error);
        return false;
    }
    HostDialog dialog(p, saved, parent, std::move(submit));
    return dialog.exec() == QDialog::Accepted;
}
