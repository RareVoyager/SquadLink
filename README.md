# SquadLink（开黑链）

面向小队好友异地 Steam 联机的轻量级 C++17 / Qt 6 原生桌面客户端项目，底层基于 WireGuardNT 与 libsodium，使用标准 **CMake** 构建。

## 目录结构

```text
SquadLink/
├── CMakeLists.txt              # CMake 主构建脚本（自动构建 DLL、生成 Digest.h 与部署运行库）
├── CMakePresets.json           # MSVC x64 Release / Debug 构建预设（CLion / VS Code / CLI 通用）
├── cmake/
│   ├── GenDigest.cmake         # 构建期自动计算 SquadTunnel.dll SHA-256 并生成 Digest.h
│   └── DeployRuntime.cmake     # 构建后自动复制 wireguard.dll、许可证并执行 windeployqt
├── 3rdparty/                   # 精简后的 x64 第三方预编译依赖（共 ~4.4 MiB，免联网下载）
│   ├── libsodium/              # libsodium 1.0.22 头文件、静态库与 ISC 许可证
│   └── wireguard-nt/           # WireGuardNT 1.1 头文件、wireguard.dll 与预编译协议
├── src/
│   ├── tunnel/
│   │   └── Tunnel.cpp          # 原生 WireGuardNT + libsodium 隧道桥接库 (SquadTunnel.dll)
│   └── ui/
│       └── Main.cpp            # Qt 6 Widgets 原生桌面前端 (SquadLink.exe)
├── resources/
│   ├── app.ico                 # 应用图标
│   ├── app.rc                  # Windows 可执行文件图标资源
│   └── resources.qrc           # Qt 嵌入资源清单（CMake AUTORCC 自动编译）
├── LICENSE                     # GNU General Public License v3.0
└── COPYING.EXCEPTION           # 针对官方预编译 wireguard.dll 的 GPLv3 第 7 条附加许可
```

## 构建环境要求

- Windows 10 / 11 x64
- Visual Studio 2022（或 Build Tools，含 MSVC v143 x64 工具链与 Windows SDK）
- CMake ≥ 3.21 + Ninja（CLion / Visual Studio 均自带）
- Qt 6.8.3 `msvc2022_64`（若本机路径不是 `D:/software/dev/Qt/6.8.3/msvc2022_64`，可新建未纳管的 `CMakeUserPresets.json` 或传入 `-DCMAKE_PREFIX_PATH=...` 覆盖）

## 构建方式

### 方式一：CLion / IDE 直接打开（推荐）

1. 在 CLion 中选择 **Open** 打开本目录，工具链选用 **Visual Studio (amd64)**；
2. CLion 会自动识别 [CMakePresets.json](CMakePresets.json) 中的 `msvc-release` 与 `msvc-debug` 预设；
3. 直接点击构建或运行/断点调试，产物输出在 `build/msvc-release/bin/SquadLink.exe`（或 `build/msvc-debug/bin/SquadLink.exe`）。

### 方式二：命令行构建

在 **Visual Studio x64 Native Tools Command Prompt**（或先执行 `vcvars64.bat` 的终端）中运行：

```powershell
# Release 构建
cmake --preset msvc-release
cmake --build --preset msvc-release

# 或 Debug 构建
cmake --preset msvc-debug
cmake --build --preset msvc-debug
```

构建完成后，直接双击 `build\msvc-release\bin\SquadLink.exe` 即可打开前台界面。

## 开源协议与第三方组件

- **本项目源码**（`src/`、`cmake/`、`CMakeLists.txt`、`resources/`）：采用 **[GNU General Public License v3.0 (GPLv3)](LICENSE)** 开源。任何二次修改或再分发均须遵循 GPLv3 协议公开完整对应源代码。
- **附加许可例外**：依据 GPLv3 第 7 条，本项目附带 **[COPYING.EXCEPTION](COPYING.EXCEPTION)**，允许将本项目与 WireGuard LLC 官方发布的预编译 `wireguard.dll` 链接并一同分发。
- **第三方组件许可证**（`3rdparty/` 目录下文件各自遵循其原协议，不属于 GPLv3）：
  - **Qt 6**（`Qt6Core` / `Qt6Gui` / `Qt6Widgets` 及对应插件）：GNU GPLv3 / LGPLv3（https://www.qt.io/）
  - **WireGuardNT**（`3rdparty/wireguard-nt/`）：`wireguard.h` 为 `GPL-2.0 OR MIT`，官方预编译 `wireguard.dll` 遵循 `3rdparty/wireguard-nt/LICENSE.txt`（WireGuardNT Prebuilt Binaries License）
  - **libsodium**（`3rdparty/libsodium/`）：ISC License（见 `3rdparty/libsodium/LICENSE`）
  - **MSVC v143 Runtime**：Microsoft Visual Studio Redistributable
