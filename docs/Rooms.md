# 固定小队和房间号

两种入口接入同一个小队。每个隔离的 WireGuard 网关对应一个房间，一名房主管理六个好友位置。不同小队需要各自的隔离网关和公钥。房间号在同一个房间服务内唯一，与游戏生成的大厅码无关。

| 给好友发什么 | 好友第一次打开 | 以后怎么连 |
| --- | --- | --- |
| 已带固定小队配置的客户端 | 只填昵称，点「加入小队」 | 选游戏，点「连接游戏网」 |
| 只带服务地址的客户端 | 填昵称和六位房间号 | 同上 |
| 通用客户端 | 点「导入房主发来的小队配置」，也可直接填写 HTTPS 服务地址和房间号 | 同上 |

房主可在「小队管理」导出两类 `squadlink-rooms.json`。固定小队配置包含 HTTPS 服务地址、房间号和房主签名公钥。房间号模式的配置只包含服务地址。它们都不包含密码、私钥或 SSH 管理权限。通过可信渠道发送，首次导入时核对服务地址和房主指纹。

在 Windows 上可把配置放在解压后的 `SquadLink.exe` 旁，再将整个客户端目录打成 ZIP 给朋友。只使用干净的客户端发布包，切勿打包个人数据目录。macOS 和 Linux 推荐使用应用内导入。客户端优先读取个人目录，其次读取程序目录。更换小队时切到「输入房间号」即可重新导入。

## 换电脑与恢复码

好友首次使用昵称申请，房主同意后自动创建账号。昵称可以重名，用户 ID 在换绑时保持不变。每个账号同时绑定一台设备。日常连接不需要输入密码或恢复码，旧版的设备码和专属邀请仍可单独使用。

1. **旧电脑** 打开「管理邀请 → 查看恢复码」，将小队地址、房间号和恢复码一起保存到密码管理器。恢复码只保存在本机加密账号记录中，导出给好友的配置不含它。
2. **新电脑** 导入同一份固定小队配置，或填好相同的服务地址和六位房间号。点「换电脑 · 使用恢复码」，确认服务地址后粘贴恢复码，点「申请换绑到这台电脑」。无需再填昵称。
3. **房主** 在「小队管理」查看「换绑待审」，通过语音核对新设备标识再同意。拒绝或撤回不影响原设备。网关在原位置替换公钥，确认后才发放新邀请，即使小队已满也能换绑。
4. **新电脑** 收到邀请后重新备份恢复码。上次的恢复码和领取凭证已失效。原电脑可能仍显示本地邀请，但旧公钥已从该位置移除。

<p align="center">
  <img src="images/recovery-team.png" width="330" alt="固定小队换电脑流程，核对服务地址后提交恢复码">
</p>

恢复码丢失且无法使用旧电脑时，请房主移除旧设备，再以新账号加入。手动配对的旧成员和房主没有这类恢复码。恢复码只用于提出换绑申请，不能用于房主管理。

## 房主操作

1. 管理员完成下方部署。按[服务器手册](Server.md)绑定 `sync.host`，在「房主管理」读取网关名单并「保存并使用此房间」。首次使用必须保留已登记的成员。
2. 在主界面进入「小队管理」，填写小队名称、自选六位数字房间号和 HTTPS 服务地址。例如 `https://team.example.org`，不加路径和末尾斜杠。
3. 导出固定小队配置，或给好友发送服务地址和房间号。好友申请后，窗口每 15 秒刷新一次，也可以手动刷新。审批前通过语音核对好友界面上的八位设备标识，昵称不能证明身份。
4. 点击「同意」。客户端读取当前名单并选择空位，用本机签名身份签发专属邀请。网关确认该设备已经登记，客户端才会将邀请交给服务端。好友端每 4 秒查询，固定小队会自动核对房主签名，房间号模式还需人工核对指纹。已配对设备无需房主保持客户端在线。
5. 「暂停申请」阻止新申请，已有成员仍可连接。拒绝申请不会占用位置。移除成员会先停止交付邀请，再更新网关并释放位置。被移除的设备可重新申请，仍需审批。

房主可点击「小队管理 → 操作记录」查看最近 50 条记录，包括申请、换绑、审批、网关未确认和移除。服务按小队隔离记录。未建档的申请人显示为「申请人」，可按申请编号核对。记录中不保存邀请、领取凭证、恢复码或设备公钥。

<p align="center">
  <img src="images/room-audit.png" width="570" alt="房主操作记录示例，网关未确认时保留待重试状态">
</p>

「小队管理」显示通过新流程登记的好友。原来手动加入的设备保留，网关已有位置不会被覆盖。请从小队管理移除新成员，避免手动修改同一位置。网关实际名单决定网络访问权，单独删除数据库行无法撤销 WireGuard 访问。

## 服务器准备

本功能需要已有的 `squadlink-wg.service` 隔离网关、`squadlink-sync` 和房主端现有的 SSH 管理通道，部署要求见 [Server.md](Server.md#管理员安装)。普通 `wg-quick` 部署可继续使用「高级」手动配对。这里的服务没有安装网卡或修改防火墙的权限。服务端不持有房主签名私钥。

```text
好友客户端 ── HTTPS 443 ── Nginx ── 127.0.0.1:8787 ── 房间服务 ── SQLite / MySQL
房主客户端 ── SSH ──────── squadlink-rooms-admin ─────────────── 同一数据库
房主客户端 ── SSH ──────── squadlink-sync ───────────────────── WireGuard
各台电脑 ──── UDP 51820 ── 游戏网关
```

以下是 Ubuntu 的部署示例。在仓库根目录操作，默认使用本机 SQLite，首次启动自动建表。已有服务需先确认账号、端口、数据库名和站点配置没有冲突。不要向公网开放 MySQL 或 `8787`。

### 构建可选服务

管理工具使用 C++20。新增服务使用 [cpp-httplib](https://github.com/yhirose/cpp-httplib)、[nlohmann/json](https://github.com/nlohmann/json)、libsodium 和 SQLite。选择 MySQL 扩展时额外链接 MySQL C API。它们只在开启 `SQUADLINK_ROOMS` 时需要。客户端通过系统 curl 请求 HTTPS，不链接数据库驱动。

```sh
sudo apt install build-essential cmake libsqlite3-dev libsodium-dev nlohmann-json3-dev curl
mkdir -p build/room-http
curl -fLsS https://raw.githubusercontent.com/yhirose/cpp-httplib/v0.20.1/httplib.h -o build/room-http/httplib.h
echo '7d3f813d05dad23b9c66eb6d9c1ff3d66f6acfaf6e5900ce960f7990e78079ea  build/room-http/httplib.h' | sha256sum -c -
cmake -S server -B build/room-server -DCMAKE_BUILD_TYPE=Release -DSQUADLINK_ROOMS=ON \
  -DSL_HTTP_HEADER_ONLY=ON -DSL_HTTP_INCLUDE="$PWD/build/room-http"
cmake --build build/room-server --target squadlink-rooms -j2
sudo install -m 0755 build/room-server/rooms/squadlink-rooms /opt/squadlink/bin/
sudo install -m 0700 server/rooms/squadlink-rooms-admin /opt/squadlink/bin/
```

如系统已经提供带 `cpp-httplib.pc` 的开发库和 pkg-config，可省略下载步骤及两个 `SL_HTTP_` 参数。服务端脚本使用 LF 行尾。

### 五张业务表与事务

[Database.h](../server/rooms/Database.h) 定义数据库和事务接口。每次请求独立开启事务，在网关操作前提交。SQLite 写事务使用 `BEGIN IMMEDIATE`，MySQL 对小队行加锁。两种驱动共用 [Service.cpp](../server/rooms/Service.cpp) 的审批逻辑和参数化查询。时间统一记录为 Unix 秒。

| 业务表 | 主要内容 | 约束 |
| --- | --- | --- |
| `sl_users` | 稳定用户 ID、昵称、当前设备公钥、恢复码摘要、状态 | 一个有效公钥只能绑定一个账号。新申请获批时建档，移除后清除绑定 |
| `sl_teams` | 小队名、六位房间号、房主 ID、网关公钥、服务地址、人数上限、申请开关 | 房间号保留前导零，网关公钥唯一 |
| `sl_team_members` | 小队与账号关系、席位、状态、加入时间 | 同一小队内用户和位置各自唯一。房主占 .11，好友使用 .12 至 .17 |
| `sl_requests` | 新入队或换绑申请、设备变更、领取凭证摘要、流程状态、短期邀请、审批人 | 同一小队同一设备仅一条有效申请，同一用户仅一条待处理换绑 |
| `sl_logs` | 操作人、所属小队、操作、申请编号、结果、时间 | 与对应业务变化一同提交。仅房主命令提供查询 |

首次加入经过 `pending → adding → approved`。换绑复用原成员位置，在网关确认前标记为 `replacing`。移除经过 `removing → removed`。网关暂时不可用或回执丢失时，请在原申请上重试。重试只接受原设备或目标设备，遇到第三台设备会停止。审批期间释放数据库锁，SSH 不占用长事务。

待审批申请 20 分钟有效。房主确认后有 20 分钟领取邀请。服务端在查询时检查时限，在后续申请或管理操作时清除过期邀请和超过一天的终态记录。已经保存的邀请可以继续使用。等待中的申请可在客户端重启后继续查询。

### 默认存储 SQLite

建表脚本 [sqlite.sql](../server/rooms/sqlite.sql) 随程序编译。直接运行默认在当前目录创建 `squadlink.db`，也可用 `SL_SQLITE_PATH` 指定文件。生产环境应使用专用目录和绝对路径，确保房间服务与管理命令指向同一文件。下面的服务模板使用 `/var/lib/squadlink/rooms`。

```ini
SL_DB_DRIVER=sqlite
SL_SQLITE_PATH=/var/lib/squadlink/rooms/squadlink.db
SL_HTTP_PORT=8787
```

将上述配置保存为 `/etc/squadlink/rooms.env`。无需 MySQL 账号或 `rooms-admin.env`。管理命令使用同一受限系统用户访问 SQLite 文件。首次建表在事务内完成，拒绝接管已有无版本表的数据库或不支持的 schema 版本。

### 可选扩展 MySQL

额外安装 `libmariadb-dev` 或兼容的 MySQL 开发库，在上述 CMake 配置命令追加 `-DSQUADLINK_WITH_MYSQL=ON` 并重新构建。此构建仍默认选 SQLite。启用 MySQL 时，HTTP 服务和管理命令均需显式设置 `SL_DB_DRIVER=mysql`。不支持的驱动、缺失的库或旧版 MySQL 配置会使启动失败，避免静默切换到空库。两个后端不自动同步或迁移，旧三表版本请先备份并单独迁移，勿直接覆盖。

使用 MySQL 8.0.22 或更新版本。以数据库管理员身份先创建独立库，在该库中运行仓库的 `server/rooms/schema.sql`。重复执行建表脚本不会清空已有数据。已有同名表时先核对结构，脚本不会自动迁移旧表。

```sql
CREATE DATABASE squadlink CHARACTER SET utf8mb4;
USE squadlink;
SOURCE server/rooms/schema.sql
```

数据库管理员为两个本机账号分别生成独立随机密码，替换以下占位符。MySQL 只需要接受来自回环地址的连接。账号限于本项目表。SSH 管理程序与 HTTP 进程使用不同的本机用户和数据库账号。

```sql
CREATE USER 'sl_guest'@'127.0.0.1' IDENTIFIED BY '<HTTP 账号的随机密码>';
CREATE USER 'sl_admin'@'127.0.0.1' IDENTIFIED BY '<管理账号的随机密码>';
GRANT SELECT ON squadlink.sl_users TO 'sl_guest'@'127.0.0.1';
GRANT SELECT, UPDATE (updated_at) ON squadlink.sl_teams TO 'sl_guest'@'127.0.0.1';
GRANT SELECT ON squadlink.sl_team_members TO 'sl_guest'@'127.0.0.1';
GRANT SELECT, INSERT, UPDATE, DELETE ON squadlink.sl_requests TO 'sl_guest'@'127.0.0.1';
GRANT INSERT ON squadlink.sl_logs TO 'sl_guest'@'127.0.0.1';
GRANT SELECT, INSERT, UPDATE ON squadlink.sl_users TO 'sl_admin'@'127.0.0.1';
GRANT SELECT, INSERT, UPDATE ON squadlink.sl_teams TO 'sl_admin'@'127.0.0.1';
GRANT SELECT, INSERT, UPDATE, DELETE ON squadlink.sl_team_members TO 'sl_admin'@'127.0.0.1';
GRANT SELECT, INSERT, UPDATE, DELETE ON squadlink.sl_requests TO 'sl_admin'@'127.0.0.1';
GRANT SELECT, INSERT ON squadlink.sl_logs TO 'sl_admin'@'127.0.0.1';
```

MySQL 模式使用两个配置文件。用管理员编辑器创建 `/etc/squadlink/rooms.env` 和 `/etc/squadlink/rooms-admin.env`，后者将账号改成 `sl_admin` 并填写对应密码。使用十六进制随机密码，不要把密码放进仓库。

```ini
SL_DB_DRIVER=mysql
SL_DB_NAME=squadlink
SL_DB_USER=sl_guest
SL_DB_PASSWORD=<本机数据库随机密码>
SL_DB_PORT=3306
SL_HTTP_PORT=8787
```

### 启动与反向代理

以下命令供管理员在准备部署时使用。先建系统用户和配置目录，再按选定的存储方式写入配置。已经存在的用户或目录无需重新创建。

```sh
sudo useradd --system --user-group --no-create-home --shell /usr/sbin/nologin squadlink-rooms
sudo install -d -m 0755 /etc/squadlink
sudo install -d -o squadlink-rooms -g squadlink-rooms -m 0700 /var/lib/squadlink/rooms
# 在此写入 rooms.env
sudo chown root:squadlink-rooms /etc/squadlink/rooms.env
sudo chmod 0640 /etc/squadlink/rooms.env
```

仅 MySQL 模式需要另一个系统用户。管理员脚本在 MySQL 模式读取以下专用文件。

```sh
sudo useradd --system --user-group --no-create-home --shell /usr/sbin/nologin squadlink-room-admin
# 在此写入 rooms-admin.env
sudo chown root:squadlink-room-admin /etc/squadlink/rooms-admin.env
sudo chmod 0640 /etc/squadlink/rooms-admin.env
```

完成配置后，按需安装服务单元。若自定义 SQLite 目录，请同步调整单元中的 `ReadWritePaths`。

```sh
sudo install -m 0644 server/rooms/squadlink-rooms.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now squadlink-rooms
sudo systemctl is-active squadlink-rooms
```

使用独立域名和受信任的 HTTPS 证书，将 `server/rooms/nginx.conf.example` 的限速区放在 Nginx 的 `http` 块，示例 `location` 去掉注释后放在对应 TLS 站点。核对反代端口，再用 `sudo nginx -t` 检查，确认后重新加载站点。只代理 `POST /v1/join`、`POST /v1/status` 和 `POST /v1/cancel`。不要记录请求体、邀请、恢复码或领取凭证。房主管理只通过 SSH 固定命令读取标准输入。

## 验收

- 在两台不同设备分别走固定小队和房间号流程，测试拒绝、撤回、同意、重启、暂停申请和移除。先测网关，再测房主，最后在游戏内进房。
- 验证移除后原设备不能再与网关握手。仅看数据库状态不足以确认撤销。
- 在新设备验证拒绝、撤回、原位换绑、旧恢复码失效、网关回执丢失后重试。核对「操作记录」不含敏感内容。

### 本地自动测试

使用独立的 `server` 构建目录并检测到 Python 3 时，可以执行 `ctest --test-dir build/room-server -R rooms-sqlite --output-on-failure`。测试覆盖自动建库、错误配置拒绝启动、审批并发、满员换绑、恢复码轮换和撤销。

以下命令默认创建独立的临时 SQLite 数据库，使用回环 HTTP 端口和本地 `--admin` 命令。测试结束后关闭进程并清理临时文件。

```sh
python3 server/rooms/test_service.py build/room-server/rooms/squadlink-rooms
```

MySQL 测试需预建独立的空白 `sl_test` 库并执行 `schema.sql`，用 `sl_test` 替换上面的授权库名。设置 `SL_DB_DRIVER=mysql`、`SL_DB_NAME=sl_test`、`SL_DB_USER=sl_admin`、`SL_DB_PASSWORD`、`SL_TEST_GUEST_PASSWORD` 和测试端口 `SL_DB_PORT`，再执行同一命令。测试只连接本机，写入的测试数据不自动回滚。勿指向实际业务库。

Windows 可将 `QT_PLUGIN_PATH` 指向 Qt 的 `plugins` 目录，并将 `SquadTests.exe` 的路径作为第二个参数。此时还会联测 Qt、真实签名邀请、账号保存、设备换绑和两类失败重试。SSH 与 WireGuard 由本地模拟替代。
