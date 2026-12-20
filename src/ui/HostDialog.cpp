// SPDX-License-Identifier: GPL-3.0-only
#include "Window.h"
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
    HostDialog(Profile&, const std::optional<Room>&, QWidget*);
};

HostDialog::HostDialog(Profile& p, const std::optional<Room>& saved, QWidget* parent)
    : QDialog(parent), profile(p) {
    setObjectName("owner");
    setWindowTitle("房主管理 · SquadLink");
    setMinimumWidth(638);
    auto root = new QVBoxLayout(this);
    root->setContentsMargins(23, 19, 23, 19);
    root->setSpacing(9);
    auto title = new QLabel("管理游戏网");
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
    auto help = new QLabel("成员  /  共 7 个位置　　清空设备码并重新部署配置可移除成员");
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
    if (!check || !profile.saveRoom(*r, error)) {
        notice(error, true);
        return;
    }
    identity->setText("房主指纹  " + check->fingerprint());
    QApplication::clipboard()->setText(QString::fromLatin1(token));
    notice(QString("已复制 .%1 的专属邀请。新成员需在服务器更新配置后才能联机。").arg(slot));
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
    if (!profile.saveRoom(*r, error)) {
        notice(error, true);
        return;
    }
    if (!writeAtomic(filename, QByteArray::fromStdString(config ? r->plan.config() : r->plan.encode())))
        notice("写入失败，请检查文件权限。", true);
    else
        notice("已导出到本机，不含私钥。请按部署说明在服务器上应用配置。");
}

void HostDialog::useRoom() {
    auto r = collect();
    if (!r) return;
    QString error;
    auto token = profile.issue(*r, 11, error);
    if (token.isEmpty() || !profile.saveRoom(*r, error) || !profile.accept(token, error)) {
        notice(error, true);
        return;
    }
    accept();
}
} // namespace

bool editHost(Profile& p, QWidget* parent) {
    QString error;
    const auto saved = p.loadRoom(error);
    if (!error.isEmpty()) {
        QMessageBox::warning(parent, "房主管理", error);
        return false;
    }
    HostDialog dialog(p, saved, parent);
    return dialog.exec() == QDialog::Accepted;
}
