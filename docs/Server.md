# SquadLink 1.4 服务器操作手册

房主可在一台已经拥有 SSH 管理权限的电脑上启用自动同步。玩家只使用设备码和邀请。网关上的同步工具由 OpenSSH 按需调用，和游戏网内的只读名单服务分开运行。

配置自动同步后，可以再部署[固定小队和房间号](Rooms.md)。好友填昵称申请，房主核对后审批，已连接设备继续使用自己的签名邀请。

## 自动同步成员

### 房主操作

- 断开游戏网，打开「房主管理」。标题包含「自动同步」表示使用了本机绑定。填入空位的设备码后，点「复制邀请」。网关确认成功、软件保存房间后，专属邀请才会进入剪贴板。
- 清空位置可移除好友，粘贴新设备码可替换。点击「保存并使用此房间」，核对列表并确认。对应旧设备的访问权限将立即撤销。复制邀请会同步当前整份名单，若还涉及其他位置的修改，会先提示确认。
- 「读取服务器名单」会要求确认后用当前服务器名单替换本机编辑。若其他管理员改过名单，请先记下未保存的设备码，再读取并重新编辑。网关完全相同的重复请求不会触发重载。网络断开可能丢失回执，可以重试相同请求或读取名单核实。
- 同步仅调整游戏成员，不会开放云安全组或处理公网转发。好友仍须能访问服务器的 UDP 51820。未绑定的设备继续使用手动导出流程，导入玩家邀请不具备管理权限。

### 管理员安装

本工具针对现有隔离式 `squadlink-wg.service` 部署。它依赖 `/opt/squadlink/bin/manage check`、`/opt/squadlink/bin/wg`、`/usr/bin/systemctl` 及 root 所有、模式 0600 的 `/etc/wireguard/squadlink.plan`。仅接受现有网关公钥、51820 端口、原房主 .11，无中转地址。请勿应用到不匹配的 wg-quick 部署。

1. 在 Linux 上通过 `cmake -S server -B build/admin` 和 `cmake --build build/admin --target squadlink-sync` 构建。Windows 交叉发布脚本也会生成 Linux x64 静态文件 `build/release/portable/linux-amd64/squadlink-sync`。核对来源和摘要后，让管理员将文件安装到 `/opt/squadlink/bin/squadlink-sync`，root 所有，权限 0700。此程序没有监听端口、常驻服务或定时任务。
2. 只在原本就有网关管理权的房主电脑启用。Qt 通过系统 OpenSSH 以 `root` 使用 22 端口，使用系统用户已有的 `~/.ssh/id_ed25519` 和已核对的主机指纹。禁用口令交互和转发，不读取私钥内容，不把用户输入拼接成远端命令。不要为普通玩家分发服务器密钥。服务器管理权限来自现有 SSH 账号，房主设备码用于防止误操作，不能代替服务器认证。
3. 在该用户的数据目录中创建仅本人可写的 `sync.host`，使用 UTF-8 无 BOM，第一行为网关公网 IPv4，其余两行来自审核过的初始房主名单。只含以下三行，替换示例占位内容，不能含好友或私钥。Windows 目录为 `%LOCALAPPDATA%\SquadLink`，Mac 为 `~/Library/Application Support/SquadLink`，Linux 为 `~/.local/share/SquadLink`。

```text
192.0.2.2
SQUADLINK/1 <服务器公钥> 51820
peer 11 <本机房主设备码>
```

4. 首次使用先读取名单。Windows 可在关闭应用后运行 `SquadLink.exe --check-sync` 做只读诊断。退出码 0 表示名单与本机房间一致，10 表示本机配置或身份不匹配，11 表示无法确认服务端回执，12 表示名单不同。暂停自动同步只需在关闭程序后移走 `sync.host`。不会撤销成员或修改 SSH 设置。

更新器在 `/etc/wireguard` 上获取与手动脚本相同的排他锁，比对磁盘、实际网关与客户端的原名单。实际变更前保存 `squadlink.plan.previous`，原子替换文件并只重载游戏网服务，逐项核对公钥与 /32。更新或复核失败时尝试写回原名单并重新验证。如果提示无法确认恢复，请暂停修改，检查实际配置和备份。

## 隔离部署的实时名单服务

本节适用于已有 `squadlink-wg.service` 且游戏网卡在该服务主进程专属网络命名空间中的部署。使用这种部署时，保留现有网关与名单更新工具，下文通用的 wg-quick 配置流程不适用于此模式。

1. 房主照常把设备码按位置登记，导出完整的 `room.plan`，通过管理工具校验并同步到 WireGuard。好友导入邀请不会自动获得服务器授权。名单服务从网关读取实际生效的成员，旧版有效邀请可继续用。
2. `squadlink-roster` 使用 C++20。Linux 版可执行 `cmake -S server -B build/admin` 和 `cmake --build build/admin --target squadlink-roster`。发布包另附 x86-64 静态程序、`roster-start`、`squadlink-roster.service`。启动脚本要求存在 `/opt/squadlink/bin/wg`、`nsenter`、`setpriv`、`nobody` 账号及正确的隔离网段。
3. 核对文件后，将可执行程序放到 `/usr/local/libexec/squadlink-roster`（0755），脚本放到 `/opt/squadlink/bin/roster-start`（0700），服务定义放到 `/etc/systemd/system/squadlink-roster.service`（0644），均由 root 持有。在 systemd 重新读取服务定义后，先启动名单服务并确认作用范围，再启用它随网关启动。
4. 读取进程每 5 秒取一次允许的 /32 和最近握手时间，按公钥匹配。受限的应答进程只能从单向管道获得七个位置的状态。只响应游戏网内已登记成员向 `10.77.48.1:51821/UDP` 发送的请求。无需在云安全组或公网接口开放 51821。
5. 使用 `systemctl is-active squadlink-roster` 核对服务。宿主机 `ss -lnu` 不应出现 51821，隔离环境中应只看到 `10.77.48.1:51821`。运行中的成员窗口会自动刷新。若未部署此服务，客户端仍能连网并查看已知地址。

```sh
pid=$(systemctl show -p MainPID squadlink-wg | cut -d= -f2)
test "$pid" -gt 1 && nsenter -t "$pid" -n ss -lnu
```

需要回退时执行 `systemctl stop squadlink-roster` 和 `systemctl disable squadlink-roster`，无需停止游戏网关或修改其他服务。

## 一、通用 wg-quick 部署前的环境检查

适用于已经具备 WireGuard 的 Linux 主机。服务器承载其他业务时，先核对变更窗口和恢复方式。下面的检查命令只读。

```sh
uname -r
command -v wg wg-quick ip iptables
wg --version
wg show interfaces
ip -4 route show table all
ip -4 addr show
ss -lun
cat /proc/sys/net/ipv4/ip_forward
iptables -S FORWARD
iptables -t nat -S POSTROUTING
```

- 独占接口名 `squadlink`，确认没有其他业务占用 `10.77.48.0/24` 和选定 UDP 端口。默认 UDP 51820 与 SSH 管理端口相互独立。
- 要求有可用的 WireGuard 内核实现或兼容的用户态实现，还需要 `wg`、`wg-quick`、`ip` 和支持等待锁的 `iptables`。工具能运行不能证明内核可创建隧道。
- CentOS Linux 7 已结束维护。旧内核上需要单独核实模块与当前运行内核的匹配情况。缺少支持时先停在这一步。这份交付不执行内核替换、系统升级或重启。可参考 [CentOS 公告](https://blog.centos.org/2023/04/end-dates-are-coming-for-centos-stream-8-and-centos-linux-7/) 和 [WireGuard 安装说明](https://www.wireguard.com/install/)。
- 服务器必须允许预定的 UDP 入站，且 `net.ipv4.ip_forward` 为 1。转发开关涉及整台主机，配置会在未开启时中止。应由管理员核实其他接口的转发策略。不要直接关闭防火墙或清空已有规则。
- 检查 firewalld、容器网络、云安全组及上游 NAT。若现有防火墙由其他系统集中维护，先把下述规则纳入该系统并审核，避免混用规则管理器。中转只填管理员已核实的游戏公网地址，不填服务器自身、域名或整个网段。

## 二、准备密钥

具备以上条件后，由管理员在服务器本地创建专用密钥。已有密钥时保留原文件。不要发给好友，不要将私钥粘贴到客户端。以下操作参考 [WireGuard 快速入门](https://www.wireguard.com/quickstart/)。

```sh
umask 077
test -d /etc/wireguard || install -d -m 700 /etc/wireguard
# 仅第一次执行。noclobber 会拒绝覆盖已有文件。
( set -C; wg genkey > /etc/wireguard/squadlink.key )
wg pubkey < /etc/wireguard/squadlink.key
```

最后一条的输出为服务器公钥。在 Windows 客户端进入「房主管理」，填写服务器 IPv4、UDP 端口和该公钥。房主占用 .11，好友占用 .12 至 .17。粘贴设备码后按行复制邀请，核对房主指纹。点击「导出服务器配置」，保留文件名 `squadlink.conf`。点击「保存并使用此房间」写入房主本机邀请。

## 三、配置审核和部署

房主可从界面直接导出配置。也可导出公开名单 `room.plan`，用 C++20 命令行工具校验、列出成员或重新生成配置。名单含设备公钥和路由地址，限管理员保管。以下为 Linux 命令，Windows 同名工具为 `squadctl.exe`。若从 Windows 复制 Linux 工具后丢失执行权限，核对来源和校验值后执行 `chmod u+x ./squadctl`。

```sh
./squadctl check room.plan
./squadctl list room.plan
./squadctl render room.plan > squadlink.conf
./squadctl remove room.plan 12 > updated.plan
```

`remove` 输出新名单，原文件不变。不要把输出重定向到输入文件。Windows PowerShell 5.1 建议直接从界面导出，避免重定向改写 UTF-8 编码。修改名单后同步更新房主界面的相应位置，再生成配置，防止后续覆盖。

**部署前必须逐行检查配置。** wg-quick 的钩子将以系统权限运行，只有房主从本机可信工具生成的配置才能使用。不要从好友接收服务器配置。确认以下范围符合现有业务策略。

- 服务端地址固定为 `10.77.48.1/24`，只给每个有效成员分配一个 /32。私钥路径固定在服务器，启动前会核对对应公钥。
- 只允许队内互通，允许从游戏网对服务端发 ICMP 回显请求，阻止从游戏网访问其他主机服务。选填中转只添加明确列出的公网 /32 转发、回程和源地址转换规则。
- 钩子会插入作用于该接口的规则，退出时按规则删除。不要同时使用两个相同网段的配置。首次上线前记录已有规则并保存既有配置的备份。
- 第一次部署使用可信文件传输方式将已审核文件放入管理员工作目录。下例只在目标配置不存在时复制。若已有同名配置，请先检查归属。

```sh
test ! -e /etc/wireguard/squadlink.conf && install -m 600 squadlink.conf /etc/wireguard/squadlink.conf
wg-quick up squadlink
wg show squadlink
```

若启动失败，检查接口、路由和防火墙，避免重复追加规则。若接口仍在，先执行 `wg-quick down squadlink`。按已审核配置中的 PostDown 逐一核对残留规则。回退或更新时先用原配置执行 down，备份后替换配置再 up。若新配置启动失败，恢复旧配置再 up。勿对其他接口执行 down。不要将含有钩子的文件直接传给 `wg setconf`。

## 四、联机验收

1. 房主与至少一位异地好友各自导入专属邀请并分别连接。在服务器检查 `wg show squadlink latest-handshakes`，两端应有新的握手。先测试两人，再逐步扩展到 7 人。
2. Windows 上用 `Get-NetIPAddress -InterfaceAlias SquadLink` 核对本机地址，用 `Get-NetRoute -InterfaceAlias SquadLink` 核对游戏网段。测试到服务器和房主的连通性。若对方阻止 ICMP，另用实际游戏会话验证。
3. 确认本机默认出口保持不变。只有勾选中转并确认目标后，才应出现该组 /32 路由。检查服务器对应目标的转发计数，并实际加入游戏。
4. 断网再恢复，观察握手、自动重连与取消。手动断开或退出后，确认临时适配器和关联路由消失。断开后目标地址恢复原有系统路由。
5. 在房主侧清空一名好友的设备码并重新部署。确认被移除成员的旧邀请不能再次完成握手。正常成员仍可重连。
