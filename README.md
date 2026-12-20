# SquadLink 开黑链

SquadLink 1.4 的 Windows、macOS 和 Linux 版本 共用 C++20 与 Qt 6 的配对、房间、房主管理和队伍成员界面。Windows 使用 WireGuardNT，Mac 由官方 WireGuard 应用启停，Linux 通过临时授权助手连接。原有设备码、PL1 邀请和只读名单服务保持兼容。参阅 [Mac 和 Linux 安装及升级手册](docs/Desktop.md) 和 [验收记录](docs/DesktopAcceptance.md)。

## Windows 1.4

供 1 名房主和最多 6 名好友使用的 Windows x64 游戏组网客户端。Qt 6 Widgets 负责界面，WireGuardNT 负责隧道，客户端、房主管理和配置工具均使用 C++20。运行需要一个已配置的中心节点。

## 首次使用

1. Windows 10/11 x64 上运行 MSI，或将 ZIP 完整解压后打开 `SquadLink.exe`。不要把 EXE 单独移走。首次启动会为当前 Windows 用户创建设备身份。
2. **好友**点击「复制我的设备码」，把设备码通过可信渠道发给房主。收到专属邀请后粘贴，核对服务器地址、房主指纹和中转列表，确认后保存。每台设备独立配对。
3. **房主**进入「房主管理」，在空位粘贴好友的设备码，点击「复制邀请」。已启用自动同步的电脑会在网关确认生效后复制邀请。清空或替换原设备码后点击「保存并使用此房间」，核对变更并确认。未配置自动同步时仍可导出名单交由管理员部署。参阅 [自动同步与服务端安装](docs/Server.md)。
4. 选择游戏并点击「连接游戏网」。使用同一个 Windows 管理员账号确认 UAC。只有与服务器握手成功后才显示已连接。连接失败时可取消或重新连接，退出窗口会释放临时网卡。
5. 超级鸡马可复制房主地址。胡闹厨房 2 使用 Steam 好友邀请。速速上菜可使用房间码或好友邀请。游戏兼容性和大厅发现取决于实际游戏及网络，应用不代替 Steam 建房。

本机验证及待实机检查的 16 个模块详见 [验收记录](docs/Acceptance.md)。

## 队伍成员与 Ping

- 房主和玩家进入房间，点击「连接游戏网」。显示已连接后，点击「队伍成员」。表里列出网关、房主和已登记的玩家，「我」表示本机。点击「复制」取得该行游戏网地址。
- 点击对方旁边的「Ping」发送一次 ICMP 回显请求，延迟按毫秒显示。也可以在 Windows 命令行执行 `ping 10.77.48.11` 测房主，或执行 `ping 10.77.48.12` 测第一位好友。请按实际名单选地址。断开连接后不要对这些地址运行系统 ping。
- 先试网关 `10.77.48.1`。网关可达而好友未响应时，请核对对方是否连接、地址是否正确以及对方防火墙是否允许游戏网内的 ICMPv4 回显请求。不要关闭防火墙。未响应也可能只是对方禁用了回显。程序不修改防火墙。
- 「上次握手」是网关最近一次收到该设备的 WireGuard 握手距今多久。绿色表示不到三分钟，不能据此断言好友当前在线。「暂无握手」表示网关当前没有该位置的握手记录。名单人数只统计已登记的成员。
- 打开成员窗口期间，名单每 10 秒刷新一次，也可点「刷新名单」。状态为采样值，延迟仅在点击 Ping 时更新。名单服务不可用或连接断开时，只保留已知的网关、房主和本机。断开后禁用 Ping。
- 名单服务只在游戏网内提供数据，不公开其他成员的公网地址、设备码或密钥。升级客户端可继续使用原来的有效邀请。要看完整名单，服务器需要部署[只读名单服务](docs/Server.md)。

## 网络与本机数据

- 默认只添加 `10.77.48.0/24`。服务器 .1，房主 .11，好友 .12 到 .17。已存在相同或更具体的游戏网路由时会拒绝连接。
- 「尝试北京中转」默认关闭，仅在速速上菜页面可用。房主可指定最多 4 个不同公网 IPv4。确认后，这些地址的**所有应用**流量走服务器，出口取决于服务器的实际位置。未配置目标时选项不可用。没有默认路由或 DNS 改写。
- 每 25 秒保活，首次握手超时为 30 秒。握手超过 180 秒未更新视为过期。可恢复错误按 3、6、12 秒间隔最多重试 3 次。重试间隔和退出后，流量服从系统现有路由。
- 私钥、签名身份、房主管理名单、邀请及游戏选择存放在 `%LOCALAPPDATA%\SquadLink` 下的独立文件，用 [Windows DPAPI](https://learn.microsoft.com/windows/win32/api/dpapi/nf-dpapi-cryptprotectdata) 保护并原子写入。可选的 `endpoint.txt` 只预填房主窗口的服务器 IPv4。`sync.host` 只保存房主端绑定的地址和公开标识，不能代替 SSH 授权。不要分享整个数据目录。卸载应用保留这些文件。
- 邀请以 `PL1.` 开头，绑定接收方公钥并使用房主独立的 [Ed25519 签名](https://doc.libsodium.org/public-key_cryptography/public-key_signatures)。首次使用务必通过其他可信渠道核对房主指纹。指纹变化时会再次提示。旧演示邀请缺少签名时需要重新签发。撤销成员以服务端实际名单为准。
- 配置损坏时不会覆盖已有设备密钥。更换 Windows 账号或丢失身份文件后通常需要重新配对。不要将密钥粘贴到公钥栏。

## 从源码构建

在 Visual Studio 2022 x64 Native Tools 终端下使用 CMake 3.21+、Ninja、MSVC v143、Windows SDK 和 Qt 6.8.3 MSVC x64。替换下例中的 Qt 路径。也可设置本机 `CMAKE_PREFIX_PATH` 或使用未纳入版本库的 `CMakeUserPresets.json`。

```powershell
cmake --preset msvc-debug -DCMAKE_PREFIX_PATH=D:/Qt/6.8.3/msvc2022_64
cmake --build --preset msvc-debug
ctest --test-dir build/debug --output-on-failure
cmake --preset msvc-release -DCMAKE_PREFIX_PATH=D:/Qt/6.8.3/msvc2022_64
cmake --build --preset msvc-release
ctest --test-dir build/release --output-on-failure
```

输出为 `build/debug/bin/SquadLink.exe` 和 `build/release/bin/SquadLink.exe`。单独构建命令行工具可使用 `cmake -S server -B build/admin` 和 `cmake --build build/admin`，需要支持 C++20 的编译器，无需 Qt。

- `src/core` 实现加密存储、邀请、DLL 校验、工作线程与连接状态。
- `src/ui` 实现配对、房间及房主管理。程序参数 `--init-device` 仅初始化当前用户身份，不建立连接。
- `src/tunnel` 封装 WireGuardNT 和 libsodium。构建时自动生成 `Digest.h`。不要混用不同构建目录里的 EXE 和 DLL。
- `server` 包含共享配置校验、wg-quick 配置生成器、`squadctl`、`squadlink-sync` 按需更新工具和可选的 `squadlink-roster` 名单服务。管理员操作见 [Server.md](docs/Server.md)。
- `tests` 在临时目录中建立测试身份，检查加密存储、邀请、七人名单、路由、命令行工具、模拟网络和离屏交互。测试不会安装网卡或访问真实服务器。

## 发布

构建 Release 后执行下列命令。MSI 需要将 WiX 3.14 的 candle、light 加入当前终端 PATH。打包只收录客户端、管理程序、运行库、必要插件和说明文件。

```powershell
cpack --config build/release/CPackConfig.cmake -G ZIP -B dist
cpack --config build/release/CPackConfig.cmake -G WIX -B dist
```

## 开源协议与第三方组件

- **本项目源码**（`src/`、`server/`、`tests/`、`cmake/`、`CMakeLists.txt`、`resources/`）：采用 **[GNU General Public License v3.0 (GPLv3)](LICENSE)** 开源。任何二次修改或再分发均须遵循 GPLv3 协议公开完整对应源代码。
- **附加许可例外**：依据 GPLv3 第 7 条，本项目附带 **[COPYING.EXCEPTION](COPYING.EXCEPTION)**，允许将本项目与 WireGuard LLC 官方发布的预编译 `wireguard.dll` 链接并一同分发。
- **第三方组件许可证**（`3rdparty/` 目录下文件各自遵循其原协议，不属于 GPLv3）：
  - **Qt 6**（`Qt6Core` / `Qt6Gui` / `Qt6Widgets` 及对应插件）：GNU GPLv3 / LGPLv3（https://www.qt.io/）
  - **WireGuardNT**（`3rdparty/wireguard-nt/`）：`wireguard.h` 为 `GPL-2.0 OR MIT`，官方预编译 `wireguard.dll` 遵循 `3rdparty/wireguard-nt/LICENSE.txt`（WireGuardNT Prebuilt Binaries License）
  - **libsodium**（`3rdparty/libsodium/`）：ISC License（见 `3rdparty/libsodium/LICENSE`）
  - **MSVC v143 Runtime**：Microsoft Visual Studio Redistributable
