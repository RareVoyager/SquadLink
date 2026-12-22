// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "Vault.hpp"
#include "Network.hpp"
#include "UI.hpp"
#include "Desktop.h"
#include "Model.h"
#ifdef __APPLE__
#include "Handoff.hpp"
#endif

using namespace squad::desktop;
namespace {
std::string person(int slot) {
    if (slot == 1) return "网关";
    if (slot == 11) return "房主";
    return "玩家 " + std::to_string(slot - 11);
}
std::string age(uint32_t value) {
    if (value == squad::roster::never) return "暂无握手";
    if (value < 60) return std::to_string(value) + " 秒前";
    if (value < 3600) return std::to_string(value / 60) + " 分钟前";
    return std::to_string(value / 3600) + " 小时前";
}
void join(Vault& vault, const UI& ui) {
    const auto token = ui.input("粘贴为本机签发的 PL1. 邀请");
    const auto a = Access::verify(token, vault.code());
    bool changed = !vault.token.empty() && vault.access().fingerprint != a.fingerprint;
    auto label = std::string(changed ? "注意，房主指纹已变化。\n" : "") + "服务器  " + a.endpoint + ":" +
                 std::to_string(a.port) + "\n本机  " + person(a.slot) + "   " + address(a.slot) +
                 "\n仅连接游戏网 10.77.48.0/24，不开启公网中转。\n\n请和房主核对指纹\n" + a.fingerprint;
    if (!ui.confirm(label)) throw Cancel{};
    vault.save(token);
    ui.note("邀请已保存。请确认房主已把本机登记到网关。");
}

void printRoster(const Access& a) {
    auto ages = members(a.slot);
    Args entries;
    for (int n : {1, 11, 12, 13, 14, 15, 16, 17}) {
        if (n != 1 && n != 11 && n != a.slot && (!ages || (*ages)[n - 11] == squad::roster::absent))
            continue;
        std::string row = person(n) + (a.slot == n ? " · 我    " : "    ") + address(n);
        if (ages && n != 1) row += "     " + age((*ages)[n - 11]);
        entries.push_back(row);
    }
    const std::string title =
        ages ? "队伍成员    " + std::to_string(entries.size() - 1) + " / 7    ·    上次握手"
             : "名单暂不可用，以下是已知地址";
    std::cout << title << "\n";
    for (const auto& entry : entries)
        std::cout << entry << "\n";
    require(bool(ages), "未收到名单响应。");
}

void host(Vault& vault, const UI& ui) {
    squad::Plan plan;
    const auto endpoint = ui.input("输入网关公网 IPv4 地址");
    require(endpointOK(endpoint), "网关地址不可用。");
    plan.server = ui.input("粘贴服务器 WireGuard 公钥");
    plan.port = squad::decimal(ui.input("输入 UDP 端口，通常为 51820"), 65535).value_or(0);
    plan.peers[0] = vault.code();
    const auto file = vault.dir + "/room.plan";
    Native api;
    Profile profile(api, vault);
    QString error;
    if (!api.load(error) || !profile.initialize(error)) throw std::runtime_error(error.toStdString());
    if (auto old = profile.loadRoom(error)) {
        require(old->plan.server == plan.server && old->plan.targets.empty(),
                "已有其他房间或中转配置，请先在房主管理中核对。");
        plan.peers = old->plan.peers;
    } else if (!error.isEmpty()) {
        throw std::runtime_error(error.toStdString());
    }
    plan.validate();
    auto slot = squad::decimal(ui.input("选择位置，11 为房主，12 至 17 为好友"), 17).value_or(0);
    require(slot >= 11, "位置不正确。");
    if (slot > 11) {
        if (!plan.peers[slot - 11].empty() && !ui.confirm("该位置已有设备。替换后需要更新服务器，继续吗？"))
            throw Cancel{};
        plan.peers[slot - 11] = ui.input("粘贴该好友的设备码");
        require(squad::publicKey(plan.peers[slot - 11]), "好友设备码无效。");
    }
    plan.validate();
    auto token = issue(plan, endpoint, slot, vault.seed);
    if (!ui.confirm("将保存房间并使用本机房主位置 10.77.48.11。\n网关  " + endpoint + ":" +
                    std::to_string(plan.port) + "\n将写入完整授权名单\n" + file +
                    "\n\n请在同步服务器前核对所有位置。"))
        throw Cancel{};
    auto own = issue(plan, endpoint, 11, vault.seed);
    if (!profile.saveRoom({plan, QString::fromStdString(endpoint)}, error))
        throw std::runtime_error(error.toStdString());
    atomicFile(file, plan.encode());
    vault.save(own);
    if (slot != 11) std::cout << token << '\n';
    ui.note("当前房主指纹\n" + vault.access().fingerprint + "\n请管理员核对并同步 room.plan。");
}
#ifdef __APPLE__
void macTunnel(Vault& vault, const UI& ui) {

    if (!ui.confirm(
            "将生成仅供本机导入的 WireGuard 配置，内含本机私钥，请勿分享。\n\n请在官方 WireGuard "
            "中导入并启用 SquadLink。切换房间时请先停用并移除旧的同名配置。导入后回到这里删除临时文件。"))
        return;
    auto file = prepareHandoff(vault);
    try {
        auto opened = run({"/usr/bin/open", "-a", "WireGuard", file});
        if (opened.status) run({"/usr/bin/open", "-R", file});
        ui.input("请在 WireGuard "
                 "内完成导入，再按回车移除临时配置。\n如未自动打开，请用「从文件导入」选择\n" +
                 file);
    } catch (...) {
        clearHandoff(vault);
        throw;
    }
    if (!clearHandoff(vault)) throw std::runtime_error("请手动删除临时配置 " + file);
}
#else
std::unique_ptr<Session> connectLinux(const Vault& vault) {
    auto a = vault.access();
    auto link = std::make_unique<Session>(vault.secret, vault.token);
    require(link->active() && !interfaceFor(a.slot).empty(), "游戏网卡已断开。");
    return link;
}
#endif

} // namespace

int desktopCommand(int argc, char** argv) {
    const std::string cmd = argc > 1 ? argv[1] : "gui";
    UI ui;
    try {
        require(sodium_init() >= 0, "无法初始化安全组件。");
        if (cmd == "--version") {
            std::cout << "SquadLink 1.4.0\n";
            return 0;
        }
        if (cmd == "--help") {
            std::cout << "SquadLink [gui|code|join|host|members|ping SLOT"
#ifdef __linux__
                      << "|connect"
#else
                      << "|import"
#endif
                      << "]\n";
            return 0;
        }
        Vault vault;
        const bool fresh = !vault.exists();
        auto pass = ui.input(fresh ? "首次使用，请为本机身份设置解锁密码。请妥善保管，密码不会上传。"
                                   : "输入本机 SquadLink 解锁密码",
                             true);
        if (fresh) {
            auto again = ui.input("再次输入本机解锁密码", true);
            const bool ok = again == pass;
            erase(again);
            require(ok, "两次密码不一致。");
        }
        vault.unlock(pass, fresh);
#ifdef __APPLE__
        if (!clearHandoff(vault)) ui.note("已有同名配置与当前房间不符，已保留，请手动核对。");
#endif
        if (cmd == "code")
            std::cout << vault.code() << "\n";
        else if (cmd == "join")
            join(vault, ui);
        else if (cmd == "host")
            host(vault, ui);
        else if (cmd == "members")
            printRoster(vault.access());
        else if (cmd == "ping" && argc == 3)
            std::cout << pingGame(vault.access().slot, squad::decimal(argv[2], 17).value_or(0)) << "\n";
#ifdef __linux__
        else if (cmd == "connect") {
            auto link = connectLinux(vault);
            for (;;) {
                auto op = ui.input("已连接。输入 members、ping 位置编号或按回车断开");
                if (op == "members")
                    printRoster(vault.access());
                else if (op.starts_with("ping "))
                    std::cout << pingGame(vault.access().slot, squad::decimal(op.substr(5), 17).value_or(0))
                              << '\n';
                else
                    break;
            }
        }
#else
        else if (cmd == "import")
            macTunnel(vault, ui);
#endif
        else
            throw std::runtime_error("请使用 --help 查看命令。");
        return 0;
    } catch (const Cancel&) {
        return 2;
    } catch (const std::exception& e) {
        ui.note(e.what());
        return 1;
    }
}
