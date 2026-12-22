// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "WindowLink.h"
#include "Window.h"
#include "Connection.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>

QByteArray resumeId(const Profile& profile) {
    QFile file(profile.dir + "/invite.bin");
    if (!file.open(QIODevice::ReadOnly)) return {};
    return QCryptographicHash::hash(profile.device() + file.read(16384) + QByteArray::number(profile.game),
                                    QCryptographicHash::Sha256)
        .toHex();
}

namespace {
bool isAdmin() {
    SID_IDENTIFIER_AUTHORITY authority = SECURITY_NT_AUTHORITY;
    PSID group{};
    BOOL enabled = FALSE;
    if (AllocateAndInitializeSid(&authority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0,
                                 0, 0, 0, 0, &group)) {
        CheckTokenMembership(nullptr, group, &enabled);
        FreeSid(group);
    }
    return enabled;
}

DWORD elevate(QWidget* window, const Profile& profile, LinkOptions options) {
    const auto path = QDir::toNativeSeparators(QCoreApplication::applicationFilePath()).toStdWString();
    const auto hash = resumeId(profile);
    if (hash.isEmpty()) return ERROR_INVALID_DATA;
    const auto args = (QString("--resume ") + QString::fromLatin1(hash) +
                       (options.relay ? " --relay" : "") + (options.byCode ? " --code-mode" : "")).toStdWString();
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof info;
    info.hwnd = reinterpret_cast<HWND>(window->winId());
    info.lpVerb = L"runas";
    info.lpFile = path.c_str();
    info.lpParameters = args.c_str();
    info.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&info) ? ERROR_SUCCESS : GetLastError();
}
} // namespace
struct WindowLink::State {
    Profile& user;
    QWidget* parent;
    Changed changed;
    LinkService service;
    State(Profile& p, QWidget* widget, Changed cb)
        : user(p), parent(widget), changed(std::move(cb)), service(p) {
        QObject::connect(&service, &LinkService::changed, &service,
                         [this](int stage, QString message) { changed({Stage(stage), message}); });
    }
    void start(LinkOptions options) {
        if (!isAdmin()) {
            if (options.resumed) {
                changed({Stage::Failed, "未能获取管理员权限。"});
                return;
            }
            const DWORD rc = elevate(parent, user, options);
            if (!rc) {
                parent->close();
                return;
            }
            changed({Stage::Failed, rc == ERROR_CANCELLED ? "已取消管理员授权，尚未连接。"
                                                          : QString("无法申请管理员权限（%1）。").arg(rc)});
            return;
        }
        changed({Stage::Starting, "正在创建临时游戏网卡…"});
        service.begin(*user.invite, options.relay);
    }
};
WindowLink::WindowLink(Profile& p, QWidget* widget, Changed cb)
    : state(std::make_unique<State>(p, widget, std::move(cb))) {
}
WindowLink::~WindowLink() = default;
void WindowLink::begin(LinkOptions options) {
    state->start(options);
}
void WindowLink::stop() {
    state->service.stop();
}
