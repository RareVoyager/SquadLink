// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "Handoff.hpp"
#include "RosterSync.hpp"
#include "Window.h"
#include "Desktop.h"
#include <QApplication>
#include <QFile>
#include <QTemporaryDir>
#include <iostream>
#include <QClipboard>
#include <QCheckBox>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QStackedWidget>
#include <QTimer>

#define CHECK(cond)                                                                                        \
    do {                                                                                                   \
        if (!(cond)) throw std::runtime_error("failed: " #cond);                                           \
    } while (false)
using squad::desktop::deviceCode;
using squad::desktop::issue;
using squad::desktop::newDevice;
using squad::desktop::Vault;

static void unlockTest(Vault& vault) {
    std::string pass = "ephemeral-test";
    vault.unlock(pass, !vault.exists());
}

void compatibility(const Native& api, const QString& folder) {
    auto path = folder.toStdString();
    squad::Plan plan;
    plan.server = deviceCode(newDevice());
    plan.peers[1] = deviceCode(newDevice());
    std::string invitation;
    {
        Vault legacy(path);
        unlockTest(legacy);
        plan.peers[0] = legacy.code();
        invitation = issue(plan, "192.0.2.2", 11, legacy.seed);
        legacy.save(invitation);
        squad::desktop::atomicFile(path + "/room.plan", plan.encode());
    }
    {
        Vault unlocked(path);
        unlockTest(unlocked);
        QString error;
        Profile profile(api, unlocked);
        CHECK(profile.initialize(error));
        CHECK(profile.device().toStdString() == plan.peers[0]);
        CHECK(profile.invite && profile.invite->slot == 11);
        auto room = profile.loadRoom(error);
        CHECK(room && room->plan.encode() == plan.encode());
        CHECK(profile.issue(*room, 11, error).toStdString() == invitation);
        auto handoff = squad::desktop::prepareHandoff(unlocked);
        CHECK(QFile::exists(QString::fromStdString(handoff)));
        CHECK(squad::desktop::clearHandoff(unlocked));
        CHECK(!QFile::exists(QString::fromStdString(handoff)));
        squad::desktop::atomicFile(handoff, "unrelated");
        CHECK(!squad::desktop::clearHandoff(unlocked));
        CHECK(QFile::exists(QString::fromStdString(handoff)));
        CHECK(profile.saveGame(1));
        CHECK(profile.saveRoom(*room, error));
    }
    Vault again(path);
    unlockTest(again);
    CHECK(again.token == invitation);
    QString error;
    Profile result(api, again);
    CHECK(result.initialize(error) && result.game == 1 && result.loadRoom(error));
}
void missingIdentity() {
    for (const char* record : {"/room.bin", "/choice.bin"}) {
        QTemporaryDir temp;
        CHECK(temp.isValid());
        Vault v(temp.path().toStdString());
        squad::desktop::atomicFile(v.dir + record, "previous");
        bool rejected = false;
        try {
            unlockTest(v);
        } catch (const std::exception&) {
            rejected = true;
        }
        CHECK(rejected && !v.exists());
    }
}
void shot(QWidget* w, const QString& name) {
    QApplication::processEvents();
    auto folder = qEnvironmentVariable("SQUADLINK_SCREEN_DIR");
    if (!folder.isEmpty()) CHECK(w->grab().save(folder + "/" + name + ".png"));
}
void testUnlock() {
    QTemporaryDir dir;
    CHECK(dir.isValid());
    std::string code;
    for (bool first : {true, false}) {
        Vault v(dir.path().toStdString());
        bool shown = false, wrongRejected = false;
        QTimer::singleShot(40, [&] {
            auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto secret = dialog->findChild<QLineEdit*>("passphrase");
            auto repeat = dialog->findChild<QLineEdit*>("confirmPassphrase");
            auto submit = dialog->findChild<QPushButton*>("go");
            shown = secret && secret->echoMode() == QLineEdit::Password && bool(repeat) == first && submit;
            if (!shown) {
                dialog->reject();
                return;
            }
            if (first) shot(dialog, "unlock");
            secret->setText("wrong");
            if (first) repeat->setText("ephemeral-test");
            submit->click();
            wrongRejected = dialog->isVisible();
            secret->setText("ephemeral-test");
            if (first) repeat->setText("ephemeral-test");
            submit->click();
            if (dialog->isVisible()) dialog->reject();
        });
        CHECK(unlockIdentity(v));
        CHECK(shown && wrongRejected);
        if (first)
            code = v.code();
        else
            CHECK(code == v.code());
    }
    std::cout << "Qt first launch, wrong password and unlock passed\n";
}
void screens(const Native& api) {
    QTemporaryDir tmp;
    Vault vault(tmp.path().toStdString());
    unlockTest(vault);
    Profile profile(api, vault);
    QString error;
    CHECK(profile.initialize(error));
    auto win = createWindow(profile);
    win->show();
    auto button = [&](const char* name) { return win->findChild<QPushButton*>(name); };
    auto pages = win->findChild<QStackedWidget*>();
    CHECK(pages && pages->currentIndex() == 0);
    shot(win.get(), "pair");
    button("copyCode")->click();
    CHECK(QApplication::clipboard()->text().toLatin1() == profile.device());
    squad::Plan plan;
    plan.server = deviceCode(newDevice());
    plan.peers[0] = deviceCode(newDevice());
    plan.peers[1] = vault.code();
    plan.targets = {"1.1.1.1"};
    auto token = issue(plan, "192.0.2.2", 12, vault.seed);
    auto edit = win->findChild<QLineEdit*>("invite");
    edit->setText("PL1.invalid");
    button("save")->click();
    CHECK(!profile.invite);
    edit->setText(QString::fromStdString(token));
    QTimer::singleShot(20, [] {
        if (auto box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
            box->button(QMessageBox::Yes)->click();
    });
    button("save")->click();
    CHECK(profile.invite && profile.invite->slot == 12 && vault.token == token &&
          pages->currentIndex() == 1);
    auto tabs = win->findChildren<QPushButton*>("game");
    CHECK(size_t(tabs.size()) == games::catalog.size());
    for (const auto& game : games::catalog) {
        auto b = tabs.takeFirst();
        b->click();
        CHECK(profile.selectedGame().id == game.id && b->isChecked());
        CHECK(button("copyHost")->isVisible() == bool(game.directPort));
        CHECK(button("launchGame")->isVisible() == bool(game.steamApp));
        if (game.codeLetters) {
            button("codeMode")->click();
            CHECK(button("exchangeCode")->isVisible() && !button("exchangeCode")->isEnabled());
        }
    }
    CHECK(!win->findChild<QCheckBox*>("relay")->isEnabled());
    CHECK(button("go")->text() == "连接游戏网");
    shot(win.get(), "room");
    button("members")->click();
    auto dialog = win->findChild<QDialog*>("memberDialog");
    CHECK(dialog && dialog->isVisible() && !dialog->findChild<QPushButton*>("ping11")->isEnabled());
    shot(dialog, "members");
    dialog->findChild<QPushButton*>("copyIP11")->click();
    CHECK(QApplication::clipboard()->text() == "10.77.48.11");
    dialog->close();
    QTimer::singleShot(50, [&] {
        auto owner = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!owner) return;
        owner->findChild<QLineEdit*>("endpoint")->setText("192.0.2.2");
        owner->findChild<QLineEdit*>("publicKey")->setText(QString::fromStdString(plan.server));
        owner->findChild<QLineEdit*>("member12")->setText(QString::fromStdString(plan.peers[0]));
        shot(owner, "host");
        owner->findChild<QPushButton*>("go")->click();
        if (owner->isVisible()) owner->reject();
    });
    button("host")->click();
    CHECK(profile.invite && profile.invite->slot == 11);
    CHECK(profile.loadRoom(error)->plan.peers[1] == plan.peers[0]);
    auto saved = profile.loadRoom(error);
    CHECK(saved);
    auto binding = *saved;
    binding.plan.peers[1].clear();
    CHECK(writeAtomic(profile.dir + "/sync.host", binding.encode()));
    auto desired = *saved;
    desired.plan.peers[2] = deviceCode(newDevice());
    int requests = 0;
    bool acknowledged = false;
    auto gateway = [&](QObject*, QString target, QByteArray payload, RosterReply complete) {
        ++requests;
        const bool expected = target == saved->endpoint &&
                              payload.toStdString() == squad::sync::request(saved->plan, desired.plan);
        complete(expected ? "OK\n" + QByteArray::fromStdString(desired.plan.encode())
                          : QByteArray("ERR INVALID\n"));
    };
    QTimer::singleShot(40, [&] {
        auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        dialog->findChild<QLineEdit*>("member13")->setText(QString::fromStdString(desired.plan.peers[2]));
        dialog->findChild<QPushButton*>("issue13")->click();
        acknowledged = bool(Invite::parse(api, QApplication::clipboard()->text().toLatin1(),
                                          QByteArray::fromStdString(desired.plan.peers[2]), error));
        shot(dialog, "host-sync");
        dialog->reject();
    });
    editHost(profile, win.get(), gateway);
    CHECK(requests == 1 && acknowledged && profile.loadRoom(error)->encode() == desired.encode());
    std::cout << "Qt sync and invitation acknowledgement passed\n";
    win->close();
    std::cout << "Qt pairing, games, members, copy and host passed\n";
}
int main(int argc, char** argv) try {
    umask(0077);
    QApplication app(argc, argv);
    app.setStyle("Fusion");
    app.setWindowIcon(QIcon(":/app.png"));
    Native api;
    QString error;
    CHECK(api.load(error));
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    compatibility(api, tmp.path());
    testUnlock();
    missingIdentity();
    screens(api);
    std::cout << "Legacy encrypted vault, signature and room preserved\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << "\n";
    return 1;
}
