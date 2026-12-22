// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "Connection.h"
#include "Roster.hpp"
#include "RosterSync.hpp"
#include "MemberNetwork.h"
#include "MemberDialog.h"
#include <QClipboard>
#include <QElapsedTimer>
#include "Window.h"
#include "RoomService.h"
#include "Theme.h"
#include <QJsonArray>
#include <QJsonDocument>
#include "GamePanel.h"
#include <QApplication>
#include <QCheckBox>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QProcess>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QTableWidget>
#include <QDialog>
#include <iostream>
#include <stdexcept>

namespace {
#define CHECK(cond)                                                                                        \
    do {                                                                                                   \
        if (!(cond))                                                                                       \
            throw std::runtime_error(std::string("line ") + std::to_string(__LINE__) + ": " #cond);        \
    } while (false)

QByteArray contents(const QString& path) {
    QFile file(path);
    CHECK(file.open(QIODevice::ReadOnly));
    return file.readAll();
}

struct Pair {
    QTemporaryDir tmp;
    Native native;
    Profile host{native, tmp.path() + "/host"};
    Profile guest{native, tmp.path() + "/guest"};
    QString why;
    Room room;
    QByteArray token;
    Pair() {
        CHECK(tmp.isValid());
        CHECK(native.load(why));
        CHECK(host.initialize(why) && guest.initialize(why));
        CHECK(host.device() != guest.device());
        room.endpoint = "192.0.2.2"; // documentation-only, no remote servers used
        room.plan.server = native.publicCode(native.newKey()).toStdString();
        room.plan.peers[0] = host.device().toStdString();
        room.plan.peers[1] = guest.device().toStdString();
        room.plan.targets = {"1.1.1.1", "8.8.8.8"};
        token = host.issue(room, 12, why);
        CHECK(token.startsWith("PL1."));
    }
};

void roster(Pair& p) {
    using namespace squad::roster;
    auto owner = p.host.device().toStdString(), guest = p.guest.device().toStdString();
    auto routes = owner + "\t10.77.48.11/32\n" + guest + "\t10.77.48.17/32\n";
    auto times = guest + "\t0\n" + owner + "\t999\n";
    const auto peers = snapshot(routes, times, 1020);
    CHECK(peers && (*peers)[0] == 21 && (*peers)[1] == absent && (*peers)[6] == never);
    const auto request = query(12345);
    for (int self : {11, 17}) {
        auto reply = answer(request, *peers, self);
        CHECK(reply && decode(*reply, 12345, self) == peers);
        CHECK(!decode(*reply, 12346, self));
        CHECK(!decode(*reply, 12345, 12));
    }
    CHECK(!answer(request, *peers, 12));
    CHECK(!answer(request, *peers, 18));
    CHECK(!snapshot(routes, owner + "\t999\n", 1020));
    CHECK(!snapshot(routes + guest + "\t10.77.48.12/32\n", times, 1020));
    CHECK(!snapshot(owner + "\t0.0.0.0/0\n", owner + "\t999\n", 1020));
}

void memberTraffic(Pair&) {
    using namespace squad::roster;
    CHECK(canPing(11, 1) && canPing(11, 17) && canPing(16, 11));
    for (int target : {0, 2, 10, 11, 18, 255, 257})
        CHECK(pingMember(11, target).state == PingState::Unavailable);
    CHECK(pingMember(10, 11).state == PingState::Unavailable);
    CHECK(!fetchRoster(18));
    Ages ages{0, 1, 2, 3, 4, 5, 6};
    auto reply = answer(query(77), ages, 12);
    CHECK(reply && decode(*reply, 77, 17) == ages);
    (*reply)[0] ^= 1;
    CHECK(!decode(*reply, 77, 17));
    auto corrupt = query(4);
    corrupt.back() = 1;
    CHECK(!answer(corrupt, ages, 11));
}

void capture(QWidget* w, const QString& scene);

template <class Test> void until(Test test) {
    QElapsedTimer timer;
    timer.start();
    while (!test() && timer.elapsed() < 3000) {
        QApplication::processEvents();
        QThread::msleep(5);
    }
    CHECK(test());
}
void membersUi(Pair& p) {
    using namespace squad::roster;
    CHECK(p.guest.accept(p.token, p.why));
    auto main = createWindow(p.guest);
    main->show();
    auto button = main->findChild<QPushButton*>("members");
    CHECK(button && button->isVisible() && button->isEnabled());
    button->click();
    QApplication::processEvents();
    auto idle = main->findChild<QDialog*>("memberDialog");
    CHECK(idle && idle->isVisible() && !idle->findChild<QPushButton*>("ping11")->isEnabled());
    idle->findChild<QPushButton*>("copyIP11")->click();
    CHECK(idle->findChild<QLabel*>("memberHint")->text().contains("连接游戏网"));
    CHECK(idle->findChild<QLabel*>("rosterCount")->text().contains("未连接"));
    auto back = idle->findChild<QPushButton*>("refresh");
    CHECK(back->isEnabled() && back->text() == "返回房间");
    capture(idle, "members-preview");
    back->click();
    CHECK(!idle->isVisible());
    MemberNetwork fake;
    fake.fetch = [](int) { return Ages{12, 28, absent, never, absent, absent, 420}; };
    fake.ping = [](int, int target) {
        return target == 17 ? PingResult{PingState::NoReply} : PingResult{PingState::Reply, 19};
    };
    for (int self : {11, 12}) {
        MemberDialog d(self, true, main.get(), fake);
        d.show();
        auto text = [&](int i, const char* key) {
            return d.findChild<QLabel*>(QString(key) + QString::number(i));
        };
        auto action = [&](int i, const char* key) {
            return d.findChild<QPushButton*>(QString(key) + QString::number(i));
        };
        until([&] { return action(17, "ping")->isVisible() && action(17, "ping")->isEnabled(); });
        CHECK(text(11, "role")->text().contains("房主"));
        CHECK(text(self, "role")->text().contains("我"));
        CHECK(!action(self, "ping")->isEnabled());
        CHECK(!text(13, "ip")->isVisible());
        CHECK(text(14, "age")->text().contains("暂无"));
        CHECK(text(17, "ip")->text() == "10.77.48.17");
        action(17, "copyIP")->click();
        CHECK(QApplication::clipboard()->text() == "10.77.48.17");
        const int other = self == 11 ? 12 : 11;
        action(other, "ping")->click();
        until([&] { return text(other, "delay")->text() == "19 ms"; });
        action(17, "ping")->click();
        until([&] { return text(17, "delay")->text().contains("未响应"); });
        capture(&d, self == 11 ? "members-host" : "members-guest");
        d.setOnline(false);
        CHECK(!action(1, "ping")->isEnabled() && !text(17, "ip")->isVisible());
    }
}

void rosterAccess(Pair&) {
    using namespace squad::roster;
    CHECK(sourceSlot(0x0a4d300b) == 11);
    CHECK(sourceSlot(0x0a4d3011) == 17);
    for (uint32_t ip : {0x0a4d3001u, 0x0a4d3012u, 0x7f00000bu, 0xc000020bu})
        CHECK(!sourceSlot(ip));
    CHECK(!decode(query(1), 1, 11));
}

void identity(Pair& p) {
    auto& user = p.guest;
    CHECK(!contents(user.dir + "/device.bin").contains(user.secret()));
    CHECK(user.saveGame(0));
    CHECK(!user.saveGame(3));
    Profile again(p.native, user.dir);
    CHECK(again.initialize(p.why));
    CHECK(again.game == 0 && again.device() == user.device());
    CHECK(writeAtomic(user.dir + "/device.bin", "broken"));
    Profile bad(p.native, user.dir);
    CHECK(!bad.initialize(p.why));
    CHECK(contents(user.dir + "/device.bin") == "broken");
}
void invitations(Pair& p) {
    CHECK(!p.host.accept(p.token, p.why));
    CHECK(p.guest.accept(p.token, p.why));
    CHECK(p.guest.invite->slot == 12 && p.guest.invite->port == 51820);
    CHECK(p.guest.invite->address() == "10.77.48.12");
    CHECK(p.guest.invite->endpoint == p.room.endpoint);
    CHECK(p.guest.invite->serverKey.toBase64().toStdString() == p.room.plan.server);
    auto disk = contents(p.guest.dir + "/invite.bin");
    CHECK(!disk.contains(p.token));
    CHECK(!p.guest.accept("PL1.bad", p.why));
    CHECK(!p.guest.accept(p.token + "!", p.why));
    CHECK(!p.guest.accept(QByteArray(3000, 'a'), p.why));
    auto raw = QByteArray::fromBase64(p.token.mid(4), QByteArray::Base64UrlEncoding).chopped(8);
    raw.replace("|12|", "|13|");
    raw += QCryptographicHash::hash(raw, QCryptographicHash::Sha256).left(8);
    CHECK(!p.guest.accept(
        "PL1." + raw.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals), p.why));
    CHECK(p.guest.invite->slot == 12 && contents(p.guest.dir + "/invite.bin") == disk);
    Profile again(p.native, p.guest.dir);
    CHECK(again.initialize(p.why) && again.invite && again.invite->slot == 12);
    CHECK(writeAtomic(p.guest.dir + "/invite.bin", "bad"));
    Profile damaged(p.native, p.guest.dir);
    CHECK(damaged.initialize(p.why) && !damaged.invite && !damaged.warning.isEmpty());
    CHECK(damaged.device() == p.guest.device());
}
void membership(Pair& p) {
    for (int i = 2; i < 7; ++i)
        p.room.plan.peers[i] = p.native.publicCode(p.native.newKey()).toStdString();
    CHECK(p.host.saveRoom(p.room, p.why));
    Profile second(p.native, p.host.dir);
    CHECK(second.initialize(p.why));
    auto reloaded = second.loadRoom(p.why);
    CHECK(reloaded && reloaded->encode() == p.room.encode());
    CHECK(second.issue(*reloaded, 12, p.why) == p.token);
    for (int i = 11; i <= 17; ++i) {
        auto code = QByteArray::fromStdString(p.room.plan.peers[i - 11]);
        auto v = Invite::parse(p.native, p.host.issue(p.room, i, p.why), code, p.why);
        CHECK(v && v->slot == i);
    }
    CHECK(p.host.issue(p.room, 18, p.why).isEmpty());
    p.room.plan.peers[2] = p.room.plan.peers[0];
    CHECK(!p.room.valid(p.why));
    p.room.plan.peers[2].clear();
    CHECK(p.host.issue(p.room, 13, p.why).isEmpty());
    CHECK(p.room.plan.config().find("10.77.48.13/32") == std::string::npos);
}
void routes(Pair& p) {
    CHECK(p.guest.accept(p.token, p.why));
    CHECK(p.guest.invite->routes(false).isEmpty());
    CHECK(p.guest.invite->routes(true).toHex() == "0101010108080808");
    for (auto ip :
         {"", "0.0.0.0/0", "10.77.48.15", "192.168.0.1", "127.0.0.1", "224.0.0.1", "169.254.169.254",
          "001.2.3.4", "1.2.3.256", "8.8.8.8; test", "192.0.2.9", "100.64.0.1"}) {
        p.room.plan.targets = {ip};
        CHECK(!p.room.valid(p.why));
    }
    p.room.plan.targets = {"1.1.1.1", "1.1.1.1"};
    CHECK(!p.room.valid(p.why));
    p.room.plan.targets = {"1.1.1.1", "1.1.1.2", "1.1.1.3", "1.1.1.4", "1.1.1.5"};
    CHECK(!p.room.valid(p.why));
    p.room.plan.targets.resize(4);
    CHECK(p.room.valid(p.why));
    p.room.endpoint = "1.1.1.1";
    CHECK(!p.room.valid(p.why));
    p.room.plan.targets.clear();
    p.room.plan.port = 0;
    CHECK(!p.room.valid(p.why));
    p.room.plan.port = 51820;
    p.room.endpoint = "10.77.48.2";
    CHECK(!p.room.valid(p.why));
}
void server(Pair& p) {
    auto& plan = p.room.plan;
    std::istringstream src(plan.encode());
    auto output = squad::Plan::parse(src).config();
    CHECK(output == plan.config());
    CHECK(output.find("10.77.48.11/32") != output.npos);
    CHECK(output.find("10.77.48.12/32") != output.npos);
    CHECK(output.find("PrivateKey =") == output.npos);
    CHECK(output.find("0.0.0.0/0") == output.npos);
    CHECK(output.find("1.1.1.1/32 -m comment --comment squadlink-%i -j MASQUERADE") != output.npos);
    CHECK(output.find("8.8.8.8/32 -m comment --comment squadlink-%i -j MASQUERADE") != output.npos);
    CHECK(output.find("PostUp = wg set") > output.rfind("PostUp = iptables"));
    CHECK(output.find("PostUp = wg set") != output.npos);
    CHECK(output.find("PostDown = iptables") != output.npos);
    for (auto bad : {"invalid", "peer 18 x", "peer 12 x", "relay 8.8.8.8", "relay 127.0.0.1", "peer 13"}) {
        bool rejected = false;
        try {
            std::istringstream input(plan.encode() + bad);
            squad::Plan::parse(input);
        } catch (const std::invalid_argument&) {
            rejected = true;
        }
        CHECK(rejected);
    }
    plan.targets.clear();
    CHECK(plan.config().find("MASQUERADE") == std::string::npos);
}

void adminCli(Pair& p) {
    const auto path = p.tmp.path() + "/room.plan";
    const auto command = QCoreApplication::applicationDirPath() + "/squadctl.exe";
    CHECK(writeAtomic(path, QByteArray::fromStdString(p.room.plan.encode())));
    QProcess proc;
    auto run = [&](const QStringList& args, int code = 0) {
        proc.start(command, args);
        CHECK(proc.waitForFinished(5000) && proc.exitStatus() == QProcess::NormalExit);
        CHECK(proc.exitCode() == code);
        return proc.readAllStandardOutput();
    };
    CHECK(run({"check", path}) == "OK\n");
    CHECK(run({"render", path}) == QByteArray::fromStdString(p.room.plan.config()));
    CHECK(run({"list", path}).contains("10.77.48.12"));
    CHECK(run({"remove", path, "11"}, 1).isEmpty());
    const auto changed = run({"remove", path, "12"});
    CHECK(!changed.contains(p.guest.device()));
    CHECK(writeAtomic(path, changed));
    CHECK(!run({"render", path}).contains("10.77.48.12/32"));
    CHECK(writeAtomic(path, "incomplete plan"));
    CHECK(run({"render", path}, 1).isEmpty());
}

void portableInvite(Pair& p) {
    auto check = [&](const QByteArray& token, const QByteArray& device) {
        QProcess child;
        child.start(QCoreApplication::applicationDirPath() + "/PortableContract.exe", {"invite"});
        CHECK(child.waitForStarted());
        child.write(device + "\n" + token + "\n");
        child.closeWriteChannel();
        CHECK(child.waitForFinished(5000));
        return child.readAllStandardOutput().trimmed();
    };
    CHECK(p.guest.accept(p.token, p.why));
    CHECK(check(p.token, p.guest.device()) == p.guest.invite->fingerprint().toLatin1());
    CHECK(check(p.token, p.host.device()).isEmpty());
    CHECK(check(p.token + "!", p.guest.device()).isEmpty());
}

void portableConfig(Pair& p) {
    QProcess child;
    child.start(QCoreApplication::applicationDirPath() + "/PortableContract.exe", {"routes"});
    CHECK(child.waitForStarted());
    child.write(p.guest.device() + "\n" + p.token + "\n");
    child.closeWriteChannel();
    CHECK(child.waitForFinished(5000));
    const auto config = child.readAllStandardOutput().replace("\r\n", "\n");
    CHECK(config.contains("Address = 10.77.48.12/32\n"));
    CHECK(config.contains("AllowedIPs = 10.77.48.0/24\n"));
    CHECK(config.contains("Endpoint = 192.0.2.2:51820\n"));
    CHECK(!config.contains("0.0.0.0/0") && !config.contains("DNS") && !config.contains("1.1.1.1"));
    CHECK(!config.contains("PostUp") && !config.contains("PreUp") && !config.contains("Table"));
}

void portableHost(Pair& p) {
    QProcess child;
    child.start(QCoreApplication::applicationDirPath() + "/PortableContract.exe", {"issue"});
    CHECK(child.waitForStarted());
    child.write(p.guest.device() + "\n" + QByteArray::fromStdString(p.room.plan.server) + "\n");
    child.closeWriteChannel();
    CHECK(child.waitForFinished(5000));
    auto token = child.readAllStandardOutput().trimmed();
    CHECK(p.guest.accept(token, p.why));
    CHECK(p.guest.invite->address() == "10.77.48.12");
    CHECK(!p.host.accept(token, p.why));
}

void nativeOffline(Pair& p) {
    unsigned long long last = 0;
    CHECK(p.native.handshake(last) != 0);
    CHECK(p.native.start({}, QByteArray(32, 1), {192, 0, 2, 2}, 51820, 11, {}) != 0);
    CHECK(p.native.start(p.host.secret(), QByteArray(32, 1), {192, 0, 2, 2}, 51820, 11,
                         QByteArray(17, 1)) != 0);
    CHECK(p.native.start(p.host.secret(), QByteArray(32, 1), {192, 0, 2, 2}, 0, 11, {}) != 0);
    p.native.stop();
    p.native.stop();
    Driver driver(p.guest);
    CHECK(p.guest.accept(p.token, p.why));
    auto bad = *p.guest.invite;
    bad.slot = 18;
    CHECK(driver.start(bad, true) != 0);
}

struct Fake final : Adapter {
    int starts = 0, stops = 0;
    bool relay = false;
    unsigned long result = 0, poll = 0;
    unsigned long long stamp = 0;
    unsigned long start(const Invite&, bool use) override {
        ++starts;
        relay = use;
        return result;
    }
    unsigned long query(unsigned long long& t) override {
        t = stamp;
        return poll;
    }
    void stop() override { ++stops; }
};
void lifecycle(Pair& p) {
    CHECK(p.guest.accept(p.token, p.why));
    auto invite = *p.guest.invite;
    Fake fake;
    {
        Connection state(fake);
        state.begin(invite, true, 0);
        state.begin(invite, false, 1);
        CHECK(fake.starts == 1 && fake.relay && state.status().stage == Stage::Waiting);
        state.tick(1, 1000);
        CHECK(state.status().stage == Stage::Waiting);
        fake.stamp = (11644473600ULL + 1000) * 10000000ULL;
        state.tick(2, 1001);
        CHECK(state.status().stage == Stage::Online);
        state.tick(181, 1180);
        CHECK(state.status().stage == Stage::Retry && fake.stops == 1);
        state.tick(184, 1183);
        CHECK(fake.starts == 2 && state.status().stage == Stage::Waiting);
        fake.stamp = (11644473600ULL + 1183) * 10000000ULL;
        state.tick(185, 1184);
        CHECK(state.status().stage == Stage::Online);
        state.cancel();
        state.cancel();
        CHECK(fake.stops == 2 && !state.status().active());
        state.begin(invite, false, 190);
        CHECK(!fake.relay);
    }
    CHECK(fake.stops == 3);
}
void retries(Pair& p) {
    CHECK(p.guest.accept(p.token, p.why));
    Fake fake;
    Connection state(fake);
    state.begin(*p.guest.invite, false, 0);
    state.tick(30, 1000);
    CHECK(state.status().stage == Stage::Retry && fake.stops == 1);
    state.cancel();
    state.tick(33, 1003);
    CHECK(fake.starts == 1 && !state.status().active());
    fake.result = 5;
    state.begin(*p.guest.invite, false, 35);
    CHECK(state.status().stage == Stage::Failed);
    fake.result = 31;
    state.begin(*p.guest.invite, false, 40);
    state.tick(42, 1042);
    CHECK(fake.starts == 3);
    for (int s : {43, 49, 61})
        state.tick(s, 1000 + s);
    CHECK(fake.starts == 6 && state.status().stage == Stage::Failed);
    fake.result = 0;
    fake.poll = 6;
    state.begin(*p.guest.invite, false, 100);
    state.tick(101, 1101);
    CHECK(state.status().stage == Stage::Retry && fake.stops == 2);
}

void capture(QWidget* w, const QString& scene) {
    CHECK(QFontMetrics(w->font()).inFont(QChar(0x6e38)));
    auto path = qEnvironmentVariable("SQUADLINK_SCREEN_DIR");
    if (path.isEmpty()) return;
    QDir().mkpath(path);
    w->grab().save(path + "/" + scene + ".png");
}
void ui(Pair& p) {
    auto window = createWindow(p.guest);
    window->show();
    QApplication::processEvents();
    capture(window.get(), "pair");
    auto input = window->findChild<QLineEdit*>("invite");
    auto stack = window->findChild<QStackedWidget*>();
    CHECK(input && stack && stack->currentIndex() == 0);
    input->setText("PL1.invalid");
    window->findChild<QPushButton*>("save")->click();
    CHECK(!p.guest.invite && stack->currentIndex() == 0);
    input->setText(QString::fromLatin1(p.token));
    const auto answer = [](QMessageBox::StandardButton btn) {
        QTimer::singleShot(30, [btn] {
            auto dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (dialog) dialog->button(btn)->click();
        });
    };
    answer(QMessageBox::No);
    window->findChild<QPushButton*>("save")->click();
    CHECK(!p.guest.invite);
    answer(QMessageBox::Yes);
    window->findChild<QPushButton*>("save")->click();
    CHECK(p.guest.invite && stack->currentIndex() == 1);
    QApplication::processEvents();
    capture(window.get(), "room");
    auto relay = window->findChild<QCheckBox*>("relay");
    CHECK(relay && relay->isVisible() && !relay->isChecked());
    relay->setChecked(true);
    window->findChildren<QPushButton*>("game").first()->click();
    CHECK(!relay->isVisible() && !relay->isChecked() && p.guest.game == 0);
    window->findChild<QPushButton*>("edit")->click();
    CHECK(stack->currentIndex() == 0);
    window->close();
}
// In-memory transport exercises both sides without a gateway or a Steam installation.
struct GameWire {
    struct Port final : games::LobbySocket {
        GameWire& wire;
        int self;
        Port(GameWire& wire, int self) : wire(wire), self(self) {}
        bool send(const games::Datagram& packet) override {
            if (packet.slot != (self == 11 ? 12 : 11) ||
                packet.port != (self == 11 ? 45678 : games::lobbyPort)) return false;
            wire.queue[packet.slot - 11].push_back({self, quint16(self == 11 ? games::lobbyPort : 45678),
                                                    packet.data});
            return true;
        }
        std::optional<games::Datagram> receive() override {
            auto& pending = wire.queue[self - 11];
            if (pending.empty()) return {};
            return pending.takeFirst();
        }
    };
    QList<games::Datagram> queue[2];
    games::LobbyCode::Open open = [this](int self) { return std::make_unique<Port>(*this, self); };
};

void gameCatalog(Pair& p) {
    using namespace games;
    CHECK(!find(-1) && !find(256) && !find(3));
    for (const auto& game : catalog) {
        CHECK(find(int(game.id)) == &game);
        CHECK(p.guest.saveGame(int(game.id)));
        Profile loaded(p.native, p.guest.dir);
        CHECK(loaded.initialize(p.why) && loaded.selectedGame().id == game.id);
    }
    const auto& chicken = *find(0);
    CHECK(chicken.id == Id::ChickenHorse && chicken.launchUrl() == QUrl("steam://run/386940"));
    CHECK(chicken.directPort == 17778 && chicken.playerLimit == 4 && !chicken.relay);
    CHECK(!find(1)->relay && find(2)->relay && find(2)->launchUrl().isEmpty());
    CHECK(chicken.normalizeCode("  tEst\n") == "TEST");
    for (const auto& bad : {"", "ABC", "ABCDE", "A2CD", "A BC", "ＡＢＣＤ", "PL1.test"})
        CHECK(chicken.normalizeCode(bad).isEmpty());
    CHECK(find(1)->normalizeCode("TEST").isEmpty());
}

void lobbyCodes(Pair&) {
    using namespace games;
    GameWire wire;
    LobbyCode host(wire.open), guest(wire.open);
    const auto game = Id::ChickenHorse;
    CHECK(!host.start(game, 11) && !host.start(game, 18, "CODE"));
    CHECK(!guest.start(game, 12, "CODE") && !guest.start(Id::PlateUp, 12));
    CHECK(host.start(game, 11, "cOdE") && guest.start(game, 12));
    CHECK(!guest.poll(0) && wire.queue[0].size() == 1);
    auto query = wire.queue[0].takeFirst();
    wire.queue[0].append({0, query.port, query.data});
    wire.queue[0].append({12, query.port, "wrong game"});
    wire.queue[0].append({12, query.port, query.data + "!"});
    CHECK(!host.poll(0) && wire.queue[1].isEmpty());
    CHECK(!guest.poll(799) && wire.queue[0].isEmpty());
    CHECK(!guest.poll(800) && !host.poll(810) && wire.queue[1].size() == 1);
    auto reply = wire.queue[1].takeFirst();
    wire.queue[1].append({13, reply.port, reply.data});
    wire.queue[1].append({11, 1, reply.data});
    wire.queue[1].append({11, reply.port, reply.data.chopped(4) + "AAA1"});
    CHECK(!guest.poll(820) && guest.active());
    wire.queue[1].append(reply);
    CHECK(guest.poll(830) == QString("CODE") && !guest.active());
    CHECK(guest.start(game, 12));
    wire.queue[1].append(reply); // Previous request must not satisfy a new fetch.
    CHECK(!guest.poll(0) && guest.active());
    CHECK(guest.poll(2400) == QString{} && !guest.active());
    CHECK(host.poll(600000) == QString{} && !host.active());
    CHECK(host.start(game, 11, "NEXT"));
    host.stop();
    CHECK(!host.active() && !host.poll(0));
}

void gamePanel(Pair& p) {
    using namespace games;
    GameWire wire;
    QUrl launched;
    bool canLaunch = true;
    GameActions actions;
    actions.open = wire.open;
    actions.launch = [&](const QUrl& url) { launched = url; return canLaunch; };
    actions.ping = [](int self, int target) {
        return PingResult{PingState::Reply, (self == 12 && target == 11) ? 25UL : 9UL};
    };
    GamePanel host(actions), guest(actions);
    auto button = [](GamePanel& panel, const char* name) { return panel.findChild<QPushButton*>(name); };
    auto entry = [](GamePanel& panel) { return panel.findChild<QLineEdit*>("lobbyCode"); };
    const auto& game = *find(0);
    const QStringList targets{"1.1.1.1"};
    host.select(game, 11, targets);
    guest.select(game, 12, targets);
    host.show();
    guest.show();
    auto status = guest.findChild<QLabel*>("gameResult");
    CHECK(!button(guest, "testLink")->isEnabled() && !guest.useRelay());
    guest.restoreRelay();
    CHECK(!guest.useRelay());
    CHECK(button(guest, "copyHost")->isVisible() && !entry(guest)->isVisible());
    CHECK(guest.findChild<QLabel*>("gameAddress")->text().contains("17778"));
    button(guest, "copyHost")->click();
    CHECK(QApplication::clipboard()->text() == "10.77.48.11");
    button(guest, "launchGame")->click();
    CHECK(launched == game.launchUrl());
    canLaunch = false;
    button(guest, "launchGame")->click();
    CHECK(status->text().contains("无法打开"));
    button(host, "codeMode")->click();
    CHECK(!button(host, "exchangeCode")->isEnabled());
    const Status online{Stage::Online, {}};
    host.setStatus(online);
    guest.setStatus(online);
    button(guest, "testLink")->click();
    until([&] { return status->text().contains("25 ms"); });
    button(guest, "codeMode")->click();
    entry(host)->setText("A1BC");
    CHECK(!button(host, "exchangeCode")->isEnabled());
    entry(host)->setText("abcd");
    button(host, "exchangeCode")->click();
    host.setStatus(online);
    CHECK(entry(host)->isReadOnly() && entry(host)->text() == "ABCD");
    button(guest, "exchangeCode")->click();
    until([&] { return entry(guest)->text() == "ABCD"; });
    button(guest, "copyLobbyCode")->click();
    CHECK(QApplication::clipboard()->text() == "ABCD");
    button(host, "exchangeCode")->click();
    CHECK(!entry(host)->isReadOnly() && entry(host)->text().isEmpty());
    entry(host)->setText("NEXT");
    button(host, "exchangeCode")->click();
    host.setStatus({Stage::Retry, {}});
    CHECK(entry(host)->text().isEmpty() && !button(host, "exchangeCode")->isEnabled());
    button(guest, "directMode")->click();
    CHECK(entry(guest)->text().isEmpty() && !guest.byCode());
    guest.select(*find(2), 12, targets);
    guest.restoreRelay();
    CHECK(!button(guest, "launchGame")->isVisible() && guest.useRelay());
    guest.select(game, 12, targets, true);
    CHECK(guest.byCode() && !guest.useRelay() && !button(guest, "exchangeCode")->isEnabled());
    entry(guest)->setText("ABCD");
    guest.select(game, 13, {}, true);
    CHECK(entry(guest)->text().isEmpty() && !button(guest, "copyLobbyCode")->isEnabled());

    actions.open = [](int) { return std::unique_ptr<LobbySocket>{}; };
    GamePanel unavailable(actions);
    unavailable.select(game, 12, {}, true);
    unavailable.setStatus(online);
    button(unavailable, "exchangeCode")->click();
    CHECK(unavailable.findChild<QLabel*>("gameResult")->text().contains("手动传码"));
    CHECK(button(unavailable, "exchangeCode")->isEnabled());

    CHECK(p.guest.accept(p.token, p.why) && p.guest.saveGame(int(game.id)));
    auto w = createWindow(p.guest, {.byCode = true});
    w->show();
    QApplication::processEvents();
    CHECK(w->findChild<QPushButton*>("codeMode")->isChecked());
    CHECK(!w->findChild<QCheckBox*>("relay")->isChecked());
    capture(w.get(), "uch-code-guest");
    const int initialWidth = w->width();
    w->findChild<QPushButton*>("directMode")->click();
    QApplication::processEvents();
    CHECK(w->width() == initialWidth);
    capture(w.get(), "uch-ip-guest");
    auto own = p.host.issue(p.room, 11, p.why);
    CHECK(p.host.accept(own, p.why) && p.host.saveGame(int(game.id)));
    auto owner = createWindow(p.host);
    owner->show();
    QApplication::processEvents();
    capture(owner.get(), "uch-ip-host");
    owner->findChild<QPushButton*>("codeMode")->click();
    QApplication::processEvents();
    capture(owner.get(), "uch-code-host");
}

void syncServer(Pair& p) {
    using namespace squad::sync;
    auto next = p.room.plan;
    next.targets.clear();
    auto current = next;
    current.peers[1].clear();
    const auto initial = current;
    int updates = 0;
    auto apply = [&](const squad::Plan& plan) {
        current = plan;
        ++updates;
        return true;
    };
    const auto add = request(initial, next);
    CHECK(transact(add, current, apply) == "OK\n" + next.encode());
    CHECK(current.peers[1] == p.guest.device().toStdString());
    CHECK(transact(add, current, apply) == "OK\n" + next.encode());
    CHECK(updates == 1);
    CHECK(transact(request(next, initial), current, apply) == "OK\n" + initial.encode());
    CHECK(updates == 2 && current.peers[1].empty());
    CHECK(transact("SYNC/1 READ\n" + initial.encode(), current, apply) == "OK\n" + initial.encode());
    auto stale = next;
    std::swap(stale.peers[2], stale.peers[1]);
    CHECK(transact(request(stale, next), current, apply) == "ERR CONFLICT\n");
    CHECK(transact(add + "\n", current, apply) == "ERR INVALID\n");
    auto other = next;
    other.peers[0] = p.native.publicCode(p.native.newKey()).toStdString();
    CHECK(transact(request(initial, other), current, apply) == "ERR IDENTITY\n");
    other = next;
    other.server = p.native.publicCode(p.native.newKey()).toStdString();
    CHECK(transact(request(initial, other), current, apply) == "ERR IDENTITY\n");
    other = next;
    other.port = 51821;
    CHECK(transact(request(initial, other), current, apply) == "ERR IDENTITY\n");
    CHECK(transact(request(initial, p.room.plan), current, apply) == "ERR IDENTITY\n");
    CHECK(updates == 2 && current.encode() == initial.encode());
    auto failOnce = [&](const squad::Plan& plan) { return apply(plan) && current.peers[1].empty(); };
    CHECK(transact(add, current, failOnce) == "ERR RESTORED\n");
    CHECK(updates == 4 && current.encode() == initial.encode());
    CHECK(transact(add, current, [](const squad::Plan&) { return false; }) == "ERR RECOVERY\n");
}

void roomJoin(Pair& p) {
    using namespace lobby;
    CHECK(validRoom("000123") && !validRoom("１２３４５６") && !validRoom("abc"));
    CHECK(!validOrigin("http://example.org") && !validOrigin("https://a@b") &&
          !validOrigin("https://ex.org/path") && validOrigin("https://team.example.org:443"));
    p.room.plan.targets.clear();
    auto token = p.host.issue(p.room, 12, p.why);
    auto candidate = Invite::parse(p.native, token, p.guest.device(), p.why);
    CHECK(candidate);
    Directory fixed{"https://team.example.org", "000123",
                    QString::fromLatin1(candidate->signer.toBase64())};
    CHECK(writeAtomic(p.guest.dir + "/squadlink-rooms.json", fixed.encode()));
    CHECK(Directory::load(p.guest).signer == fixed.signer);
    auto win = createWindow(p.guest);
    win->show();
    capture(win.get(), "fixed-team");
    auto toggle = win->findChild<QPushButton*>("switchDevice");
    CHECK(toggle);
    toggle->click();
    CHECK(win->findChild<QLineEdit*>("recoveryCode")->isVisible());
    capture(win.get(), "recovery-team");
    toggle->click();
    CHECK(win->findChild<QLineEdit*>("roomNumber")->isHidden());
    win->findChild<QPushButton*>("numberMode")->click();
    CHECK(win->findChild<QLineEdit*>("roomNumber")->isVisible());
    capture(win.get(), "number-team");
    win->findChild<QPushButton*>("manualPair")->click();
    CHECK(win->findChild<QPushButton*>("copyCode")->isVisible());
    win.reset();

    int submits = 0;
    QString ticket;
    bool approved = false;
    auto transport = [&](QObject*, QString url, QString op, QJsonObject data, Result reply) {
        CHECK(url == fixed.origin);
        if (op == "join") {
            CHECK(data["device"].toString().toLatin1() == p.guest.device());
            CHECK(data["nickname"] == "烟台小李" && data["room"] == "000123");
            ticket = data["ticket"].toString();
            CHECK(ticket.size() == 64);
            ++submits;
            reply({{"state", "pending"}});
        } else {
            CHECK(data["ticket"] == ticket && op == "status");
            reply({{"state", "approved"}, {"invite", QString::fromLatin1(token)},
                   {"user_id", "42"}, {"recovery", QString(64, 'a')}});
        }
    };
    auto accept = [&](QByteArray invitation, QString pin) {
        CHECK(pin == fixed.signer);
        approved = p.guest.accept(invitation, p.why);
        return approved;
    };
    {
        JoinPanel panel(p.guest, accept, transport);
        panel.show();
        panel.findChild<QLineEdit*>("joinNickname")->setText("烟台小李");
        panel.findChild<QPushButton*>("joinTeam")->click();
        CHECK(submits == 1 && panel.waiting() && !approved);
        CHECK(!contents(p.guest.dir + "/join.bin").contains(ticket.toLatin1()));
    }
    JoinPanel resume(p.guest, accept, transport);
    resume.show();
    CHECK(resume.waiting());
    resume.findChild<QPushButton*>("joinTeam")->click();
    CHECK(approved && !resume.waiting() && submits == 1 && p.guest.invite->slot == 12);
    Profile again(p.native, p.guest.dir);
    CHECK(again.initialize(p.why) && again.invite && again.invite->slot == 12);
    CHECK(!again.pendingJoin().contains(ticket.toLatin1()));
    CHECK(again.account() && again.account()->userId == "42" && again.account()->room == fixed.room);
    CHECK(again.account()->recovery == QString(64, 'a'));
    CHECK(!contents(again.dir + "/account.bin").contains(QByteArray(64, 'a')));
    CHECK(resume.findChild<QPushButton*>("showRecovery")->isVisible());
    bool shown = false;
    QTimer::singleShot(30, [&] {
        auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto field = dialog->findChild<QLineEdit*>("savedRecovery");
        shown = field && field->isReadOnly() && field->text() == QString(64, 'a');
        dialog->reject();
    });
    resume.findChild<QPushButton*>("showRecovery")->click();
    CHECK(shown);
}

void roomApproval(Pair& p) {
    using namespace lobby;
    p.room.plan.targets.clear();
    auto initial = p.room;
    initial.plan.peers[1].clear();
    CHECK(p.host.saveRoom(initial, p.why));
    CHECK(writeAtomic(p.host.dir + "/sync.host", initial.encode()));
    CHECK(p.host.accept(p.host.issue(initial, 11, p.why), p.why));
    auto live = initial.plan;
    QObject parent;
    bool lost = true, success = false, finished = false;
    QByteArray issued;
    QStringList operations;
    auto roster = [&](QObject*, QString ip, QByteArray body, RosterReply reply) {
        CHECK(ip == initial.endpoint);
        auto answer = squad::sync::transact(body.toStdString(), live, [&](const squad::Plan& next) {
            live = next;
            return true;
        });
        if (lost && body.startsWith("SYNC/1 APPLY")) {
            lost = false;
            return reply({});
        }
        reply(QByteArray::fromStdString(answer));
    };
    auto admin = [&](QObject*, QString ip, QByteArray body, RosterReply reply) {
        auto json = QJsonDocument::fromJson(body).object();
        CHECK(ip == initial.endpoint && json["owner"].toString().toLatin1() == p.host.device());
        CHECK(json["gateway"].toString().toStdString() == initial.plan.server);
        auto op = json["op"].toString();
        operations << op;
        CHECK(json["slot"].toInt() == 12);
        if (op == "publish") {
            CHECK(live.encode() == p.room.plan.encode());
            issued = json["invite"].toString().toLatin1();
        }
        if (op == "release")
            CHECK(live.encode() == initial.plan.encode());
        auto state = op == "reserve"   ? "adding"
                     : op == "publish" ? "approved"
                     : op == "revoke"  ? "removing"
                                       : "removed";
        reply(QJsonDocument(QJsonObject{{"state", state}}).toJson());
    };
    Action item{"000123", "17", QString::fromLatin1(p.guest.device())};
    auto run = [&] {
        finished = false;
        change(
            &parent, p.host, item,
            [&](bool ok, QString) {
                finished = true;
                success = ok;
            },
            admin, roster);
        CHECK(finished);
    };
    run();
    CHECK(!success && issued.isEmpty() && operations == (QStringList{"reserve", "sync_failed"}));
    item.slot = 12;
    run();
    CHECK(success && p.guest.accept(issued, p.why) && p.guest.invite->slot == 12);
    item.remove = true;
    run();
    CHECK(success && live.encode() == initial.plan.encode() && operations.last() == "release");
    live.peers[1] = p.native.publicCode(p.native.newKey()).toStdString();
    run();
    CHECK(!success && operations.last() == "release");

    QWidget owner;
    owner.setStyleSheet(squadStyle());
    bool visible = false, logsVisible = false;
    QTimer::singleShot(50, [&] {
        auto dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        visible = dialog->findChild<QPushButton*>("approve") != nullptr;
        capture(dialog, "room-approval");
        auto history = dialog->findChild<QPushButton*>("roomHistory");
        if (history) {
            QTimer::singleShot(50, dialog, [&] {
                auto events = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!events) return;
                auto table = events->findChild<QTableWidget*>("events");
                logsVisible = table && table->rowCount() == 1 &&
                              table->item(0, 2)->text().contains("网关");
                capture(events, "room-audit");
                events->reject();
            });
            history->click();
        }
        dialog->reject();
    });
    manage(
        p.host, &owner,
        [&](QObject*, QString, QByteArray body, RosterReply reply) {
            if (QJsonDocument::fromJson(body).object()["op"] == "logs") {
                QJsonArray events{QJsonObject{{"user_id", "1"}, {"action", "sync_failed"},
                                               {"result", "retry"}, {"target_id", "17"},
                                               {"created_at", "1767225600"}}};
                return reply(QJsonDocument(QJsonObject{{"logs", events}}).toJson());
            }
            QJsonArray people{QJsonObject{{"id", "17"},
                                          {"nickname", "烟台小李"},
                                          {"device", item.device},
                                          {"state", "pending"},
                                          {"slot", 0}}};
            reply(QJsonDocument(QJsonObject{{"room", item.room},
                                            {"title", "周末小队"},
                                            {"origin", "https://team.example.org"},
                                            {"open", true},
                                            {"people", people}})
                      .toJson());
        },
        roster);
    CHECK(visible && logsVisible);
}

// Opt in manually against the included test_service.py disposable loopback fixture.
// The SSH and WireGuard processes are replaced by local admin stdin and a simulated roster.
void roomIntegration(Pair& p) {
    using namespace lobby;
    const auto driver = qEnvironmentVariable("SL_DB_DRIVER", "sqlite");
    CHECK((driver == "mysql" && qEnvironmentVariable("SL_DB_NAME") == "sl_test") ||
          (driver == "sqlite" && !qEnvironmentVariable("SL_SQLITE_PATH").isEmpty()));
    const auto exe = qEnvironmentVariable("SL_TEST_ROOMS_EXE");
    const auto port = qEnvironmentVariable("SL_HTTP_PORT");
    CHECK(!exe.isEmpty() && port.toUShort() > 0);
    auto call = [](const QString& path, const QStringList& args, QByteArray data) {
        QProcess job;
        job.start(path, args);
        CHECK(job.waitForStarted(3000));
        job.write(data);
        job.closeWriteChannel();
        CHECK(job.waitForFinished(8000) && job.exitCode() == 0);
        return job.readAllStandardOutput();
    };
    const auto admin = [&](QObject*, QString, QByteArray body, RosterReply reply) {
        reply(call(exe, {"--admin"}, body));
    };
    auto http = [&](QObject*, QString, QString op, QJsonObject data, Result reply) {
        auto url = "http://127.0.0.1:" + port + "/v1/" + op;
        auto text = call(qEnvironmentVariable("SystemRoot") + "/System32/curl.exe",
                         {"--disable", "--noproxy", "*", "--header", "Content-Type: application/json",
                          "--data-binary", "@-", "--url", url},
                         QJsonDocument(data).toJson());
        reply(QJsonDocument::fromJson(text).object());
    };
    p.room.plan.targets.clear();
    auto initial = p.room;
    initial.plan.peers[1].clear();
    CHECK(writeAtomic(p.host.dir + "/sync.host", initial.encode()));
    auto live = initial.plan;
    auto roster = [&](QObject*, QString, QByteArray body, RosterReply reply) {
        reply(QByteArray::fromStdString(
            squad::sync::transact(body.toStdString(), live, [&](const squad::Plan& next) {
                live = next;
                return true;
            })));
    };
    const auto owner = p.host.issue(initial, 11, p.why);
    CHECK(p.host.accept(owner, p.why));
    Directory fixed{"https://team.example.org", "031245",
                    QString::fromLatin1(p.host.invite->signer.toBase64())};
    CHECK(writeAtomic(p.guest.dir + "/squadlink-rooms.json", fixed.encode()));
    auto manage = [&](QString op) {
        QJsonObject cmd{{"op", op},
                        {"room", fixed.room},
                        {"origin", fixed.origin},
                        {"title", "联调小队"},
                        {"gateway", QString::fromStdString(live.server)},
                        {"owner", QString::fromLatin1(p.host.device())}};
        auto reply = call(exe, {"--admin"}, QJsonDocument(cmd).toJson());
        auto out = QJsonDocument::fromJson(reply).object();
        CHECK(out["room"] == fixed.room);
        return out["people"].toArray();
    };
    CHECK(manage("create").isEmpty());
    JoinPanel panel(
        p.guest,
        [&](QByteArray token, QString pin) {
            CHECK(pin == fixed.signer);
            return p.guest.accept(token, p.why) && p.guest.invite->signer == p.host.invite->signer;
        },
        http);
    panel.show();
    panel.findChild<QLineEdit*>("joinNickname")->setText("江苏小张");
    auto submit = panel.findChild<QPushButton*>("joinTeam");
    submit->click();
    CHECK(panel.waiting());
    auto requests = manage("list");
    CHECK(requests.size() == 1);
    auto item = requests[0].toObject();
    CHECK(item["nickname"] == "江苏小张");
    Action action{fixed.room, item["id"].toString(), item["device"].toString()};
    bool success = false;
    change(&panel, p.host, action, [&](bool ok, QString) { success = ok; }, admin, roster);
    CHECK(success && live.peers[1] == p.guest.device().toStdString());
    submit->click();
    CHECK(!panel.waiting() && p.guest.invite && p.guest.invite->slot == 12);
    auto saved = p.guest.account();
    CHECK(saved && saved->recovery.size() == 64 && !saved->userId.isEmpty());
    Profile laptop(p.native, p.tmp.path() + "/laptop");
    CHECK(laptop.initialize(p.why));
    CHECK(writeAtomic(laptop.dir + "/squadlink-rooms.json", fixed.encode()));
    auto acceptNew = [&](QByteArray invite, QString pin) {
        CHECK(pin == fixed.signer);
        return laptop.accept(invite, p.why);
    };
    {
        JoinPanel swap(laptop, acceptNew, http);
        swap.show();
        swap.findChild<QPushButton*>("switchDevice")->click();
        auto recovery = swap.findChild<QLineEdit*>("recoveryCode");
        CHECK(recovery->isVisible() && recovery->echoMode() == QLineEdit::Password);
        recovery->setText("invalid");
        swap.findChild<QPushButton*>("joinTeam")->click();
        CHECK(!swap.waiting());
        recovery->setText(saved->recovery);
        swap.findChild<QPushButton*>("joinTeam")->click();
        CHECK(swap.waiting() && recovery->text().isEmpty());
        CHECK(!laptop.pendingJoin().contains(saved->recovery.toLatin1()));
    }
    JoinPanel resume(laptop, acceptNew, http);
    resume.show();
    CHECK(resume.waiting() && !laptop.invite && !laptop.account());
    auto replacement = manage("list").last().toObject();
    CHECK(replacement["previous"].toString().toLatin1() == p.guest.device());
    CHECK(replacement["slot"].toInt() == 12 && replacement["nickname"] == "江苏小张");
    action = {fixed.room, replacement["id"].toString(), replacement["device"].toString(), 12,
              false, replacement["previous"].toString()};
    bool dropReceipt = false;
    auto unreliable = [&](QObject* parent, QString ip, QByteArray body, RosterReply reply) {
        if (!body.startsWith("SYNC/1 APPLY"))
            return roster(parent, ip, body, reply);
        if (dropReceipt)
            roster(parent, ip, body, [](QByteArray) {});
        reply({});
    };
    auto outcome = [&](bool ok, QString) { success = ok; };
    // Failure before any change. Database reservation must not issue an invitation.
    change(&resume, p.host, action, outcome, admin, unreliable);
    CHECK(!success && live.peers[1] == p.guest.device().toStdString());
    resume.findChild<QPushButton*>("joinTeam")->click();
    CHECK(resume.waiting() && !laptop.invite);
    QJsonObject logQuery{{"op", "logs"}, {"room", fixed.room},
                         {"gateway", QString::fromStdString(live.server)},
                         {"owner", QString::fromLatin1(p.host.device())}};
    const auto history = QJsonDocument::fromJson(call(exe, {"--admin"}, QJsonDocument(logQuery).toJson()))
                             .object()["logs"].toArray();
    CHECK(!history.isEmpty() && history.first().toObject()["action"] == "sync_failed");
    auto retry = manage("list");
    CHECK(retry.size() == 1 && retry[0].toObject()["state"] == "adding");
    // A stale action must never clobber a third device, even after reservation.
    const auto old = live.peers[1];
    live.peers[1] = p.native.publicCode(p.native.newKey()).toStdString();
    const auto third = live.peers[1];
    change(&resume, p.host, action, outcome, admin, roster);
    CHECK(!success && live.peers[1] == third);
    live.peers[1] = old;
    // The gateway applied successfully but the response never reached the owner.
    dropReceipt = true;
    change(&resume, p.host, action, outcome, admin, unreliable);
    CHECK(!success && live.peers[1] == laptop.device().toStdString());
    resume.findChild<QPushButton*>("joinTeam")->click();
    CHECK(!laptop.invite && resume.waiting());
    change(&resume, p.host, action, outcome, admin, roster);
    CHECK(success && manage("list").size() == 1);
    resume.findChild<QPushButton*>("joinTeam")->click();
    CHECK(!resume.waiting() && laptop.invite && laptop.invite->slot == 12);
    CHECK(laptop.account() && laptop.account()->userId == saved->userId);
    CHECK(laptop.account()->recovery != saved->recovery);
    action.previous.clear();
    action.remove = true;
    success = false;
    change(&panel, p.host, action, [&](bool ok, QString) { success = ok; }, admin, roster);
    CHECK(success && live.peers[1].empty() && manage("list").isEmpty());
}

void syncUi(Pair& p) {
    p.room.plan.targets.clear();
    auto initial = p.room;
    initial.plan.peers[1].clear();
    CHECK(p.host.saveRoom(initial, p.why));
    CHECK(writeAtomic(p.host.dir + "/sync.host", initial.encode()));
    int sends = 0;
    QByteArray payload;
    QString host;
    RosterReply reply;
    auto fake = [&](QObject*, QString ip, QByteArray request, RosterReply callback) {
        host = ip;
        payload = request;
        reply = callback;
        ++sends;
    };
    QStringList failures;
    QApplication::clipboard()->setText("unchanged");
    QTimer::singleShot(30, [&] {
        auto d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!d) return;
        try {
            auto guest = d->findChild<QLineEdit*>("member12");
            auto issue = d->findChild<QPushButton*>("issue12");
            auto save = d->findChild<QPushButton*>("go");
            CHECK(guest && issue && save);
            guest->setText(QString::fromLatin1(p.guest.device()));
            issue->click();
            CHECK(sends == 1 && host == p.room.endpoint);
            CHECK(payload.toStdString() == squad::sync::request(initial.plan, p.room.plan));
            CHECK(!issue->isEnabled() && !save->isEnabled());
            CHECK(QApplication::clipboard()->text() == "unchanged");
            reply("ERR CONFLICT\n");
            CHECK(issue->isEnabled() && QApplication::clipboard()->text() == "unchanged");
            CHECK(p.host.loadRoom(p.why)->encode() == initial.encode());
            issue->click();
            reply("OK\n" + QByteArray::fromStdString(initial.plan.encode()));
            CHECK(QApplication::clipboard()->text() == "unchanged");
            issue->click();
            reply("OK\n" + QByteArray::fromStdString(p.room.plan.encode()));
            CHECK(p.host.loadRoom(p.why)->encode() == p.room.encode());
            CHECK(Invite::parse(p.native, QApplication::clipboard()->text().toLatin1(), p.guest.device(),
                                p.why));
            capture(d, "host-sync");
            guest->clear();
            auto confirm = [](bool yes) {
                QTimer::singleShot(5, [yes] {
                    if (auto box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
                        box->button(yes ? QMessageBox::Yes : QMessageBox::No)->click();
                });
            };
            confirm(false);
            save->click();
            CHECK(sends == 3 && d->isVisible());
            confirm(true);
            save->click();
            CHECK(sends == 4 && payload.toStdString() == squad::sync::request(p.room.plan, initial.plan));
            reply("OK\n" + QByteArray::fromStdString(initial.plan.encode()));
        } catch (const std::exception& e) {
            failures << QString::fromUtf8(e.what());
        }
        if (d->isVisible()) d->reject();
    });
    auto window = createWindow(p.host);
    auto accepted = editHost(p.host, window.get(), fake);
    if (!failures.isEmpty()) throw std::runtime_error(failures.front().toStdString());
    CHECK(accepted && sends == 4 && p.host.invite && p.host.invite->slot == 11);
    CHECK(p.host.loadRoom(p.why)->encode() == initial.encode());
    // A read explicitly recovers from a different administrator's roster without sending a write.
    QTimer::singleShot(20, [&] {
        auto d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!d) return;
        try {
            auto load = d->findChild<QPushButton*>("readRoster");
            CHECK(load);
            QTimer::singleShot(5, [] {
                if (auto box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
                    box->button(QMessageBox::Yes)->click();
            });
            load->click();
            CHECK(sends == 5 && payload.toStdString() == squad::sync::readRequest(initial.plan));
            reply("OK\n" + QByteArray::fromStdString(p.room.plan.encode()));
            CHECK(d->findChild<QLineEdit*>("member12")->text().toLatin1() == p.guest.device());
        } catch (const std::exception& e) {
            failures << QString::fromUtf8(e.what());
        }
        d->reject();
    });
    CHECK(!editHost(p.host, window.get(), fake));
    CHECK(failures.isEmpty() && p.host.loadRoom(p.why)->encode() == p.room.encode());
    CHECK(writeAtomic(p.guest.dir + "/sync.host", initial.encode()));
    HostSync foreign(p.guest);
    CHECK(foreign.enabled && !foreign.permits(initial));
}

void hostUi(Pair& p) {
    auto w = createWindow(p.host);
    w->show();
    QTimer::singleShot(30, [&p] {
        auto d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!d) return;
        d->findChild<QLineEdit*>("endpoint")->setText(p.room.endpoint);
        d->findChild<QLineEdit*>("publicKey")->setText(QString::fromStdString(p.room.plan.server));
        d->findChild<QLineEdit*>("member12")->setText(QString::fromLatin1(p.guest.device()));
        d->findChild<QLineEdit*>("targets")->setText("1.1.1.1, 8.8.8.8");
        capture(d, "host");
        d->findChild<QPushButton*>("go")->click();
        if (d->isVisible()) d->reject();
    });
    w->findChild<QPushButton*>("host")->click();
    CHECK(p.host.invite && p.host.invite->slot == 11);
    auto saved = p.host.loadRoom(p.why);
    CHECK(saved && saved->encode() == p.room.encode());
    CHECK(w->findChild<QStackedWidget*>()->currentIndex() == 1);
    w->close();
}
} // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    if (QApplication::platformName() == "offscreen") {
        const auto fonts = qEnvironmentVariable("WINDIR") + "/Fonts/";
        QFontDatabase::addApplicationFont(fonts + "msyh.ttc");
        QFontDatabase::addApplicationFont(fonts + "msyhbd.ttc");
        const auto list = QFontDatabase::families();
        if (!list.isEmpty())
            app.setFont(
                QFont(list.contains("Microsoft YaHei UI") ? QString("Microsoft YaHei UI") : list.front()));
    }
    app.setWindowIcon(QIcon(":/app.ico"));
    try {
        Pair p;
        const auto name = app.arguments().value(1);
#define RUN(fn)                                                                                            \
    if (name == #fn) {                                                                                     \
        fn(p);                                                                                             \
        std::cout << #fn << " passed\n";                                                                   \
        return 0;                                                                                          \
    }
        RUN(identity)
        RUN(roomJoin)
        RUN(roomApproval)
        RUN(roomIntegration)
        RUN(gameCatalog)
        RUN(lobbyCodes)
        RUN(gamePanel)
        RUN(portableInvite) RUN(portableConfig) RUN(portableHost) RUN(invitations) RUN(membership)
            RUN(routes) RUN(server) RUN(lifecycle) RUN(retries) RUN(adminCli) RUN(nativeOffline) RUN(ui)
                RUN(hostUi) RUN(rosterAccess) RUN(syncServer) RUN(syncUi) RUN(membersUi) RUN(memberTraffic)
                    RUN(roster) return 2;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
