// SPDX-License-Identifier: LicenseRef-MITNC-1.0
// Copyright (C) 2026 小狗琦士
#include "Window.h"
#include "GamePanel.h"
#include "RoomService.h"
#include "Theme.h"
#include "Banner.h"
#include "MemberDialog.h"
#include <QPointer>
#include <QApplication>
#include <QButtonGroup>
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
    QButtonGroup gameButtons;
    GamePanel* gamePanel = new GamePanel;
    void addPairPage();
    void addRoomPage();
    void pairing(bool pair, bool byCode = false);
    void applyGame(bool byCode = false);
    void importInvite();
    bool acceptInvite(const QByteArray&, const QString& pinned = {});
    QPushButton* teams = button("小队管理", "teams");
    lobby::JoinPanel* join = nullptr;
    void toggle(bool resumed = false);
    void display(Status next);
    void notice(const QString& text, bool error = false) {
        note->setStyleSheet(error ? "color:#ab344b;" : "color:#505e80;");
        note->setText(text);
    }

  public:
    Window(Profile&, LinkOptions);
};

Window::Window(Profile& p, LinkOptions options)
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
    nav->addWidget(teams);
    connect(teams, &QPushButton::clicked, this, [this]{ lobby::manage(user, this); });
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
    pairing(!p.invite, options.byCode);
    resize(502, 623);
    if (auto screen = QGuiApplication::primaryScreen())
        move(screen->availableGeometry().center() - rect().center());
    if (options.resumed) {
        if (options.relay) gamePanel->restoreRelay();
        QTimer::singleShot(0, this, [this] { toggle(true); });
    }
}

void Window::addPairPage() {
    auto page = new QWidget;
    auto column = new QVBoxLayout(page);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(12);
    auto online = new QFrame;
    online->setObjectName("card");
    auto panel = new QVBoxLayout(online);
    panel->setContentsMargins(18,15,18,16);
    join = new lobby::JoinPanel(user, [this](QByteArray token, QString pin) {
        return acceptInvite(token, pin);
    });
    panel->addWidget(join);
    column->addWidget(online);
    auto legacy = new QWidget;
    auto manual = new QVBoxLayout(legacy);
    manual->setContentsMargins(0,0,0,0);
    manual->setSpacing(12);
    column->addWidget(legacy);
    legacy->hide();
    auto first = card(manual);
    first->addWidget(label("1　把设备码发给房主", "heading"));
    first->addWidget(label("每台电脑有独立的设备码，房主用它生成专属邀请。"));
    auto copy = button("复制我的设备码", "copyCode");
    first->addWidget(copy);
    auto second = card(manual);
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
    auto advanced = button("高级 · 使用设备码和专属邀请", "manualPair");
    column->addWidget(advanced);
    connect(advanced, &QPushButton::clicked, this, [this,online,legacy,advanced] {
        bool useManual = legacy->isHidden();
        online->setVisible(!useManual);
        legacy->setVisible(useManual);
        advanced->setText(useManual ? "返回小队与房间号" : "高级 · 使用设备码和专属邀请");
        notice(useManual ? "仅在房主使用手动配对时需要设备码。" : "申请获批后即可连接游戏网。");
    });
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
    for (const auto& game : games::catalog) {
        auto b = button(game.name, "game");
        b->setCheckable(true);
        gameButtons.addButton(b, int(game.id));
        row->addWidget(b, 1);
    }
    connect(&gameButtons, &QButtonGroup::idClicked, this, [this](int id) {
        if (id == user.game) return;
        if (!user.saveGame(id))
            notice("游戏选择未能保存，请检查目录。", true);
        else
            notice("已保存游戏选择。");
        applyGame();
    });
    column->addLayout(row);
    column->addWidget(gamePanel);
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
    connect(go, &QPushButton::clicked, this, [this] { toggle(); });
}

void Window::applyGame(bool byCode) {
    if (!user.invite) return;
    const auto& game = user.selectedGame();
    gameButtons.button(int(game.id))->setChecked(true);
    gamePanel->select(game, user.invite->slot, user.invite->targets, byCode);
}

void Window::pairing(bool pair, bool byCode) {
    if (memberWindow) memberWindow->close();
    pair = pair || !user.invite;
    pages->setCurrentIndex(pair ? 0 : 1);
    teams->setVisible(!pair && user.invite && user.invite->slot == 11 && HostSync(user).pin.has_value());
    edit->setVisible(user.invite.has_value());
    edit->setText(pair ? "返回房间" : "管理邀请");
    if (pair) {
        banner->setBannerText("●  设备已就绪", "加入朋友的房间", "首次配对后，下次可直接连接。");
        if (user.warning.isEmpty())
            notice("你是房主？点击右上角的「房主管理」创建游戏网。");
        else
            notice(user.warning, true);
    } else {
        applyGame(byCode);
        display({Stage::Idle, WindowLink::idleHint()});
    }
}

void Window::importInvite() {
    acceptInvite(input->text().trimmed().toLatin1());
}

bool Window::acceptInvite(const QByteArray& token, const QString& pinned) {
    QString error;
    auto candidate = Invite::parse(user.api, token, user.device(), error);
    if (!candidate) {
        notice(error, true);
        return false;
    }
    if (!pinned.isEmpty() && (candidate->signer.toBase64() != pinned.toLatin1() ||
                              candidate->slot == 11 || !candidate->targets.isEmpty())) {
        notice("固定小队的房主身份或路由不符，已停止加入。", true);
        return false;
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
    if ((pinned.isEmpty() || changed) &&
        QMessageBox::question(this, "核对邀请", summary, QMessageBox::Yes | QMessageBox::No,
                              QMessageBox::No) != QMessageBox::Yes)
        return false;
    if (!user.accept(token, error)) {
        notice(error, true);
        return false;
    }
    input->clear();
    pairing(false);
    notice("邀请已验证并加密保存。");
    return true;
}

void Window::display(Status next) {
    if (!user.invite) return;
    status = next;
    if (memberWindow) memberWindow->setOnline(status.stage == Stage::Online);
    const bool active = status.active();
    edit->setEnabled(!active);
    host->setEnabled(!active);
    for (auto b : gameButtons.buttons())
        b->setEnabled(!active);
    gamePanel->setStatus(status);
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
        gamePanel->setStatus({Stage::Idle, {}});
        if (memberWindow) memberWindow->setOnline(false);
        notice(WindowLink::stopHint());
        link.stop();
        return;
    }
    if (!user.invite) {
        pairing(true);
        return;
    }
    const bool useRelay = gamePanel->useRelay();
    if (useRelay && !resumed &&
        QMessageBox::question(this, "确认中转范围",
                              "以下地址的所有应用流量都将经服务器转发，是否继续？\n\n" +
                                  user.invite->targets.join("\n"),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    link.begin({.resumed = resumed, .relay = useRelay, .byCode = gamePanel->byCode()});
}
} // namespace

std::unique_ptr<QWidget> createWindow(Profile& p, LinkOptions options) {
    return std::make_unique<Window>(p, options);
}
