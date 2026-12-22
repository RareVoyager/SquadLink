// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "Network.hpp"
#include "Vault.hpp"
#include "WindowLink.h"
#include "Model.h"
#include "MemberNetwork.h"
#include <QProcess>
#include <QTimer>
#ifdef __APPLE__
#include "Handoff.hpp"
#include <QMessageBox>
#include <QPushButton>
#endif

unsigned gameInterface(int self, int target) {
    if (!squad::roster::canPing(self, target)) return 0;
    auto nic = squad::desktop::interfaceFor(self);
    return nic.empty() ? 0 : if_nametoindex(nic.c_str());
}

std::optional<squad::roster::Ages> fetchRoster(int self) {
    return squad::desktop::members(self);
}
PingResult pingMember(int self, int target) {
    try {
        unsigned long ms = 0;
        if (!squad::desktop::probe(self, target, ms)) return {PingState::NoReply};
        return {PingState::Reply, ms};
    } catch (const std::exception&) {
        return {};
    }
}

#ifdef __linux__
struct WindowLink::State {
    Profile& profile;
    Changed changed;
    QProcess helper;
    QTimer limit;
    bool stopping = false;
    QString failure;
    State(Profile& p, QWidget*, Changed callback) : profile(p), changed(std::move(callback)) {
        limit.setSingleShot(true);
        QObject::connect(&limit, &QTimer::timeout, &helper, [this] {
            failure = "连接超时，请检查授权和网关。";
            helper.closeWriteChannel();
            helper.terminate();
        });
        QObject::connect(&helper, &QProcess::started, &helper, [this] {
            if (stopping) {
                helper.closeWriteChannel();
                return;
            }
            const auto& v = profile.desktopVault();
            // Only write to the child's stdin, never argv, environment or a configuration file.
            helper.write(reinterpret_cast<const char*>(v.secret.data()), v.secret.size());
            helper.write(v.token.data(), v.token.size());
            helper.write("\n", 1);
            changed({Stage::Waiting, "请确认系统授权，正在等待网关握手…"});
        });
        QObject::connect(&helper, &QProcess::readyReadStandardOutput, &helper, [this] {
            while (helper.canReadLine()) {
                auto line = helper.readLine().trimmed();
                if (stopping || !failure.isEmpty()) continue;
                if (line == "READY") {
                    limit.stop();
                    changed({Stage::Online, "已完成网关握手 · 仅游戏网段"});
                } else if (line == "CONFLICT")
                    failure = "网卡或游戏网路由已存在，原网络已保留。";
                else if (line == "DRIVER")
                    failure = "请检查 WireGuard 内核模块及创建网卡的权限。";
                else if (line == "TIMEOUT")
                    failure = "网关握手超时，请检查服务器授权与 UDP 端口。";
                else
                    failure = "连接失败，请核对邀请、权限和系统网络工具。";
            }
        });
        QObject::connect(&helper, &QProcess::errorOccurred, &helper, [this](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart) {
                limit.stop();
                changed({Stage::Failed, "未能启动 pkexec，请检查系统授权组件。"});
            }
        });
        QObject::connect(&helper, &QProcess::finished, &helper, [this](int code, QProcess::ExitStatus) {
            limit.stop();
            if (stopping) {
                changed({Stage::Idle, "已断开，临时网卡已释放。"});
                return;
            }
            if (failure.isEmpty())
                failure = (code == 126 || code == 127) ? "授权取消或未获批准。"
                                                       : "连接助手已退出，请检查授权及网络。";
            changed({Stage::Failed, failure});
        });
    }
    void begin() {
        if (helper.state() != QProcess::NotRunning) return;
        stopping = false;
        failure.clear();
        changed({Stage::Starting, "正在申请创建临时游戏网卡…"});
        limit.start(120000);
        helper.start("/usr/bin/pkexec", {"--disable-internal-agent", "/usr/libexec/squadlink-link"});
    }
    void stop() {
        const bool awaitingApprovalOrHandshake = limit.isActive();
        stopping = true;
        limit.stop();
        if (helper.state() == QProcess::NotRunning) {
            changed({Stage::Idle, "已断开。"});
            return;
        }
        helper.closeWriteChannel();
        if (awaitingApprovalOrHandshake || !failure.isEmpty()) helper.terminate();
    }
    ~State() {
        helper.disconnect();
        if (helper.state() != QProcess::NotRunning) {
            helper.closeWriteChannel();
            if (!helper.waitForFinished(5000)) {
                helper.terminate();
                helper.waitForFinished(1000);
            }
        }
    }
};
#else
struct WindowLink::State {
    Profile& profile;
    QWidget* parent;
    Changed changed;
    QTimer timer;
    bool linked = false;
    State(Profile& p, QWidget* owner, Changed cb) : profile(p), parent(owner), changed(std::move(cb)) {
        QObject::connect(&timer, &QTimer::timeout, &timer, [this] { observe(); });
        timer.start(1200);
        QTimer::singleShot(0, &timer, [this] { observe(); });
    }
    void observe() {
        const bool on = profile.invite && !squad::desktop::interfaceFor(profile.invite->slot).empty();
        if (on == linked) return;
        linked = on;
        if (on)
            changed({Stage::Online, "已检测到游戏网卡 · 握手详情见队伍成员"});
        else
            changed({Stage::Idle, WindowLink::idleHint()});
    }
    bool openWireGuard(QString file = {}) {
        QStringList args{"-a", "WireGuard"};
        if (!file.isEmpty()) args << file;
        return QProcess::execute("/usr/bin/open", args) == 0;
    }
    void begin() {
        observe();
        if (linked) {
            stop();
            return;
        }
        QMessageBox prompt(QMessageBox::Information, "连接游戏网",
                           "首次使用或换房间时，请导入本机配置。已有配置可直接打开 WireGuard，启用 "
                           "SquadLink 后回到这里。\n\n临时配置含本机私钥，请勿分享。",
                           QMessageBox::Cancel, parent);
        auto setup = prompt.addButton("导入本机配置", QMessageBox::ActionRole);
        auto launch = prompt.addButton("打开 WireGuard", QMessageBox::AcceptRole);
        prompt.exec();
        const auto choice = prompt.clickedButton();
        if (choice != launch && choice != setup) return;
        if (choice == setup) {
            auto& v = profile.desktopVault();
            try {
                const auto file = QString::fromStdString(squad::desktop::prepareHandoff(v));
                if (!openWireGuard(file)) QProcess::execute("/usr/bin/open", {"-R", file});
                QMessageBox::information(
                    parent, "导入 WireGuard",
                    "请先在 WireGuard 中完成导入，再点击确定清理临时文件。\n\n如需手动导入，请选择\n" +
                        file);
                if (!squad::desktop::clearHandoff(v))
                    QMessageBox::warning(parent, "配置清理", "请手动核对并移除临时配置。");
            } catch (const std::exception& e) {
                changed({Stage::Failed, QString::fromUtf8(e.what())});
                return;
            }
        } else if (!openWireGuard()) {
            changed({Stage::Failed, "请先安装官方 WireGuard 应用。"});
            return;
        }
        observe();
        if (!linked) changed({Stage::Idle, "请在 WireGuard 中启用 SquadLink，此处会自动检测网卡。"});
    }
    void stop() {
        // Only the official WireGuard application controls the macOS VPN.
        auto ok = openWireGuard();
        changed({Stage::Online, ok ? WindowLink::stopHint() : "无法打开 WireGuard，请手动停用游戏网。"});
        observe();
    }
};
#endif
WindowLink::WindowLink(Profile& profile, QWidget* widget, Changed callback)
    : state(std::make_unique<State>(profile, widget, std::move(callback))) {
}
WindowLink::~WindowLink() = default;
void WindowLink::begin(LinkOptions) {
    state->begin();
}
void WindowLink::stop() {
    state->stop();
}
