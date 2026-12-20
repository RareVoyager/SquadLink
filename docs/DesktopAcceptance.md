# SquadLink 1.4 桌面版验收

本次统一了 Windows、macOS、Linux 的 Qt Widgets 界面。配对、房间、房主管理、队伍成员和主题由同一组 C++20 源文件构建。Windows 保留 WireGuardNT 和 UAC，Linux 通过授权助手启停，macOS 由官方 WireGuard 应用启停。[安装和升级说明](Desktop.md) 列出了各端步骤。

## 1.4 自动同步

- Windows Debug 和 Release 各 21 项 CTest 通过。覆盖新增、撤销、重复提交、拒绝更改房主及网关、拒绝中转、冲突处理、回滚、无效回执、移除确认与重新读取名单。
- 在隔离 Debian 虚拟机内运行真实更新工具，模拟网关命令及一次重载失败，核对文件、备份和恢复结果。不会用生产名单做增删测试。
- 在现有云网关上通过 SSH 验证只读查询及完全相同的名单重复提交。Windows 发布客户端的只读诊断返回 0。验证时未新增、移除或替换线上成员。

## 1.3 跨平台基线

| 项目 | 已验证 | 验证范围 |
| --- | --- | --- |
| 共用界面 | 解锁、错误密码重试、配对、无效邀请拒绝、三种游戏切换、成员预览、复制、房主管理和邀请签发通过 | Debian 12 内存虚拟机，Qt 6.4.2 离屏插件，测试身份 |
| 历史数据 | 1.2.0 生成的设备及玩家邀请可在升级到 1.3.0 后使用。旧房主名单、签名身份和游戏选择可读取，缺少身份时禁止覆盖已有数据 | 旧安装包升级和临时目录测试。未读取用户的真实私钥 |
| Linux 连接 | Qt 按钮触发真实 WireGuard 握手，2 / 7 名单和网关 Ping 成功。断开、授权取消、进程意外退出、同名设备和 /32 路由冲突处理通过 | 测试网关在另一网络命名空间，使用合成的成员握手时间。用测试管道模拟 polkit 授权，未测真实授权弹窗 |
| Linux 打包 | dpkg 解包、覆盖升级、程序启动、单实例锁、命令行连接、卸载保留身份通过 | 无外部网卡和主机磁盘。未在真实 Ubuntu 桌面在线执行 APT 安装或验证 Wayland、X11 |
| macOS 打包 | 应用、QtCore、QtGui、QtWidgets、QtDBus、Cocoa 及 ICO 插件都包含 arm64 和 x86_64。已检查最低系统版本、引用路径、签名代码页及资源摘要 | Windows 交叉编译，ad hoc 本地签名，无 Developer ID 和 Apple 公证。未在 Mac 上运行 |
| Mac 临时配置 | 在临时目录验证创建、匹配后清理和保护同名无关文件 | 在 Linux 上运行相同 C++ 逻辑，未调用真实的 WireGuard.app |
| Windows 回归 | Debug 和 Release 各 19 项 CTest 通过，包含关联的邀请、路由、连接生命周期与成员功能 | 使用离线测试，未触发真实 UAC 或改变主机网卡 |

测试没有连接现有云服务器。虚拟机延迟仅用于确定 Ping 能够收到回复，不能用于预测实际联机延迟。

## 复核

在 Windows x64 上使用 PowerShell 7 和 Python 3.10 以上版本。准备 Qt 6.8 的 rcc、curl 和 tar。若已有 Windows Release CMake 缓存或已设置 QTDIR，可省略 QtRoot 参数。

```powershell
./packaging/build-desktop.ps1 -QtRoot 'D:\Software\DevKit\Qt\Qt6\6.8.3\msvc2022_64'
python.exe tests/VerifyDesktopPackages.py
```

脚本会按固定 SHA-256 校验首次下载的构建工具、Debian 构建依赖和 Mac Qt 6.8.3 框架。Qt 客户端位于 `build/release/qt`，Linux 静态助手在 `build/release/portable/linux-amd64`，安装包在 `dist`。本机原生 CMake 流程见安装说明。常规 CTest 使用临时目录进行离线测试，真实握手单独在一次性虚拟机中验证。

## 目标机待验收

1. 在 Intel 和 Apple 芯片 Mac 上分别执行 `codesign --verify --deep --strict --verbose=2 /Applications/SquadLink.app`，验证系统启动策略、中文显示、导入、启停与游戏网卡状态同步。
2. 在 Ubuntu 和 Debian 图形桌面检查安装依赖、应用菜单、剪贴板和真实的 polkit 允许与拒绝操作。
3. 使用专用测试网关和独立设备位置，在不同系统上互查名单、互 Ping 并进行实际游戏联机。连接前后对照默认路由、DNS 和其他 VPN。Mac 需在 WireGuard 中主动停用。
