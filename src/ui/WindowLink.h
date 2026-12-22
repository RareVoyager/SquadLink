// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include "LinkStatus.h"
#include <functional>
#include <memory>
class Profile;
class QWidget;

// Only connection options survive UAC. A lobby code never goes into launch arguments.
struct LinkOptions {
    bool resumed = false;
    bool relay = false;
    bool byCode = false;
};

class WindowLink {
    struct State;
    std::unique_ptr<State> state;

  public:
    using Changed = std::function<void(Status)>;
    WindowLink(Profile&, QWidget*, Changed);
    ~WindowLink();
    void begin(LinkOptions);
    void stop();
#ifdef _WIN32
    static constexpr bool supportsRelay = true;
#else
    static constexpr bool supportsRelay = false;
#endif
#ifdef __APPLE__
    static QString idleHint() { return "通过 WireGuard 启停游戏网，退出本窗口不会断开。"; }
    static QString stopLabel() { return "前往 WireGuard 断开"; }
    static QString stopHint() { return "请在 WireGuard 中停用 SquadLink。"; }
#else
    static QString idleHint() { return "连接时需要管理员授权，关闭窗口会断开。"; }
    static QString stopLabel() { return "断开连接"; }
    static QString stopHint() { return "正在释放临时网卡…"; }
#endif
};
