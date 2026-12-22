// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "MemberDialog.h"
#include <QApplication>
#include <QClipboard>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace {
using namespace squad::roster;

QString elapsed(uint32_t age) {
    if (age == never) return "暂无握手";
    if (age < 60) return QString("%1 秒前").arg(age);
    if (age < 3600) return QString("%1 分钟前").arg(age / 60);
    if (age < 86400) return QString("%1 小时前").arg(age / 3600);
    return QString("%1 天前").arg(age / 86400);
}
QString role(int slot) {
    if (slot == 1) return "网关";
    if (slot == 11) return "房主";
    return QString("玩家 %1").arg(slot - 11);
}
} // namespace

MemberDialog::MemberDialog(int slot, bool connected, QWidget* parent, MemberNetwork transport)
    : QDialog(parent), self(slot), net(std::move(transport)) {
    setObjectName("memberDialog");
    setWindowTitle("队伍成员 · SquadLink");
    setMinimumWidth(580);
    setStyleSheet(R"(
        QDialog#memberDialog {background:#F4F5FB;}
        QFrame#rosterCard {background:white;border-radius:15px;}
        QPushButton {min-height:30px;font-size:13px;padding:0 10px;border-radius:8px;}
        QLabel[local="true"] {color:#5846C8;font-weight:700;}
        QLabel[muted="true"] {color:#697495;font-size:13px;}
    )");
    auto root = new QVBoxLayout(this);
    root->setContentsMargins(20, 18, 20, 17);
    root->setSpacing(12);
    auto top = new QHBoxLayout;
    auto heading = new QLabel("队伍成员");
    heading->setObjectName("heading");
    top->addWidget(heading);
    count = new QLabel;
    count->setObjectName("rosterCount");
    count->setStyleSheet("color:#5846C8;font-weight:600;");
    top->addWidget(count);
    top->addStretch();
    refresh = new QPushButton("刷新名单");
    refresh->setObjectName("refresh");
    top->addWidget(refresh);
    root->addLayout(top);

    auto card = new QFrame;
    card->setObjectName("rosterCard");
    auto table = new QGridLayout(card);
    table->setContentsMargins(15, 13, 15, 13);
    table->setHorizontalSpacing(12);
    table->setVerticalSpacing(10);
    table->setColumnMinimumWidth(0, 90);
    table->setColumnMinimumWidth(3, 88);
    table->setColumnMinimumWidth(4, 70);
    table->setColumnStretch(1, 1);
    const QString headers[] = {"身份", "游戏网 IP", "", "上次握手", "延迟", ""};
    for (int i = 0; i < 6; ++i) {
        auto h = new QLabel(headers[i]);
        h->setProperty("muted", true);
        table->addWidget(h, 0, i);
    }
    for (size_t i = 0; i < rows.size(); ++i) {
        auto& row = rows[i];
        row.slot = i == 0 ? 1 : 10 + static_cast<int>(i);
        const int n = row.slot;
        row.role = new QLabel(role(n) + (n == self ? " · 我" : ""));
        row.role->setProperty("local", n == self);
        row.ip = new QLabel(QString("10.77.48.%1").arg(n));
        row.ip->setTextInteractionFlags(Qt::TextSelectableByMouse);
        row.copy = new QPushButton("复制");
        row.copy->setMinimumWidth(64);
        row.age = new QLabel;
        row.delay = new QLabel("—");
        row.ping = new QPushButton(n == self ? "本机" : "Ping");
        QWidget* cells[] = {row.role, row.ip, row.copy, row.age, row.delay, row.ping};
        const QString ids[] = {"role", "ip", "copyIP", "age", "delay", "ping"};
        for (int c = 0; c < 6; ++c) {
            cells[c]->setObjectName(ids[c] + QString::number(n));
            table->addWidget(cells[c], static_cast<int>(i) + 1, c);
        }
        connect(row.copy, &QPushButton::clicked, this, [this, i] {
            QApplication::clipboard()->setText(rows[i].ip->text());
            auto* button = rows[i].copy;
            button->setText("已复制");
            QTimer::singleShot(1400, button, [button] { button->setText("复制"); });
        });
        connect(row.ping, &QPushButton::clicked, this, [this, i] { ping(i); });
    }
    root->addWidget(card);
    hint = new QLabel;
    hint->setObjectName("memberHint");
    hint->setProperty("muted", true);
    root->addWidget(hint);
    auto help = new QLabel("握手表示最近与网关通信。Ping 未响应时，对方可能禁用了回显。");
    help->setProperty("muted", true);
    root->addWidget(help);
    pool.setMaxThreadCount(3);
    timer.setInterval(10000);
    connect(&timer, &QTimer::timeout, this, &MemberDialog::request);
    connect(refresh, &QPushButton::clicked, this, [this] {
        if (online)
            request();
        else
            close();
    });
    setOnline(connected);
}
MemberDialog::~MemberDialog() {
    pool.clear();
    pool.waitForDone();
}

void MemberDialog::setOnline(bool connected) {
    if (generation && online == connected) return;
    ++generation;
    online = connected;
    loading = false;
    timer.stop();
    pool.clear();
    for (auto& r : rows) {
        r.measuring = false;
        r.delay->setText("—");
    }
    render({});
    refresh->setEnabled(true);
    refresh->setText(connected ? "刷新名单" : "返回房间");
    hint->setText("请返回房间，点击「连接游戏网」后查看完整名单并测试延迟。");
    if (connected) {
        timer.start();
        request();
    }
}

void MemberDialog::request() {
    if (!online || loading) return;
    loading = true;
    refresh->setEnabled(false);
    hint->setText("正在获取网关名单…");
    pool.start([this, id = generation, fetch = net.fetch, me = self] {
        auto ages = fetch(me);
        QMetaObject::invokeMethod(
            this,
            [this, id, ages] {
                if (id != generation) return;
                loading = false;
                refresh->setEnabled(true);
                render(ages);
                hint->setText(ages ? "每 10 秒刷新名单。点击 Ping 可测试到对方的往返延迟。"
                                   : "暂时无法读取名单，仅显示网关、房主和本机。将自动重试。");
            },
            Qt::QueuedConnection);
    });
}

void MemberDialog::render(const std::optional<Ages>& ages) {
    int total = 0;
    for (auto& row : rows) {
        const int slot = row.slot;
        const auto age = slot == 1 || !ages ? absent : (*ages)[slot - 11];
        const bool show = slot == 1 || slot == 11 || slot == self || age != absent;
        if (show && slot != 1) ++total;
        for (auto* cell : {row.role, row.ip, row.age, row.delay})
            cell->setVisible(show);
        row.copy->setVisible(show);
        row.ping->setVisible(show);
        if (!show) {
            row.measuring = false;
            row.delay->setText("—");
        }
        row.ping->setEnabled(show && online && canPing(self, slot) && !row.measuring);
        row.age->setText(age == absent ? QString("—") : elapsed(age));
        row.age->setStyleSheet(age < 180 ? "color:#107661;" : "color:#697495;");
    }
    count->setText(!online ? QString("未连接 · 地址预览")
                   : ages  ? QString("%1 / 7").arg(total)
                           : QString("已连接 · 名单待更新"));
    adjustSize();
}

void MemberDialog::ping(size_t index) {
    auto& row = rows[index];
    if (!online || !row.ping->isEnabled() || !canPing(self, row.slot)) return;
    row.measuring = true;
    row.ping->setEnabled(false);
    row.delay->setText("测试中");
    pool.start([this, index, id = generation, probe = net.ping, me = self, target = row.slot] {
        const auto result = probe(me, target);
        QMetaObject::invokeMethod(
            this,
            [this, index, id, result] {
                if (id != generation) return;
                auto& r = rows[index];
                if (r.ping->isHidden() || !r.measuring) return;
                r.measuring = false;
                r.ping->setEnabled(true);
                if (result.state == PingState::Reply)
                    r.delay->setText(QString("%1 ms").arg(result.ms));
                else if (result.state == PingState::NoReply)
                    r.delay->setText("未响应");
                else
                    r.delay->setText("不可用");
            },
            Qt::QueuedConnection);
    });
}
