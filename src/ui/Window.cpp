// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 小狗琦士
#include "Window.h"
#include "WindowLink.h"
#include "Theme.h"
#include "Banner.h"
#include "MemberDialog.h"
#include <QPointer>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QTimer>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QStackedWidget>
#include <QVBoxLayout>
namespace {
QLabel* label(const QString& text, const char* role = "muted") {
    auto l = new QLabel(text);
    l->setObjectName(role);
    l->setWordWrap(true);
    l->setTextFormat(Qt::PlainText);
    return l;
}
QPushButton* button(const QString& text, const char* role) {
    auto b = new QPushButton(text);
    b->setObjectName(role);
    b->setCursor(Qt::PointingHandCursor);
    return b;
}

QVBoxLayout* card(QVBoxLayout* parent) {
    auto frame = new QFrame;
    frame->setObjectName("card");
    auto layout = new QVBoxLayout(frame);
    layout->setContentsMargins(18, 15, 18, 16);
    layout->setSpacing(10);
    parent->addWidget(frame);
    return layout;
}

class Window final : public QWidget {
    Profile& user;
    WindowLink link;
    Status status;
    Banner* banner = new Banner;
    QStackedWidget* pages = new QStackedWidget;
    QPushButton* host = button("房主管理", "host");
    QPushButton* members = button("队伍成员", "members");
    QPointer<MemberDialog> memberWindow;
    QPushButton* edit = button("管理邀请", "edit");
    QLineEdit* input = new QLineEdit;
    QPushButton* go = button("连接游戏网", "go");
    QLabel* note = label("", "note");
    QLabel* title = label("", "heading");
    QLabel* detail = label("");
    QPushButton* copyHost = button("复制地址", "copyHost");
    std::array<QPushButton*, 3> games{};
    QCheckBox* relay = new QCheckBox("尝试北京中转");
    QLabel* routes = label("");
    void addPairPage();
    void addRoomPage();
    void pairing(bool pair);
    void applyGame();
    void importInvite();
    void toggle(bool resumed = false);
    void display(Status next);
    void notice(const QString& text, bool error = false) {
        note->setStyleSheet(error ? "color:#ab344b;" : "color:#505e80;");
        note->setText(text);
    }

  public:
    Window(Profile&, bool, bool);
};

Window::Window(Profile& p, bool resume, bool withRelay)
    : user(p), link(p, this, [this](Status s) { display(std::move(s)); }) {
    setWindowTitle("开黑链  ·  SquadLink");
    setObjectName("main");
    setWindowFlag(Qt::WindowMaximizeButtonHint, false);
    setStyleSheet(squadStyle());
    auto root = new QVBoxLayout(this);
    root->setContentsMargins(24, 16, 24, 14);
    root->setSpacing(13);
    auto nav = new QHBoxLayout;
    auto logo = new QLabel;
    logo->setPixmap(QApplication::windowIcon().pixmap(QSize(34, 34)));
    nav->addWidget(logo);
    auto brand = label("开黑链   SquadLink", "heading");
    brand->setWordWrap(false);
    nav->addWidget(brand);
    nav->addStretch();
    nav->addWidget(host);
    nav->addWidget(edit);
    root->addLayout(nav);
    root->addWidget(banner);
    root->addWidget(pages, 1);
    note->setAlignment(Qt::AlignCenter);
    note->setMinimumHeight(38);
    root->addWidget(note);
    addPairPage();
    addRoomPage();
    connect(edit, &QPushButton::clicked, this, [this] { pairing(pages->currentIndex() != 0); });
    connect(host, &QPushButton::clicked, this, [this] {
        if (editHost(user, this)) {
            pairing(false);
            notice(HostSync(user).enabled ? "服务器名单已同步，本机已设为房主。"
                                          : "本机已设为房主。部署最新服务器配置后即可连接。");
        }
    });
    pairing(!p.invite);
    resize(502, 623);
    if (auto screen = QGuiApplication::primaryScreen())
        move(screen->availableGeometry().center() - rect().center());
    if (resume) {
        if (withRelay && p.game == 2) relay->setChecked(true);
        QTimer::singleShot(0, this, [this] { toggle(true); });
    }
}

void Window::addPairPage() {
    auto page = new QWidget;
    auto column = new QVBoxLayout(page);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(12);
    auto first = card(column);
    first->addWidget(label("1　把设备码发给房主", "heading"));
    first->addWidget(label("每台电脑有独立的设备码，房主用它生成专属邀请。"));
    auto copy = button("复制我的设备码", "copyCode");
    first->addWidget(copy);
    auto second = card(column);
    second->addWidget(label("2　导入房主发来的邀请", "heading"));
    auto row = new QHBoxLayout;
    input->setObjectName("invite");
    input->setPlaceholderText("粘贴 PL1. 开头的完整邀请");
    input->setMaxLength(4096);
    row->addWidget(input, 1);
    auto paste = button("粘贴", "paste");
    row->addWidget(paste);
    second->addLayout(row);
    auto save = button("验证并保存邀请", "save");
    second->addWidget(save);
    column->addStretch();
    pages->addWidget(page);
    connect(copy, &QPushButton::clicked, this, [this] {
        QApplication::clipboard()->setText(QString::fromLatin1(user.device()));
        notice("设备码已复制，发给房主即可。");
    });
    connect(paste, &QPushButton::clicked, this, [this] {
        input->setText(QApplication::clipboard()->text().trimmed());
        input->setFocus();
    });
    connect(save, &QPushButton::clicked, this, [this] { importInvite(); });
    connect(input, &QLineEdit::returnPressed, save, &QPushButton::click);
}

void Window::addRoomPage() {
    auto page = new QWidget;
    auto column = new QVBoxLayout(page);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(12);
    column->addWidget(label("今天玩什么？", "heading"));
    auto row = new QHBoxLayout;
    const QString names[]{"超级鸡马", "胡闹厨房 2", "速速上菜"};
    for (int i = 0; i < 3; ++i) {
        auto b = games[i] = button(names[i], "game");
        b->setCheckable(true);
        row->addWidget(b, 1);
        connect(b, &QPushButton::clicked, this, [this, i] {
            if (!user.saveGame(i))
                notice("游戏选择未能保存，请检查目录。", true);
            else
                notice("已保存游戏选择。");
            applyGame();
        });
    }
    column->addLayout(row);
    auto info = card(column);
    auto top = new QHBoxLayout;
    top->addWidget(title, 1);
    top->addWidget(copyHost);
    info->addLayout(top);
    info->addWidget(detail);
    relay->setObjectName("relay");
    info->addWidget(relay);
    info->addWidget(routes);
    column->addWidget(members);
    column->addStretch();
    column->addWidget(go);
    connect(members, &QPushButton::clicked, this, [this] {
        if (!user.invite) return;
        if (!memberWindow) {
            memberWindow = new MemberDialog(user.invite->slot, status.stage == Stage::Online, this);
            memberWindow->setAttribute(Qt::WA_DeleteOnClose);
        }
        memberWindow->show();
        memberWindow->raise();
        memberWindow->activateWindow();
    });
    pages->addWidget(page);
    connect(copyHost, &QPushButton::clicked, this, [this] {
        QApplication::clipboard()->setText("10.77.48.11");
        notice("已复制房主的游戏网地址。");
    });
    connect(go, &QPushButton::clicked, this, [this] { toggle(); });
}

void Window::applyGame() {
    const int i = user.game;
    for (int n = 0; n < 3; ++n)
        games[n]->setChecked(n == i);
    title->setText(i == 0 ? "房主  ·  10.77.48.11" : (i == 1 ? "Steam 好友邀请" : "房间码或好友邀请"));
    detail->setText(i == 0 ? "游戏支持手动连接时，使用房主地址。否则请通过游戏大厅加入。"
                           : (i == 1 ? "选择相同的游戏分支，在大厅接受 Steam 好友邀请。"
                                     : "通过房间码或好友邀请加入餐厅。默认仅连接游戏网。"));
    copyHost->setVisible(i == 0);
    relay->setChecked(false);
    relay->setVisible(i == 2);
    routes->setVisible(i == 2);
    if (user.invite) {
        const auto& list = user.invite->targets;
        relay->setEnabled(WindowLink::supportsRelay && !list.isEmpty());
        routes->setText(!WindowLink::supportsRelay ? "此平台仅连接游戏网段，未启用中转。"
                        : list.isEmpty()           ? "房主未设置中转地址。"
                                                   : "仅限  " + list.join("  ·  "));
    }
}

void Window::pairing(bool pair) {
    if (memberWindow) memberWindow->close();
    pair = pair || !user.invite;
    pages->setCurrentIndex(pair ? 0 : 1);
    edit->setVisible(user.invite.has_value());
    edit->setText(pair ? "返回房间" : "管理邀请");
    if (pair) {
        banner->setBannerText("●  设备已就绪", "加入朋友的房间", "首次配对后，下次可直接连接。");
        if (user.warning.isEmpty())
            notice("你是房主？点击右上角的「房主管理」创建游戏网。");
        else
            notice(user.warning, true);
    } else {
        applyGame();
        display({Stage::Idle, WindowLink::idleHint()});
    }
}

void Window::importInvite() {
    QString error;
    const auto token = input->text().trimmed().toLatin1();
    auto candidate = Invite::parse(user.api, token, user.device(), error);
    if (!candidate) {
        notice(error, true);
        return;
    }
    bool changed = user.invite && user.invite->signer != candidate->signer;
    auto summary = QString("服务器  %1:%2\n我的地址  %3\n可选中转  "
                           "%4\n\n房主指纹\n%5\n\n请通过可信渠道与房主核对以上信息。")
                       .arg(candidate->endpoint)
                       .arg(candidate->port)
                       .arg(candidate->address(),
                            candidate->targets.isEmpty() ? QString("无") : candidate->targets.join(", "),
                            candidate->fingerprint());
    if (!WindowLink::supportsRelay) summary += "\n\n本机仅连接游戏网段，不会启用中转。";
    if (changed) summary.prepend("警告：房主身份已变化，将替换原房间。\n\n");
    if (QMessageBox::question(this, "核对邀请", summary, QMessageBox::Yes | QMessageBox::No,
                              QMessageBox::No) != QMessageBox::Yes)
        return;
    if (!user.accept(token, error)) {
        notice(error, true);
        return;
    }
    input->clear();
    pairing(false);
    notice("邀请已验证并加密保存。");
}

void Window::display(Status next) {
    if (!user.invite) return;
    status = next;
    if (memberWindow) memberWindow->setOnline(status.stage == Stage::Online);
    const bool active = status.active();
    edit->setEnabled(!active);
    host->setEnabled(!active);
    for (auto b : games)
        b->setEnabled(!active);
    relay->setEnabled(WindowLink::supportsRelay && !active && !user.invite->targets.isEmpty());
    QString state;
    switch (status.stage) {
    case Stage::Idle:
        state = "尚未连接";
        break;
    case Stage::Starting:
        state = "正在连接";
        break;
    case Stage::Waiting:
        state = "等待握手";
        break;
    case Stage::Online:
        state = "已连接";
        break;
    case Stage::Retry:
        state = "等待重连";
        break;
    case Stage::Failed:
        state = "连接失败";
        break;
    }
    banner->setBannerText("●  " + state, user.invite->slot == 11 ? "我的游戏网  ·  房主" : "小队游戏网",
                          "我的地址   " + user.invite->address());
    go->setEnabled(true);
    go->setText(!active ? "连接游戏网"
                        : (status.stage == Stage::Online ? WindowLink::stopLabel() : "取消连接"));
    notice(status.text, status.stage == Stage::Failed);
}

void Window::toggle(bool resumed) {
    if (status.active()) {
        go->setEnabled(false);
        if (memberWindow) memberWindow->setOnline(false);
        notice(WindowLink::stopHint());
        link.stop();
        return;
    }
    if (!user.invite) {
        pairing(true);
        return;
    }
    const bool useRelay = WindowLink::supportsRelay && user.game == 2 && relay->isChecked() &&
                          !user.invite->targets.isEmpty();
    if (useRelay && !resumed &&
        QMessageBox::question(this, "确认中转范围",
                              "以下地址的所有应用流量都将经服务器转发，是否继续？\n\n" +
                                  user.invite->targets.join("\n"),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    link.begin(useRelay, resumed);
}
} // namespace

std::unique_ptr<QWidget> createWindow(Profile& p, bool resume, bool relay) {
    return std::make_unique<Window>(p, resume, relay);
}
