// SPDX-License-Identifier: LicenseRef-MITNC-1.0
// Copyright (C) 2026 小狗琦士
#include "Window.h"
#include <QApplication>
#include <QIcon>
#include <QMessageBox>
#ifdef _WIN32
#include <QDir>
#include <QFile>
#include <QLockFile>
#else
#include "Desktop.h"
#include "Vault.hpp"
#ifdef __APPLE__
#include "Handoff.hpp"
#endif
#include <QStyle>
#include <csignal>
#include <string_view>
#include <sys/resource.h>
#endif

int main(int argc, char** argv) {
#ifndef _WIN32
    umask(0077);
    rlimit lim{0, 0};
    setrlimit(RLIMIT_CORE, &lim);
    signal(SIGPIPE, SIG_IGN);
    if (argc > 1 && std::string_view(argv[1]) != "gui" && !std::string_view(argv[1]).starts_with("-psn_"))
        return desktopCommand(argc, argv);
#endif
    QApplication app(argc, argv);
    app.setApplicationName("SquadLink");
#ifdef _WIN32
    app.setApplicationVersion("1.4.0");
    app.setWindowIcon(QIcon(":/app.ico"));
    const auto args = app.arguments();
    const bool check = args.contains("--check-sync");
    const bool init = args.contains("--init-device") || check;
    const bool resume = args.size() >= 3 && args[1] == "--resume";
    auto fail = [init](const QString& reason, int code) {
        if (!init) QMessageBox::critical(nullptr, "SquadLink", reason);
        return code;
    };
    const auto dir = localFolder();
    if (dir.isEmpty() || !QDir().mkpath(dir)) return fail("无法建立用户配置目录。", 1);
    QLockFile lock(dir + "/session.lock");
    if (!lock.tryLock(resume ? 8000 : 0)) return fail("已有一个开黑链窗口，请先将它关闭。", 2);
    if ((resume || check) && !QFile::exists(dir + "/device.bin"))
        return fail("请使用同一 Windows 账号进行管理员授权。", 3);
    Native native;
    QString error;
    Profile profile(native, dir);
    if (!native.load(error) || !profile.initialize(error)) return fail(error, 4);
    if (check) return checkRosterSync(profile);
    if (init) return 0;
    if (resume && (!profile.invite || args[2].toLatin1() != resumeId(profile)))
        return fail("提权后读取到的身份或邀请不一致，请重新打开并核对配置。", 5);
    auto window = createWindow(profile, {.resumed = resume,
                                         .relay = resume && args.contains("--relay"),
                                         .byCode = resume && args.contains("--code-mode")});
    window->show();
    return app.exec();
#else
    app.setApplicationVersion("1.4.0");
    app.setStyle("Fusion");
    app.setPalette(app.style()->standardPalette());
    app.setWindowIcon(QIcon(":/app.png"));
    try {
        Native native;
        QString error;
        if (!native.load(error)) throw std::runtime_error(error.toStdString());
        squad::desktop::Vault vault;
        if (!unlockIdentity(vault)) return 0;
#ifdef __APPLE__
        if (!squad::desktop::clearHandoff(vault))
            QMessageBox::warning(nullptr, "SquadLink", "已有同名配置与当前房间不符，已保留，请手动核对。");
#endif
        Profile profile(native, vault);
        if (!profile.initialize(error)) throw std::runtime_error(error.toStdString());
        auto window = createWindow(profile);
        window->show();
        return app.exec();
    } catch (const std::exception& e) {
        QMessageBox::critical(nullptr, "SquadLink", QString::fromUtf8(e.what()));
        return 1;
    }
#endif
}
