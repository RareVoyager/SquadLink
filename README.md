# SquadLink（开黑链）

面向小队好友异地 Steam 联机的轻量级 C++ / Qt 6 原生桌面客户端项目，底层基于 WireGuardNT 与 libsodium。

## 目录结构

```text
SquadLink/
├── src/
│   ├── tunnel/
│   │   └── Tunnel.cpp      # 原生 WireGuardNT + libsodium 隧道桥接库 (SquadTunnel.dll)
│   └── ui/
│       └── Main.cpp        # Qt 6 Widgets 原生桌面前端 (SquadLink.exe)
├── resources/
│   ├── app.ico             # 应用图标
│   ├── app.rc              # Windows 可执行文件图标资源清单
│   └── resources.qrc       # Qt 嵌入资源清单
└── scripts/
    ├── fetch_deps.ps1      # 下载并校验官方 WireGuardNT 1.1 与 libsodium 1.0.22 依赖
    └── build.ps1           # MSVC 2022 x64 + Qt 6.8.3 一键编译与部署脚本
```

## 构建环境要求

- Windows 10 / 11 x64
- Visual Studio 2022 Build Tools（MSVC v143 x64 工具链与 Windows SDK）
- Qt 6.8.3 `msvc2022_64`（默认路径 `D:\software\dev\Qt\6.8.3\msvc2022_64`，可通过 `$env:QTROOT` 覆盖）

## 快速编译

```powershell
# 1. 首次在干净目录拉取并校验第三方依赖（若已有 deps/ 可跳过）
.\scripts\fetch_deps.ps1

# 2. 编译 SquadTunnel.dll 与 SquadLink.exe，并自动部署 Qt 运行库到 dist/
.\scripts\build.ps1
```

编译完成后，直接双击 `dist\SquadLink.exe` 即可打开前台界面。

> 说明：`deps/`、`build/`、`dist/` 均已纳入 `.gitignore`，Git 仅追踪纯源码、资源与构建脚本。

## 开源协议与第三方组件

- **本项目源码**：采用 **[GNU General Public License v3.0 (GPLv3)](LICENSE)** 开源。任何二次修改或再分发均须遵循 GPLv3 协议公开完整对应源代码。
- **附加许可例外**：依据 GPLv3 第 7 条，本项目附带 **[COPYING.EXCEPTION](COPYING.EXCEPTION)**，允许将本项目与 WireGuard LLC 官方发布的预编译 `wireguard.dll` 链接并一同分发。
- **第三方组件许可证**：
  - **Qt 6**（`Qt6Core` / `Qt6Gui` / `Qt6Widgets` 及对应插件）：GNU GPLv3 / LGPLv3（https://www.qt.io/）
  - **WireGuardNT**：`wireguard.h` 为 `GPL-2.0 OR MIT`，官方预编译 `wireguard.dll` 遵循 WireGuardNT Prebuilt Binaries License（分发时随包附带 `WireGuard-LICENSE.txt`）
  - **libsodium**：ISC License（分发时随包附带 `libsodium-LICENSE.txt`）
  - **MSVC v143 Runtime**：Microsoft Visual Studio Redistributable

