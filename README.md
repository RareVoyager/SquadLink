![SquadLink 开黑链 · 和异地好友，连进同一张游戏网](docs/images/squadlink.svg)

<p align="center">
  <a href="#快速上手"><strong>上手</strong></a> ·
  <a href="#超级鸡马">游戏</a> ·
  <a href="docs/Server.md">网关</a> ·
  <a href="#设计思路">设计</a> ·
  <a href="#技术栈与第三方组件">技术栈</a> ·
  <a href="#从源码构建">构建</a> ·
  <a href="#许可证">许可</a>
</p>

**SquadLink 开黑链** 让 1 名房主和最多 6 名好友通过自建的 WireGuard 网关联机。每个人在自己的电脑上运行游戏。首次配对后，下次开黑只需选好游戏，点击「连接游戏网」。

| 固定小队 | 好友直连 | 房主传码 |
| :---: | :---: | :---: |
| [![好友只填昵称即可申请加入预先配置的固定小队](docs/images/pair.png)](docs/images/pair.png) | [![好友可以复制房主 IP 并查看游戏端口](docs/images/uch-ip-guest.png)](docs/images/uch-ip-guest.png) | [![房主可以输入游戏大厅生成的四字母码](docs/images/uch-code-host.png)](docs/images/uch-code-host.png) |

<p align="center"><sub>SquadLink 1.4.0 · Windows 版 Qt 离屏测试截图，点击查看原图。</sub></p>

## 快速上手

**好友** 可通过固定小队或房间号申请入队。**房主** 首次组网时先按[服务器手册](docs/Server.md)配置公网网关。使用普通 `wg-quick` 的管理员可从手册的「通用 wg-quick 部署前的环境检查」开始。

| 平台 | 如何开始 | 如何断开 |
| --- | --- | --- |
| Windows 10 / 11 x64 | 安装 MSI，或完整解压 ZIP 后运行 `SquadLink.exe`。连接时用同一管理员账号确认 UAC。 | 点击「断开连接」或退出，客户端释放临时网卡。 |
| [macOS 12+](docs/Desktop.md#macos-安装和连接) · Apple 芯片 / Intel | 安装官方 WireGuard 和 SquadLink。首次按提示导入本机配置，在 WireGuard 中启用隧道。 | **在 WireGuard 中停用隧道**。关闭 SquadLink 窗口后隧道仍会运行。 |
| [Ubuntu / Debian](docs/Desktop.md#ubuntu-和-debian-安装和连接) · amd64 | 安装 DEB，以普通用户运行。连接时通过系统授权，由助手创建 `slgame0`。 | 点击「断开连接」或退出，助手释放临时网卡和路由。 |

### 第一次和朋友联机

1. **房主建队。** 配好网关和[房间服务](docs/Rooms.md)后，在「房主管理」保存自己的房间。打开「小队管理」，输入小队名称、六位房间号和 HTTPS 服务地址。
2. **分享配置。** 固定几个人玩时，点「导出固定小队」，把配置放在客户端旁边再发给好友。也可单独发配置，好友在首次配对页点击「导入房主发来的小队配置」。
3. **好友申请。** 固定小队只需填写昵称。选择「输入房间号」时，还需填写房主分享的六位数字。未导入配置的通用客户端需要额外填写服务地址。
4. **房主审批。** 在「小队管理」核对昵称与设备标识，点击「同意」。网关确认后，好友会收到专属邀请。固定小队自动核验预置的房主公钥，房间号模式请通过可信渠道核对指纹。
5. **各自连接。** 点「连接游戏网」，在「队伍成员」先测网关，再测房主。以后直接连接，无需重复申请。

首次获批会自动创建个人账号。可在「管理邀请 → 查看恢复码」备份恢复码。换电脑时选择「换电脑 · 使用恢复码」，房主确认后保留原昵称和位置。详见[换电脑与恢复码](docs/Rooms.md#换电脑与恢复码)。

<p align="center">
  <a href="docs/images/room-approval.png"><img src="docs/images/room-approval.png" width="600" alt="房主核对新设备标识后同意或拒绝申请"></a><br>
  <sub>房主可暂停新申请，或单独移除某台设备。图中是测试小队。</sub>
</p>

> **房间号与大厅码分开使用。** 六位房间号用于首次申请加入小队。四字母码由《超级鸡马》生成，换大厅后需要重新获取。

<details>
<summary><strong>未部署房间服务时，仍可用设备码配对</strong></summary>

1. **好友发设备码。** 点击「高级 · 使用设备码和专属邀请」和「复制我的设备码」，通过可信渠道发给房主。每台电脑单独配对。
2. **房主登记设备。** 打开「房主管理」，填写网关的公网 IPv4、公钥和端口，将设备码粘贴到空位。分别点击「复制邀请」发给对应好友，再点「保存并使用此房间」。
3. **确认名单已生效。** 启用[自动同步](docs/Server.md#自动同步成员)的房主会在网关确认后取得邀请。手动部署时，将导出的名单或配置交给管理员更新网关。移除和替换好友也要更新网关。
4. **好友验证邀请。** 粘贴以 `PL1.` 开头的完整邀请，点「验证并保存邀请」。通过另一个可信渠道核对房主指纹，并检查服务器地址和中转目标。
5. **各自连接。** 选好游戏，点「连接游戏网」。进入「队伍成员」先测网关，再测房主。最后回到游戏内建房或加入。

</details>

## 超级鸡马

每人都需要自己的 [Steam 版《超级鸡马》](https://store.steampowered.com/app/386940/Ultimate_Chicken_Horse/)。游戏网可登记 7 台设备，**单局最多 4 名玩家**。点击「启动游戏」后若 Steam 没有响应，直接从游戏库启动。

| 入口 | 房主操作 | 好友操作 |
| --- | --- | --- |
| **邀请码** | 在「网络对战」建房。在树屋暂停，打开「大厅」，点 `****` 显示四字母码。回到 SquadLink 的「邀请码」页填入并点「分享给队友」。 | 点击「获取邀请码」和「复制码」，回到游戏的「网络对战」输入。也可让房主直接发码。 |
| **手动连接** | 若游戏有此入口，在「网络对战 → 手动连接」中选择 Host P2P 建房。点「测网关」检查连接。 | 点「测房主」和「复制 IP」。在游戏内填入 `10.77.48.11`，端口默认 `17778`，以房主界面为准。 |

[手动连接说明](https://www.cleverendeavourgames.com/onlinebetahelp)来自早期版本。找不到这个入口时，请使用[官方大厅邀请码流程](https://cleverendeavourgames.freshdesk.com/support/solutions/articles/32000028876-is-there-crossplay-can-i-play-with-someone-on-another-platform-)。

**什么时候会走网关？** 手动填入房主的游戏网 IP 时，发往该 IP 的流量会经过[网关](#网络拓扑)。使用邀请码时，SquadLink 负责传码，游戏自行选择对局线路。

<details>
<summary><strong>邀请码会分享给谁，何时失效？</strong></summary>

双方都要先连入游戏网。房主主动分享后，客户端在 `10.77.48.11:51822/UDP` 响应队内成员的取码请求，最长 10 分钟。无需在公网开放这个端口，也无需名单服务。

切换入口、停止分享、断开连接或退出都会停止应答。SquadLink 不把游戏码写入磁盘，点「复制码」才会写入剪贴板。停止分享无法收回别人已取得的码，换大厅后请重新分享。

</details>

### 其他游戏

| 游戏 | 当前支持 | 注意事项 |
| --- | --- | --- |
| 胡闹厨房 2 | Steam 好友邀请指引 | 大家选择相同的游戏分支，在大厅接受邀请。 |
| 速速上菜 | 房间码或好友邀请指引 | Windows 可选「尝试北京中转」，需房主预先设置目标，网关配置转发和 NAT。 |

## 网络拓扑

![房主和好友各自通过 WireGuard 连接公网网关，游戏网段经网关转发](docs/images/network.svg)

- **默认只路由 `10.77.48.0/24`。** 网关为 `.1`，房主为 `.11`，好友占 `.12` 至 `.17`。客户端保留系统默认路由和 DNS。
- **公网只需让玩家访问网关的 WireGuard 端口**，默认 UDP `51820`。可选的名单服务在网关 `.1` 使用 UDP `51821`，传码在房主 `.11` 使用 UDP `51822`，两者都只在游戏网内使用。
- **中转默认关闭。** 选择《速速上菜》时，Windows 客户端可额外路由最多 4 个指定公网 IPv4 地址。启用后，**所有应用**发往这些地址的流量都会经服务器转发。实际出口取决于网关位置。
- **管理权限留给房主。** 自动同步仅支持手册指定的 `squadlink-wg.service` 隔离部署，使用已有的 OpenSSH 管理权限且不支持中转目标。普通好友无需 SSH 账号。

### 进不去房间时

<p align="center">
  <a href="docs/images/members-host.png"><img src="docs/images/members-host.png" width="580" alt="队伍成员窗口，显示已登记成员、上次握手、复制地址和 Ping 按钮"></a><br>
  <sub>示例名单和延迟来自测试数据。4 / 7 表示已登记 4 台设备。</sub>
</p>

| 现象 | 先检查什么 |
| --- | --- |
| 网关 `10.77.48.1` 没有响应 | 核对网关地址、UDP 端口和已部署的成员名单。若提示路由冲突，检查其他 VPN 是否占用游戏网段。 |
| 网关可达，房主 `10.77.48.11` 没有响应 | 确认房主已连接、地址正确。对方可能限制了 ICMP 回显，无需关闭防火墙。 |
| 成员页只显示部分地址 | 完整名单依赖[只读名单服务](docs/Server.md#隔离部署的实时名单服务)。窗口打开时每 10 秒刷新一次，断开后只能看已知地址。 |
| Ping 正常，游戏仍进不去 | 检查游戏版本、入口、当前大厅码和人数上限。Ping 只测一次 ICMP 往返时间，最近握手也无法证明对方仍在游戏里。 |

## 设计思路

### 用一份游戏目录驱动界面

[`games::Game`](src/core/Games.h) 把游戏差异放在数据里。以《超级鸡马》为例，`steamApp = 386940` 提供启动入口，`directPort = 17778` 提供手动连接，`codeLetters = 4` 决定邀请码的长度和校验规则。[`GamePanel`](src/ui/GamePanel.cpp) 根据这些字段显示操作，同一套控件服务所有游戏。

新增游戏时，在 `games::Id` 分配一个稳定的 ID，再向 `catalog` 添加一条描述。已有 ID 会保存到本机，调整按钮顺序时应保持原值。只有遇到现有字段无法表达的联机方式，才需要扩展共用能力。

### 界面共用，连接方式由平台决定

| 从哪里读起 | 负责什么 | 设计取舍 |
| --- | --- | --- |
| [房间窗口](src/ui/Window.cpp) → [WindowLink](src/ui/WindowLink.h) | 接收连接、断开和状态变更 | 同一个窗口可以在三个平台运行，授权方式和隧道生命周期留给平台处理。 |
| [WindowsLink](src/ui/WindowsLink.cpp) → [Connection](src/core/Connection.cpp) → [SquadTunnel](src/tunnel/Tunnel.cpp) | 管理连接状态、握手和 Windows 临时网卡 | 隧道操作放在独立模块。构建时生成 DLL 摘要，运行时核对，避免混用不同构建的 EXE 和 DLL。 |
| [DesktopLink](src/portable/DesktopLink.cpp) | 衔接 Linux 授权助手和 macOS 官方 WireGuard | Linux 按需授权，macOS 由用户在官方应用中启停。 |
| [成员查询](src/core/MemberNetwork.cpp) · [临时传码](src/core/LobbyCode.cpp) | 查询名单、测延迟、按需分享游戏码 | 将名单和传码分开。未部署名单服务时，好友依然可以向房主取码。 |
| [服务端工具](server) | `squadctl` 校验和导出配置，`squadlink-sync` 按需同步，`squadlink-roster` 只读查询 | 玩家只拿到自己的邀请。修改成员和查看握手状态分别授权。 |

<details>
<summary><strong>设备身份、邀请和本地存储</strong></summary>

- `PL1.` 邀请绑定接收设备公钥，由房主独立的 Ed25519 身份签名。首次配对或指纹变化时，请通过可信渠道核对。缺少签名的旧演示邀请需要重新签发。
- Windows 使用 [DPAPI](https://learn.microsoft.com/windows/win32/api/dpapi/nf-dpapi-cryptprotectdata) 保护 `%LOCALAPPDATA%\SquadLink` 下的身份、邀请、名单和游戏选择。文件独立保存并原子写入，卸载后保留。更换 Windows 账号或丢失身份文件后通常需要重新配对。
- `endpoint.txt` 可预填网关 IPv4，`sync.host` 记录同步目标和公开标识，实际授权来自已有的 SSH 账号。请勿分享整个数据目录、私钥或 macOS 导入时的临时配置。
- macOS 和 Linux 使用[本地加密存储](src/portable/Vault.hpp)，通过 libsodium 的 Argon2id 和 secretbox 保护设备身份。迁移前请看[数据位置与升级步骤](docs/Desktop.md)。

</details>

<details>
<summary><strong>Windows 断线重试规则</strong></summary>

每 25 秒保活，等待首次握手最多 30 秒。握手超过 180 秒未更新时视为过期。对可恢复的错误，客户端依次等待 3、6、12 秒，最多重试 3 次。重试间隔和退出后，流量遵循系统现有路由。

</details>

## 技术栈与第三方组件

| 技术与组件 | 版本、用途及许可 |
| --- | --- |
| C++20 · [CMake](CMakeLists.txt) · [Ninja](CMakePresets.json) | 客户端、隧道和管理工具使用 C++20。构建需要 CMake 3.21+，Windows 使用 MSVC v143。 |
| [Qt 6 Widgets](https://www.qt.io/) | 负责桌面窗口、剪贴板和进程交互。Windows 要求 6.5+，示例使用 6.8.3。macOS / Linux 要求 6.4+。详见 [Qt 分发说明](packaging/Qt-NOTICE.txt)。 |
| [WireGuardNT](https://github.com/WireGuard/wireguard-nt) | Windows 动态加载官方 `wireguard.dll`。[头文件](3rdparty/wireguard-nt/include/wireguard.h) 可选 GPL-2.0 或 MIT，DLL 遵循[预编译二进制许可](3rdparty/wireguard-nt/LICENSE.txt)。 |
| [libsodium](https://doc.libsodium.org/) | 处理公钥、邀请签名与本地加密存储。Windows 静态链接仓库内的 1.0.22，macOS / Linux 原生构建链接本机库。采用 [ISC 许可](3rdparty/libsodium/LICENSE)。 |
| [WireGuard](https://www.wireguard.com/install/) · [OpenSSH](https://www.openssh.com/) | Linux 使用内核隧道，macOS 使用官方应用。房主使用 OpenSSH 管理小队和同步名单。 |
| [房间管理](docs/Rooms.md) | 可选 C++20 服务默认使用 SQLite，可扩展到 MySQL。服务端使用 cpp-httplib、nlohmann/json 和 libsodium。好友使用系统 curl 通过 HTTPS 提交申请，房主通过已有的 SSH 管理通道审批。 |
| CTest · CPack · WiX | 运行自动化测试，生成 ZIP、MSI 等发布包。Windows MSI 使用 WiX 3.14，运行库遵循 Microsoft Visual C++ Redistributable 条款。 |

## 从源码构建

### Windows x64

在 Visual Studio 2022 的 **x64 Native Tools** 终端中准备 Windows SDK、CMake、Ninja 和 Qt MSVC x64。把下方 Qt 路径换成本机安装位置。

```powershell
cmake --preset msvc-release -DCMAKE_PREFIX_PATH=D:/Qt/6.8.3/msvc2022_64
cmake --build --preset msvc-release
ctest --test-dir build/release --output-on-failure
```

输出为 `build/release/bin/SquadLink.exe`，请保留同目录的运行库与插件。要构建调试版，将预设改为 `msvc-debug`、测试目录改为 `build/debug`。

<details>
<summary><strong>Windows 发布包</strong></summary>

先构建 Release。生成 MSI 时，把 WiX 3.14 的 `candle` 和 `light` 加入当前终端的 PATH。

```powershell
cpack --config build/release/CPackConfig.cmake -G ZIP -B dist
cpack --config build/release/CPackConfig.cmake -G WIX -B dist
```

仅初始化当前用户的设备身份时，可执行 `SquadLink.exe --init-device`，此命令不会连接网关。

</details>

<details>
<summary><strong>macOS 和 Linux 原生构建</strong></summary>

准备 C++20 编译器、CMake、Ninja、Qt 6 Widgets 和 libsodium 开发包。具体依赖与升级步骤见[桌面手册](docs/Desktop.md#命令行与原生构建)。

```sh
cmake --preset desktop-release
cmake --build --preset desktop-release
ctest --test-dir build/release --output-on-failure
cpack --config build/release/CPackConfig.cmake -B dist
```

</details>

<details>
<summary><strong>单独构建服务端管理工具</strong></summary>

只需 CMake 和支持 C++20 的编译器，无需 Qt。Linux 构建还会生成同步和名单工具。配置审核、部署与联机验收见[服务器手册](docs/Server.md)。

```sh
cmake -S server -B build/admin
cmake --build build/admin
```

</details>

[测试代码](tests)覆盖身份存储、邀请校验、房间名单、路由、命令行工具和 Qt 离屏交互。离线测试无法验证真实游戏大厅或跨地区延迟。历史记录见 [Windows 验收](docs/Acceptance.md) 与 [macOS / Linux 验收](docs/DesktopAcceptance.md)。

## 许可证

SquadLink 自有代码与文档采用 **[MIT + NO CLAUDE License（MITNC-1.0）](LICENSE)**，标识为 `LicenseRef-MITNC-1.0`。[上游许可](https://github.com/the-shop/mitnc)允许符合条件的使用者修改、分发和商业使用，排除第 2 条所定义的 Anthropic 等主体。再分发时须保留版权及许可声明，并延续第 2 条限制。

该许可属于**源码可用**许可，含有针对特定主体的限制，未满足 [OSI 开源定义](https://opensource.org/osd)第 5 条。第三方组件保留各自的许可，Qt 随附 [LGPLv3](packaging/Qt-LGPL-3.0.txt) 和 [GPLv3](packaging/Qt-GPL-3.0.txt) 文本。

<p align="center"><a href="#快速上手">返回快速上手 ↑</a></p>
