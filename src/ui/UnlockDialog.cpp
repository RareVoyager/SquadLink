// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "Desktop.h"
#include "Banner.h"
#include "Theme.h"
#include "Vault.hpp"
#include <QDialog>
#include <QLineEdit>
#include <QPushButton>
#include <QFrame>

bool unlockIdentity(squad::desktop::Vault& vault) {
    const bool first = !vault.exists();
    QDialog d;
    d.setObjectName("unlock");
    d.setWindowTitle("开黑链  ·  SquadLink");
    d.setStyleSheet(squadStyle());
    d.setMinimumWidth(482);
    auto root = new QVBoxLayout(&d);
    root->setContentsMargins(24, 20, 24, 18);
    root->setSpacing(14);
    auto banner = new Banner;
    banner->setBannerText("●  SquadLink", first ? "创建本机身份" : "解锁本机身份",
                          first ? "设备码和密钥将保存在这台电脑上。" : "使用本机密码继续进入游戏网。");
    root->addWidget(banner);
    auto card = new QFrame;
    card->setObjectName("card");
    auto fields = new QVBoxLayout(card);
    fields->setContentsMargins(18, 16, 18, 18);
    fields->setSpacing(10);
    auto title = new QLabel(first ? "设置解锁密码" : "本机解锁密码");
    title->setObjectName("heading");
    fields->addWidget(title);
    const auto password = [&](const QString& name, const QString& hint) {
        auto box = new QLineEdit;
        box->setObjectName(name);
        box->setPlaceholderText(hint);
        box->setEchoMode(QLineEdit::Password);
        box->setMaxLength(1024);
        fields->addWidget(box);
        return box;
    };
    auto pass = password("passphrase", "输入本机解锁密码");
    auto confirm = first ? password("confirmPassphrase", "再次输入密码") : nullptr;
    root->addWidget(card);
    auto hint =
        new QLabel(first ? "请妥善保管密码，服务器无法找回。" : "原设备码、专属邀请和房主身份将继续使用。");
    hint->setObjectName("note");
    hint->setWordWrap(true);
    hint->setAlignment(Qt::AlignCenter);
    hint->setMinimumHeight(34);
    root->addWidget(hint);
    auto submit = new QPushButton(first ? "创建并进入" : "解锁并进入");
    submit->setObjectName("go");
    submit->setDefault(true);
    root->addWidget(submit);
    QObject::connect(submit, &QPushButton::clicked, &d, [&] {
        auto value = pass->text().toStdString();
        try {
            squad::desktop::require(!confirm || pass->text() == confirm->text(), "两次输入的密码不一致。");
            vault.unlock(value, first);
            pass->clear();
            if (confirm) confirm->clear();
            d.accept();
        } catch (const std::exception& e) {
            squad::desktop::erase(value);
            hint->setStyleSheet("color:#ab344b;");
            hint->setText(QString::fromUtf8(e.what()));
            pass->selectAll();
            pass->setFocus();
        }
    });
    return d.exec() == QDialog::Accepted;
}
