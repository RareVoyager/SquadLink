// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "GamePanel.h"
#include "WindowLink.h"
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

GamePanel::GamePanel(GameActions services) : actions(std::move(services)), lobby(actions.open) {
    setObjectName("card");
    auto column = new QVBoxLayout(this);
    column->setContentsMargins(16, 13, 16, 13);
    column->setSpacing(8);
    auto row = [column] {
        auto line = new QHBoxLayout;
        column->addLayout(line);
        return line;
    };
    auto button = [](QHBoxLayout* line, const char* name, const char* text) {
        auto b = new QPushButton(text);
        b->setObjectName(name);
        b->setCursor(Qt::PointingHandCursor);
        line->addWidget(b);
        return b;
    };
    auto label = [](QBoxLayout* line, const char* name) {
        auto l = new QLabel;
        l->setObjectName(name);
        l->setTextFormat(Qt::PlainText);
        l->setWordWrap(true);
        line->addWidget(l);
        return l;
    };
    auto top = row();
    title = label(top, "heading");
    title->setWordWrap(false);
    direct = button(top, "directMode", "手动连接");
    codeMode = button(top, "codeMode", "邀请码");
    direct->setCheckable(true);
    codeMode->setCheckable(true);
    top->addStretch();
    launch = button(top, "launchGame", "启动游戏");
    launch->setToolTip("通过 Steam 启动所选游戏");
    detail = label(column, "muted");
    auto line = row();
    address = label(line, "gameAddress");
    address->setWordWrap(false);
    line->setStretch(0, 1);
    copyHost = button(line, "copyHost", "复制 IP");
    test = button(line, "testLink", "测房主");
    code = new QLineEdit;
    code->setObjectName("lobbyCode");
    code->setMaxLength(32);
    code->setClearButtonEnabled(true);
    line->addWidget(code, 1);
    exchange = button(line, "exchangeCode", "");
    copyCode = button(line, "copyLobbyCode", "复制码");
    relay = new QCheckBox("尝试北京中转");
    relay->setObjectName("relay");
    column->addWidget(relay);
    routes = label(column, "muted");
    feedback = label(column, "gameResult");
    pool.setMaxThreadCount(1);
    timer.setInterval(120);

    connect(direct, &QPushButton::clicked, this, [this] { setMode(false); });
    connect(codeMode, &QPushButton::clicked, this, [this] { setMode(true); });
    connect(launch, &QPushButton::clicked, this, [this] {
        const auto url = game->launchUrl();
        if (!url.isEmpty() && actions.launch(url))
            showResult("已请求 Steam 启动游戏，请在游戏内建房或加入。");
        else
            showResult("无法打开 Steam，请检查客户端或在游戏库手动启动。", true);
    });
    connect(copyHost, &QPushButton::clicked, this, [this] {
        QApplication::clipboard()->setText(games::hostAddress());
        showResult(QString("房主 IP 已复制。若游戏单独询问端口，填 %1。").arg(game->directPort));
    });
    connect(test, &QPushButton::clicked, this, [this] { probe(); });
    connect(code, &QLineEdit::textChanged, this, [this] { updateActions(); });
    connect(copyCode, &QPushButton::clicked, this, [this] {
        const auto value = game->normalizeCode(code->text());
        if (value.isEmpty()) return;
        QApplication::clipboard()->setText(value);
        showResult("本局邀请码已复制。新建大厅时请重新核对。");
    });
    connect(exchange, &QPushButton::clicked, this, [this] { exchangeCode(); });
    connect(&timer, &QTimer::timeout, this, [this] { tick(); });
}

GamePanel::~GamePanel() {
    resetSession();
    pool.waitForDone();
}

void GamePanel::select(const games::Game& selected, int slot, const QStringList& targets, bool useCode) {
    game = &selected;
    self = slot;
    online = false;
    resetSession();
    const bool dual = game->directPort && game->codeLetters;
    title->setVisible(false);
    direct->setVisible(dual);
    codeMode->setVisible(dual);
    launch->setVisible(game->steamApp != 0);
    title->setText(game->title);
    title->setVisible(!dual);
    relayAvailable = game->relay && WindowLink::supportsRelay && !targets.isEmpty();
    relay->setVisible(game->relay);
    relay->setChecked(false);
    relay->setEnabled(relayAvailable);
    routes->setVisible(game->relay);
    routes->setText(!WindowLink::supportsRelay ? "此平台仅连接游戏网段，未启用中转。"
                    : targets.isEmpty()        ? "房主未设置中转地址。"
                                               : "仅限  " + targets.join("  ·  "));
    setMode(useCode);
}

void GamePanel::resetSession() {
    ++generation;
    timer.stop();
    lobby.stop();
    pool.clear();
    measuring = false;
    code->clear();
}

void GamePanel::setStatus(const Status& status) {
    if (!game) return;
    relay->setEnabled(relayAvailable && !status.active());
    const bool connected = status.stage == Stage::Online;
    if (online == connected) return;
    online = connected;
    if (!online) resetSession();
    setMode(byCode());
}

void GamePanel::restoreRelay() { relay->setChecked(relayAvailable); }
bool GamePanel::useRelay() const { return relayAvailable && relay->isChecked(); }
bool GamePanel::byCode() const { return usingCode; }

void GamePanel::setMode(bool useCode) {
    const bool viaCode = game->codeLetters && (useCode || !game->directPort);
    const bool viaIp = game->directPort && !viaCode;
    direct->setChecked(viaIp);
    codeMode->setChecked(viaCode);
    if (viaCode == usingCode && (lobby.active() || measuring)) return;
    if (viaCode != usingCode) resetSession();
    usingCode = viaCode;
    const bool host = self == games::hostSlot;
    const char* instructions = game->hint;
    if (viaIp) instructions = host ? game->hostDirect : game->joinDirect;
    if (viaCode) instructions = host ? game->hostCode : game->joinCode;
    detail->setText(QString::fromUtf8(instructions));
    // Hide the previous controls before showing the next set to keep a fixed window width.
    if (!viaCode) {
        code->hide();
        exchange->hide();
        copyCode->hide();
    }
    address->setVisible(viaIp);
    address->setText(QString("房主 %1   端口 %2").arg(games::hostAddress()).arg(game->directPort));
    copyHost->setVisible(viaIp);
    test->setVisible(viaIp);
    test->setText(host ? "测网关" : "测房主");
    if (viaCode) {
        code->setPlaceholderText(QString("%1 个英文字母").arg(game->codeLetters));
        code->show();
        exchange->show();
        copyCode->show();
    }
    feedback->setVisible(viaIp || viaCode);
    QString tip = QString::fromUtf8(game->hint);
    if (viaCode) {
        if (!online) tip = "连接游戏网后可在队内分享，也可手动传码。";
        else tip = host ? "分享后，已连接的队友可在 10 分钟内获取。" : "请先让房主在这里分享本局码。";
    }
    if (game->playerLimit) tip.prepend(QString("最多 %1 人。").arg(game->playerLimit));
    showResult(tip);
    updateActions();
}

void GamePanel::updateActions() {
    if (!game) return;
    const bool valid = !game->normalizeCode(code->text()).isEmpty();
    const bool host = self == games::hostSlot;
    test->setEnabled(online && !measuring);
    code->setReadOnly(lobby.active());
    copyCode->setEnabled(valid);
    exchange->setText(host ? (lobby.active() ? "停止分享" : "分享给队友")
                           : (lobby.active() ? "获取中…" : "获取邀请码"));
    exchange->setEnabled(online && (host ? valid : !lobby.active()));
}

void GamePanel::showResult(const QString& text, bool error) {
    feedback->setStyleSheet(error ? "font-size:13px;color:#ab344b;" : "font-size:13px;color:#505e80;");
    feedback->setText(text);
}

void GamePanel::probe() {
    if (!online || measuring) return;
    measuring = true;
    updateActions();
    showResult("正在测试游戏网连通性…");
    const int target = self == games::hostSlot ? 1 : games::hostSlot;
    pool.start([this, id = generation, ping = actions.ping, from = self, target] {
        const auto result = ping(from, target);
        QMetaObject::invokeMethod(this, [this, id, target, result] {
            if (id != generation) return;
            measuring = false;
            updateActions();
            if (result.state == PingState::Reply)
                showResult(QString("到%1 %2 ms，仅表示游戏网可达。").arg(target == 1 ? "网关" : "房主").arg(result.ms));
            else
                showResult("未收到回显。请核对双方连接，或直接在游戏内尝试加入。", true);
        }, Qt::QueuedConnection);
    });
}

void GamePanel::exchangeCode() {
    if (!online || !byCode()) return;
    if (lobby.active()) {
        resetSession();
        updateActions();
        showResult("已停止分享。已取走的邀请码仍由游戏大厅管理。");
        return;
    }
    const bool host = self == games::hostSlot;
    code->setText(host ? game->normalizeCode(code->text()) : QString{});
    if (!lobby.start(game->id, self, code->text())) {
        showResult("游戏网分享不可用，请手动传码。", true);
        return;
    }
    updateActions();
    showResult(host ? "正在向游戏网队友分享，10 分钟后自动停止。" : "正在向房主获取本局邀请码…");
    elapsed.start();
    timer.start();
    tick();
}

void GamePanel::tick() {
    auto result = lobby.poll(elapsed.elapsed());
    if (!result) return;
    timer.stop();
    code->setText(*result);
    updateActions();
    if (!result->isEmpty())
        showResult("已收到房主的邀请码。复制后在游戏中输入。");
    else if (self == games::hostSlot)
        showResult("本次分享已到期，需要时可重新分享。");
    else
        showResult("未取得邀请码，请确认房主正在分享，或手动传码。", true);
}
