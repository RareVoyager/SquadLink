# SquadLink 1.4 桌面客户端

macOS 和 Linux 使用与 Windows 相同的 Qt 6 窗口，支持 1 名房主和 6 名玩家。应用保留各平台原有的连接方式，只在 Mac 和 Linux 上为 `10.77.48.0/24` 建立游戏网路由。北京中转在这两个平台上保持关闭。

## 从 1.2 或 1.3 升级

先退出旧客户端。Linux 先断开游戏网，Mac 在官方 WireGuard 中停用 SquadLink。覆盖安装程序即可，保留下面的目录并使用原来的本机解锁密码。无需重新生成设备码或让房主重发邀请。

| 平台 | 用户数据位置 |
| --- | --- |
| macOS | `~/Library/Application Support/SquadLink/` |
| Linux | `~/.local/share/SquadLink/` |

- `identity.slv` 保留设备身份、房主签名身份和已保存的邀请。请妥善保管解锁密码，服务器不能重置。备份时请保护整个目录，勿发给队友。
- 旧版房主名单 `room.plan` 会在本机房主邀请与名单吻合时读取。新界面单独加密保存房间 `room.bin` 和游戏选择 `choice.bin`。需要离线交接时，可使用「房主管理」里的「导出名单」。
- 新设备应单独配对。原 Windows 设备的邀请绑定了那台电脑，不能直接用于另一台 Mac 或 Linux 电脑。

## macOS 安装和连接

1. 支持 macOS 12 及以上的 Apple 芯片和 Intel Mac。先从 [WireGuard 官方安装页](https://www.wireguard.com/install/) 进入 App Store，安装官方 WireGuard。
2. 校验并在 Mac 上解压 `SquadLink-1.4.0-macOS-universal.zip`，将整个 `SquadLink.app` 拖入「应用程序」。包内带 Qt，无需单独安装 Qt。本测试包只有本地 ad hoc 签名，未经 Developer ID 签名和 Apple 公证。若系统阻止启动，请使用文末的本机构建方式。保留系统安全设置。
3. 打开应用、解锁并配对，点击「连接游戏网」。首次连接选择「导入本机配置」，在 WireGuard 中完成导入。程序会短暂生成含私钥的 `SquadLink.conf`，**不要分享这个文件**。如需手动选择，在文件选择器按 ⇧⌘G，输入 `~/Library/Application Support/SquadLink/SquadLink.conf`。
4. 保持确认框打开，完成导入后回到 SquadLink 点击确定，程序将核对并清理临时文件。下次连接已导入的同一房间，选择「打开 WireGuard」即可。更换房间或网关配置后，需要停用并核对旧的 SquadLink 隧道，再导入新配置。
5. 在官方 WireGuard 中启用 SquadLink，并由本人确认相关系统权限。应用检测到匹配的游戏网卡后会更新状态。实际握手请查看 WireGuard 和队伍成员页。点击「前往 WireGuard 断开」后，在官方应用中停用该隧道。关闭 SquadLink 窗口不会停用 Mac 的 VPN。

## Ubuntu 和 Debian 安装和连接

目标是带有桌面环境、polkit 授权代理和 WireGuard 内核支持的 x86-64 电脑，系统软件源需提供 Qt 6.4 或更高版本。优先使用 Debian 12 或 Ubuntu 24.04 及以上版本。请在安装包所在目录执行下面的命令。

```sh
sudo apt install ./squadlink_1.4.0_amd64.deb
squadlink
```

- 也可从应用菜单打开「SquadLink 开黑链」。用普通账号启动，首次使用会提示创建本机解锁密码。Qt 的剪贴板功能适用于图形桌面。
- 在房间点击「连接游戏网」，由本人确认系统授权。固定路径的连接助手按需创建临时网卡 `slgame0`，握手成功后才显示已连接。若同名网卡或游戏网路由已存在，程序会停止本次连接并提示。请先核对已有 VPN，不要删除其他服务的路由。
- 点击「断开连接」或退出客户端，助手会释放它创建的临时网卡和对应路由。卸载可用 `sudo apt remove squadlink`，个人数据目录会保留。这个桌面包无需装在已有的云网关上。

## 共用界面

已部署房间服务时，使用主界面的「固定小队」或「输入房间号」。可直接导入房主发来的小队配置。首次申请需要系统 curl，获批后继续使用已保存的邀请。下面的设备码配对位于「高级」入口。

1. 玩家点击「复制我的设备码」交给房主。收到绑定本机的 PL1 邀请后，粘贴并点击「验证并保存邀请」，核对网关、游戏 IP 和房主指纹。
2. 房主在「房主管理」填写网关 IPv4、公钥及 UDP 端口，登记设备后复制各自的专属邀请。房主为 `.11`，好友用 `.12` 到 `.17`。点击「保存并使用此房间」进入房间。显示「管理游戏网 · 自动同步」时，复制邀请或保存会通过本机 OpenSSH 核对并同步名单。清空或替换原设备码后须确认。其他电脑仍需由管理员部署名单。
3. 连接前切换游戏。[超级鸡马](../README.md#超级鸡马)支持 Steam 启动、手动连接指引及队内分享四字母邀请码。系统没有注册 Steam 链接时，请从 Steam 游戏库启动。「胡闹厨房 2」使用 Steam 好友邀请，「速速上菜」可用房间码或好友邀请。游戏选择会自动保存。
4. 「队伍成员」在离线时显示已知地址预览。连接后每 10 秒刷新网关、房主和玩家的游戏 IP 及最近握手信息，可手动刷新、复制 IP 或 Ping。先测网关 `10.77.48.1`，再测房主 `10.77.48.11` 和其他队友。人数是登记数，最近握手不能证明对方仍在游戏中。Ping 未响应也可能是对方限制了 ICMP。

## 房主自动同步

仅在具有网关 SSH 管理权限的房主电脑上配置。普通玩家无需 SSH 账号或密钥。先断开游戏网，进入「房主管理」。自动同步的网关地址、公钥、端口和中转选项锁定，仅支持当前隔离网关的成员变更。写入前比对上次确认的完整名单，服务器状态变化时会拒绝覆盖。

如果提示冲突，先记录未保存的设备码，再点击「读取服务器名单」。确认后会以服务器名单替换本机编辑，重新填写需要变动的位置。网络中断时结果可能未返回，重试相同操作或读取名单核对。仅导出文件不会改变网关。命令行 `host` 保留原手动操作流程。

## 命令行与原生构建

仍可用 `squadlink --help` 查看命令。Linux 的 `squadlink connect` 支持输入 `members` 或 `ping 11`，空行断开。Mac 命令行入口为 `/Applications/SquadLink.app/Contents/MacOS/SquadLink`，支持 `import`。退出图形窗口后再使用同一身份的命令行工具。不要把密码或邀请放进命令行参数。

准备 CMake 3.21+、Ninja、C++20 编译器、Qt 6 Widgets 和 libsodium 开发包。Linux 可安装 `build-essential cmake ninja-build libsodium-dev qt6-base-dev qt6-qpa-plugins dpkg-dev`。Mac 需要 Xcode 命令行工具，使用与本机架构匹配的 Qt 6、libsodium、CMake 和 Ninja。若 Qt 不在默认路径，先将其安装前缀加入 `CMAKE_PREFIX_PATH`。

```sh
cmake --preset desktop-debug
cmake --build --preset desktop-debug
ctest --test-dir build/debug --output-on-failure
cmake --preset desktop-release
cmake --build --preset desktop-release
ctest --test-dir build/release --output-on-failure
cpack --config build/release/CPackConfig.cmake -B dist
```

Mac 原生构建默认针对当前架构，使用 Qt 部署脚本收集运行库。Linux CPack 会分析动态依赖。Windows 上的交叉打包及验证流程见 [桌面验收记录](DesktopAcceptance.md)。
