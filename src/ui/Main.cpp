// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 小狗琦士
// 本文件遵循 GNU GPLv3 开源协议（见根目录 LICENSE），并附带针对官方预编译
// wireguard.dll 的 GPLv3 第 7 条附加许可（见根目录 COPYING.EXCEPTION）。
// ============================================================================
// SquadLink（开黑链）- Qt 6 Widgets 原生桌面客户端入口
// ----------------------------------------------------------------------------
// 说明：
//   1. 本程序采用纯 C++17 + Qt 6 Widgets 编写，编译为 Windows 原生 GUI 可执行文件，
//      支持直接双击运行、居中显示在前台、显示任务栏图标并响应完整界面交互。
//   2. 启动时校验并加载同目录的 SquadTunnel.dll 与 wireguard.dll，优先读取本地
//      DPAPI 加密配置（兼容 PL1. 邀请码格式）；若未配置本地数据时则优雅降级为
//      离线演示模式，不报错闪退。
//   3. 当前版本聚焦于独立 C++ 项目结构与 Qt 前端交互预览，后续可在此基础上直接
//      接入 Tunnel.cpp 导出的 StartLink / StopLink / Handshake 完成全功能联机。
// ============================================================================

#define WIN32_LEAN_AND_MEAN // 精简 Windows 头文件，减少编译耗时并避免宏冲突
#define NOMINMAX            // 禁用 Windows 的 min/max 宏，防止与 C++ 标准库冲突
#include <windows.h>
#include <wincrypt.h>       // Windows DPAPI 解密接口 CryptUnprotectData

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QWidget>
#include <utility>

#include "Digest.h" // 由 CMake 构建期 (cmake/GenDigest.cmake) 自动生成，包含 SquadTunnel.dll 的 SHA-256 常量 TUNNEL_HASH

// ----------------------------------------------------------------------------
// 原生隧道库 (SquadTunnel.dll) 导出的函数签名
// ----------------------------------------------------------------------------
using PrepareFn = DWORD (*)(const wchar_t*);                     // 校验并预加载 wireguard.dll
using CodeFn    = int (*)(const unsigned char*, unsigned char*); // 由 32 字节私钥推导公钥（设备码）

// 官方 WireGuardNT 1.1 (amd64) wireguard.dll 的固定 SHA-256 摘要，防止加载被篡改的 DLL
static constexpr const char* kWireGuardSha256 =
    "b1b85e072c45d81358be29d94c599dc76652f912be8c0f0a41e2d5d89a6461d3";

// 读取整个文件为字节数组；打开失败时返回空数组并置 ok = false
static QByteArray readAllBytes(const QString& path, bool& ok) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        ok = false;
        return {};
    }
    ok = true;
    return file.readAll();
}

// 计算 SHA-256 原始摘要（32 字节）
static QByteArray sha256(const QByteArray& data) {
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256);
}

// 使用 Windows DPAPI (CryptUnprotectData) 解密由当前登录用户加密的 .bin 文件
static QByteArray decryptDpapiFile(const QString& path, bool& ok) {
    QByteArray ciphertext = readAllBytes(path, ok);
    if (!ok || ciphertext.isEmpty()) {
        ok = false;
        return {};
    }
    DATA_BLOB in{static_cast<DWORD>(ciphertext.size()),
                 reinterpret_cast<BYTE*>(ciphertext.data())};
    DATA_BLOB out{};
    // CRYPTPROTECT_UI_FORBIDDEN 表示静默解密，不弹出系统提示框
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        ok = false;
        return {};
    }
    QByteArray plain(reinterpret_cast<const char*>(out.pbData),
                     static_cast<int>(out.cbData));
    // 立即擦除明文缓冲区再释放，避免私钥残留于堆内存中
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    ok = true;
    return plain;
}

// ----------------------------------------------------------------------------
// Profile：加载原生隧道库、校验 SHA-256 并解析本机加密配置
// ----------------------------------------------------------------------------
struct Profile {
    QByteArray key;                          // 32 字节设备私钥（析构时主动清零）
    QString code;                            // Base64 编码的设备码（发给房主配对用）
    QString localIp  = "10.77.48.14";        // 本机虚拟局域网 IP
    QString hostIp   = "10.77.48.11";        // 房主虚拟局域网 IP
    QString relayTip = "未加载中转路由列表"; // 勾选框悬停提示的中转地址
    int game         = 2;                    // 默认游戏：0=超级鸡马, 1=胡闹厨房2, 2=速速上菜
    bool nativeReady = false;                // SquadTunnel.dll 与 wireguard.dll 是否校验加载成功
    bool fromFixture = false;                // 是否成功从本地 DPAPI 数据加载
    QString statusSummary;                   // 供底部提示条显示的初始化结果说明

    // 尝试加载原生库与配置；任何一步缺失都会安全降级，保证双击始终可打开窗口
    void load() {
        const QString base      = QCoreApplication::applicationDirPath() + "/";
        const QString nativeDll = base + "SquadTunnel.dll";
        const QString wgDll     = base + "wireguard.dll";

        // 第 1 步：校验并加载同目录的 SquadTunnel.dll 与 wireguard.dll
        bool okNative = false, okWg = false;
        QByteArray nativeBytes = readAllBytes(nativeDll, okNative);
        QByteArray wgBytes     = readAllBytes(wgDll, okWg);

        CodeFn derivePublicKey = nullptr;
        if (okNative && okWg &&
            sha256(nativeBytes).toHex() == TUNNEL_HASH &&
            sha256(wgBytes).toHex() == kWireGuardSha256) {
            // 仅从系统目录搜索其依赖项，降低 DLL 劫持风险
            HMODULE lib = LoadLibraryExW(nativeDll.toStdWString().c_str(),
                                         nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (lib) {
                auto prepare    = reinterpret_cast<PrepareFn>(GetProcAddress(lib, "Prepare"));
                derivePublicKey = reinterpret_cast<CodeFn>(GetProcAddress(lib, "PublicKey"));
                if (prepare && derivePublicKey && prepare(wgDll.toStdWString().c_str()) == 0) {
                    nativeReady = true;
                }
            }
        }

        // 第 2 步：查找本地加密数据目录（exe 同目录 fixture/ 或当前工作目录 fixture/）
        QString fixtureDir;
        const QStringList candidates = {
            base + "fixture",
            QDir::cleanPath(base + "../fixture"),
            QDir::currentPath() + "/fixture"
        };
        for (const QString& dir : candidates) {
            if (QFileInfo::exists(dir + "/device.bin") &&
                QFileInfo::exists(dir + "/invite.bin")) {
                fixtureDir = dir;
                break;
            }
        }

        // 第 3 步：若原生库与 DPAPI 数据均就绪，执行真实解密与邀请校验
        if (nativeReady && !fixtureDir.isEmpty()) {
            bool okKey = false, okInvite = false, okChoice = false;
            key              = decryptDpapiFile(fixtureDir + "/device.bin", okKey);
            QByteArray token = decryptDpapiFile(fixtureDir + "/invite.bin", okInvite);
            QByteArray pick  = decryptDpapiFile(fixtureDir + "/choice.bin", okChoice);

            QByteArray pub(32, 0);
            if (okKey && key.size() == 32 &&
                derivePublicKey(reinterpret_cast<const unsigned char*>(key.constData()),
                                reinterpret_cast<unsigned char*>(pub.data())) == 0) {
                code = QString::fromLatin1(pub.toBase64());

                // 解析 PL1.<Base64Url(字段...|8字节SHA256截断校验)> 格式邀请码
                if (okInvite && token.startsWith("PL1.")) {
                    QByteArray encoded = QByteArray::fromBase64(
                        token.mid(4), QByteArray::Base64UrlEncoding);
                    if (encoded.size() >= 100 &&
                        sha256(encoded.chopped(8)).left(8) == encoded.right(8)) {
                        QByteArrayList fields = encoded.chopped(8).split('|');
                        if (fields.size() == 9 && fields[0] == code.toLatin1()) {
                            localIp  = QString("10.77.48.%1").arg(QString::fromLatin1(fields[4]));
                            hostIp   = QString("10.77.48.%1").arg(QString::fromLatin1(fields[5]));
                            relayTip = "仅这些地址会经北京出口：\n" + QString::fromLatin1(fields[8]);
                            if (okChoice && pick.size() == 1 && pick[0] >= 0 && pick[0] < 3) {
                                game = static_cast<unsigned char>(pick[0]);
                            }
                            fromFixture   = true;
                            statusSummary = "只在玩游戏时连接，关闭窗口会自动断开。";
                            return;
                        }
                    }
                }
            }
        }

        // 第 4 步：未配置本地数据时的安全降级演示数据
        if (code.isEmpty()) {
            code = "DEMO-DEVICE-CODE-SQUADLINK-PREVIEW";
        }
        relayTip      = "演示模式：未加载本地加密邀请中的中转路由列表";
        statusSummary = nativeReady
            ? "已加载 SquadTunnel 与 WireGuard 组件（当前为离线 UI 预览模式）。"
            : "当前为纯 UI 离线演示模式（未检测到同目录网络 DLL）。";
    }

    ~Profile() {
        // 进程退出前主动擦除私钥内存
        if (!key.isEmpty()) {
            SecureZeroMemory(key.data(), static_cast<size_t>(key.size()));
        }
    }
};

// ----------------------------------------------------------------------------
// Banner：顶部深色圆角渐变横幅，使用 QPainter 纯矢量绘制右侧小幽灵插图
// ----------------------------------------------------------------------------
class Banner : public QWidget {
    QLabel* statusLabel   = nullptr;
    QLabel* headlineLabel = nullptr;
    QLabel* subLabel      = nullptr;

public:
    Banner() {
        setFixedHeight(134);
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(21, 14, 14, 16);

        // 辅助 lambda：创建透明底色的横幅文字标签
        auto addLine = [&](const QString& text, int px, const QString& color, bool bold) {
            auto* label = new QLabel(text);
            label->setStyleSheet(
                QString("color:%1; font-size:%2px; font-weight:%3; background:transparent;")
                    .arg(color)
                    .arg(px)
                    .arg(bold ? "bold" : "normal"));
            layout->addWidget(label);
            return label;
        };

        statusLabel   = addLine("●  尚未连接", 12, "#E2E2FF", false);
        headlineLabel = addLine("北京游戏网", 24, "white", true);
        subLabel      = addLine("我的地址   10.77.48.14", 13, "#CECFF2", false);
    }

    // 根据当前所在页面（房间页 / 配对页）更新横幅文案
    void setBannerText(const QString& status, const QString& headline, const QString& sub) {
        statusLabel->setText(status);
        headlineLabel->setText(headline);
        subLabel->setText(sub);
    }

protected:
    // 重写 paintEvent，用 QPainter 绘制圆角渐变底色、虚线轨道与两只小幽灵
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);

        // 1. 深紫蓝色线性渐变圆角背景
        QLinearGradient grad(0, 0, width(), height() / 2);
        grad.setColorAt(0, QColor("#192040"));
        grad.setColorAt(1, QColor("#352D73"));
        p.setBrush(grad);
        p.drawRoundedRect(rect(), 18, 18);

        // 2. 将坐标原点平移到右侧插图区域
        p.translate(width() - 158, 8);

        // 半透明光晕圆背景
        p.setBrush(QColor("#20A19BFF"));
        p.drawEllipse(25, 7, 104, 104);

        // 倾斜 -29° 的虚线星环轨道
        p.save();
        p.translate(76, 56);
        p.rotate(-29);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor("#A19BFF"), 1.6, Qt::DashLine));
        p.drawEllipse(-67, -30, 134, 60);
        p.restore();

        // 3. 绘制两只小幽灵（左侧浅紫、右侧薄荷绿）
        for (int i = 0; i < 2; ++i) {
            p.save();
            p.translate(i ? 70 : 31, i ? 23 : 39);
            p.setBrush(QColor(i ? "#6FE4CA" : "#B8BCFF"));
            p.drawRoundedRect(0, 0, 43, 43, 21, 21); // 圆顶头部
            p.drawRect(0, 21, 43, 19);               // 躯干下半部分
            // 底部三个波浪锯齿裙摆
            for (int n = 0; n < 3; ++n) {
                int x = n * 14;
                p.drawPolygon(QPolygon({QPoint(x, 39), QPoint(x + 7, 46), QPoint(x + 14, 39)}));
            }
            // 两只圆角竖眼
            p.setBrush(QColor("#192440"));
            for (int n = 0; n < 2; ++n) {
                p.drawRoundedRect((i ? 11 : 18) + 11 * n, 16, 5, 11, 2, 2);
            }
            p.restore();
        }

        // 4. 两颗暖黄色点缀星点
        p.setBrush(QColor("#F7D477"));
        p.drawEllipse(12, 26, 9, 9);
        p.drawEllipse(120, 80, 7, 7);
    }
};

// ----------------------------------------------------------------------------
// MainWindow：开黑链前台主窗口（包含“房间页”与“配对页”双页面切换）
// ----------------------------------------------------------------------------
class MainWindow : public QWidget {
    Profile session; // 持有本机配置（含设备码与虚拟 IP）
    Banner* banner          = new Banner;
    QPushButton* editButton = new QPushButton("管理邀请");
    QStackedWidget* pages   = new QStackedWidget;
    QCheckBox* relay        = new QCheckBox("尝试北京中转（仅限指定地址）");
    QLabel* topic           = new QLabel;
    QLabel* title           = new QLabel;
    QLabel* description     = new QLabel;
    QPushButton* copyHost   = new QPushButton("复制地址");
    QPushButton* games[3]{};
    QLabel* note            = new QLabel;

    // 切换当前选中的游戏，并同步更新说明卡片与中转勾选框可见性
    void chooseGame(int i, bool showHint) {
        for (int j = 0; j < 3; ++j) {
            games[j]->setChecked(i == j);
        }
        topic->setText(i == 0 ? "房主地址" : "加入方式");
        title->setText(i == 0 ? session.hostIp
                              : (i == 1 ? "Steam 好友邀请" : "房间码或好友邀请"));
        description->setText(
            i == 0 ? "如果有「手动连接」，请粘贴上面的房主地址。没有这个选项时用游戏大厅。"
                   : (i == 1 ? "大家用相同游戏分支，先在大厅接受邀请，再开 Steam 语音。无需填写房主地址。"
                             : "通过好友邀请或房间码加入餐厅。无需填写房主地址。"));

        copyHost->setVisible(i == 0);
        relay->setVisible(i == 2);
        relay->setChecked(false);

        if (showHint) {
            setNotice(i == 2 ? "如需中转，勾选前可将鼠标悬停在选项上查看地址。"
                             : "已切换游戏方案。",
                      false);
        }
    }

    // 更新底部提示条文案（error 为 true 时以醒目暗红色显示）
    void setNotice(const QString& text, bool error) {
        note->setText(text);
        note->setStyleSheet(QString("font-size:13px; color:%1;")
                                .arg(error ? "#A43747" : "#626D88"));
    }

    // 在“配对页 (0)”与“房间页 (1)”之间切换，并同步横幅和右上角按钮文案
    void switchPage(bool toPairPage) {
        pages->setCurrentIndex(toPairPage ? 0 : 1);
        editButton->setText(toPairPage ? "返回房间" : "管理邀请");
        if (toPairPage) {
            banner->setBannerText("●  更换房间", "加入朋友的房间", "只需配对一次，下次直接连接。");
            setNotice("只接受认识的房主发来的邀请。", false);
        } else {
            banner->setBannerText("●  尚未连接", "北京游戏网", "我的地址   " + session.localIp);
            setNotice(session.statusSummary, false);
        }
    }

public:
    explicit MainWindow(Profile&& loadedProfile)
        // 标准固定尺寸主窗口：保留最小化与关闭按钮，正常出现在任务栏且可接收焦点
        : QWidget(nullptr, Qt::Window | Qt::WindowMinimizeButtonHint |
                               Qt::WindowCloseButtonHint |
                               Qt::MSWindowsFixedSizeDialogHint),
          session(std::move(loadedProfile)) {
        setWindowTitle("开黑链  ·  SquadLink");
        setFixedSize(474, 617);
        setObjectName("main");

        // 使用 QSS 统一控制页面配色、圆角卡片与按钮悬停/按下态
        setStyleSheet(R"(
            #main { background:#F4F5FB; }
            QWidget { font-family:"Microsoft YaHei UI"; font-size:14px; color:#1C2440; }
            #card { background:white; border-radius:15px; }
            QLabel#title { font-weight:700; font-size:17px; }
            QLabel#note, QCheckBox { font-size:13px; color:#626D88; }
            QCheckBox { color:#493CBC; }
            QPushButton {
                border:none; border-radius:10px; min-height:40px;
                background:#EEEAFE; color:#493CBC; font-weight:600; padding:0 12px;
            }
            QPushButton:hover { background:#E2DCFD; }
            QPushButton:pressed { background:#D5CCFC; }
            QPushButton:checked, QPushButton#go { background:#5746D7; color:white; }
            QPushButton:checked:hover, QPushButton#go:hover { background:#4B3BC4; }
            QPushButton#go { min-height:49px; font-size:16px; }
            QLineEdit {
                padding:10px; background:#F7F8FD;
                border:1px solid #DCE0F0; border-radius:8px;
            }
            QLineEdit:focus { border:1px solid #5746D7; background:white; }
        )");

        auto* root = new QVBoxLayout(this);
        root->setContentsMargins(24, 18, 24, 18);
        root->setSpacing(14);

        // ---- 顶部导航栏：Logo + 品牌名称 + 右侧“管理邀请”按钮 ----
        auto* header = new QHBoxLayout;
        auto* logo   = new QLabel;
        logo->setPixmap(QApplication::windowIcon().pixmap(QSize(35, 35)));
        header->addWidget(logo);

        auto* brand = new QLabel("开黑链   SquadLink");
        brand->setObjectName("title");
        header->addWidget(brand);
        header->addStretch();

        editButton->setStyleSheet(
            "QPushButton { background:transparent; min-height:32px; color:#493CBC; }"
            "QPushButton:hover { background:#EEEAFE; }");
        editButton->setCursor(Qt::PointingHandCursor);
        header->addWidget(editButton);

        root->addLayout(header);
        root->addWidget(banner);
        root->addWidget(pages);

        // ---- 页面 0：配对 / 管理邀请页 ----
        auto* pairPage   = new QWidget;
        auto* pairLayout = new QVBoxLayout(pairPage);
        pairLayout->setContentsMargins(0, 0, 0, 0);
        pairLayout->setSpacing(12);

        // 卡片 1：复制设备码
        auto* step1Card   = new QFrame;
        step1Card->setObjectName("card");
        auto* step1Layout = new QVBoxLayout(step1Card);
        step1Layout->setContentsMargins(19, 16, 19, 16);
        auto* step1Title  = new QLabel("1　把设备码发给房主");
        step1Title->setObjectName("title");
        auto* step1Sub    = new QLabel("房主会用它给这台电脑生成专属邀请。");
        step1Sub->setObjectName("note");
        auto* copyCodeBtn = new QPushButton("复制我的设备码");
        copyCodeBtn->setCursor(Qt::PointingHandCursor);
        step1Layout->addWidget(step1Title);
        step1Layout->addWidget(step1Sub);
        step1Layout->addWidget(copyCodeBtn);
        pairLayout->addWidget(step1Card);

        // 卡片 2：粘贴并保存邀请
        auto* step2Card   = new QFrame;
        step2Card->setObjectName("card");
        auto* step2Layout = new QVBoxLayout(step2Card);
        step2Layout->setContentsMargins(19, 16, 19, 18);
        auto* step2Head   = new QHBoxLayout;
        auto* step2Title  = new QLabel("2　填写房主发来的邀请");
        step2Title->setObjectName("title");
        auto* pasteBtn    = new QPushButton("粘贴");
        pasteBtn->setCursor(Qt::PointingHandCursor);
        pasteBtn->setStyleSheet(
            "QPushButton { background:transparent; min-height:28px; padding:0 8px; }"
            "QPushButton:hover { background:#EEEAFE; }");
        step2Head->addWidget(step2Title);
        step2Head->addStretch();
        step2Head->addWidget(pasteBtn);
        step2Layout->addLayout(step2Head);

        auto* inviteInput = new QLineEdit;
        inviteInput->setPlaceholderText("粘贴 PL1. 开头的完整邀请");
        step2Layout->addWidget(inviteInput);

        auto* saveBtn = new QPushButton("保存邀请");
        saveBtn->setObjectName("go");
        saveBtn->setCursor(Qt::PointingHandCursor);
        step2Layout->addWidget(saveBtn);
        pairLayout->addWidget(step2Card);
        pairLayout->addStretch();
        pages->addWidget(pairPage);

        // ---- 页面 1：房间选择页 ----
        auto* roomPage   = new QWidget;
        auto* roomLayout = new QVBoxLayout(roomPage);
        roomLayout->setContentsMargins(0, 0, 0, 0);
        roomLayout->setSpacing(12);

        auto* whatLabel = new QLabel("今天玩什么？");
        whatLabel->setObjectName("title");
        roomLayout->addWidget(whatLabel);

        // 三个游戏切换按钮（互斥选中态）
        auto* gameRow            = new QHBoxLayout;
        const char* gameNames[3] = {"超级鸡马", "胡闹厨房 2", "速速上菜"};
        for (int i = 0; i < 3; ++i) {
            auto* btn = new QPushButton(gameNames[i]);
            btn->setCheckable(true);
            btn->setCursor(Qt::PointingHandCursor);
            games[i] = btn;
            gameRow->addWidget(btn, 1);
            connect(btn, &QPushButton::clicked, this, [this, i] { chooseGame(i, true); });
        }
        roomLayout->addLayout(gameRow);

        // 游戏加入方式详情卡片
        auto* infoCard   = new QFrame;
        infoCard->setObjectName("card");
        auto* cardLayout = new QVBoxLayout(infoCard);
        cardLayout->setContentsMargins(17, 14, 17, 14);

        auto* topRow  = new QHBoxLayout;
        auto* textCol = new QVBoxLayout;
        topic->setObjectName("note");
        title->setObjectName("title");
        textCol->addWidget(topic);
        textCol->addWidget(title);
        copyHost->setCursor(Qt::PointingHandCursor);
        topRow->addLayout(textCol);
        topRow->addStretch();
        topRow->addWidget(copyHost);
        cardLayout->addLayout(topRow);

        auto* divider = new QFrame;
        divider->setFrameShape(QFrame::HLine);
        divider->setStyleSheet("color:#E9EBF4;");
        cardLayout->addWidget(divider);

        description->setWordWrap(true);
        description->setObjectName("note");
        description->setMinimumHeight(44);
        cardLayout->addWidget(description);

        relay->setCursor(Qt::PointingHandCursor);
        relay->setToolTip(session.relayTip);
        cardLayout->addWidget(relay);
        roomLayout->addWidget(infoCard, 1);

        // 底部主操作按钮
        auto* connectBtn = new QPushButton("连接游戏网");
        connectBtn->setObjectName("go");
        connectBtn->setCursor(Qt::PointingHandCursor);
        roomLayout->addWidget(connectBtn);
        pages->addWidget(roomPage);

        // ---- 底部状态提示条 ----
        note->setObjectName("note");
        note->setAlignment(Qt::AlignCenter);
        note->setWordWrap(true);
        root->addWidget(note);

        // ---- 绑定交互事件（信号槽） ----
        connect(editButton, &QPushButton::clicked, this, [this] {
            switchPage(pages->currentIndex() == 1);
        });
        connect(copyCodeBtn, &QPushButton::clicked, this, [this] {
            QApplication::clipboard()->setText(session.code);
            setNotice("设备码已复制到剪贴板，发给房主即可。", false);
        });
        connect(pasteBtn, &QPushButton::clicked, this, [this, inviteInput] {
            inviteInput->setText(QApplication::clipboard()->text().trimmed());
            setNotice("已从剪贴板粘贴内容。", false);
        });
        connect(saveBtn, &QPushButton::clicked, this, [this, inviteInput] {
            const QString text = inviteInput->text().trimmed();
            if (!text.startsWith("PL1.")) {
                setNotice("邀请格式不正确，应以 PL1. 开头。", true);
                return;
            }
            setNotice("当前版本为离线 UI 预览，暂未写入本地邀请文件。", false);
        });
        connect(copyHost, &QPushButton::clicked, this, [this] {
            QApplication::clipboard()->setText(title->text());
            setNotice("房主地址已复制到剪贴板。", false);
        });
        connect(relay, &QCheckBox::toggled, this, [this](bool checked) {
            setNotice(checked ? "提示：勾选后指定地址的流量将经北京转发（当前为预览模式）。"
                              : "仅连接游戏网，不调整公网中继路线。",
                      false);
        });
        connect(connectBtn, &QPushButton::clicked, this, [this] {
            setNotice("当前版本为离线 UI 预览，未创建虚拟网卡或发起真实连接。", false);
        });

        // 默认进入房间页并选中上次记录的游戏
        chooseGame(session.game, false);
        switchPage(false);
    }

    // 将窗口居中放置在主屏幕可用工作区中
    void centerOnScreen() {
        if (QScreen* screen = QGuiApplication::primaryScreen()) {
            const QRect area = screen->availableGeometry();
            move(area.center() - rect().center());
        }
    }
};

// ----------------------------------------------------------------------------
// 程序入口：无需命令行参数，双击 SquadLink.exe 即可直接启动
// ----------------------------------------------------------------------------
int main(int argc, char** argv) {
    QApplication app(argc, argv);

    // 加载通过 Qt 资源系统 (resources.qrc) 嵌入的应用图标
    app.setWindowIcon(QIcon(":/app.ico"));

    // 加载原生隧道 DLL 与本地配置（缺失时自动降级为离线演示模式）
    Profile session;
    session.load();

    // 创建主窗口、居中显示并进入 Qt 事件循环
    MainWindow window(std::move(session));
    window.centerOnScreen();
    window.show();
    return app.exec();
}
