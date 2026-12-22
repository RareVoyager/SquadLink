// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "RoomService.h"
#include "RosterSync.hpp"
#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDialog>
#include <QMap>
#include <QFileDialog>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QTimer>

namespace lobby {
namespace {
void command(QObject* parent, const HostSync& sync, const RosterTransport& transport, QJsonObject body,
             Result result) {
    if (!sync.pin)
        return result({{"error", "unregistered"}});
    body.insert("gateway", QString::fromStdString(sync.pin->plan.server));
    body.insert("owner", QString::fromStdString(sync.pin->plan.peers[0]));
    transport(parent, sync.pin->endpoint, QJsonDocument(body).toJson(QJsonDocument::Compact),
              [result = std::move(result)](QByteArray data) {
                  auto out = QJsonDocument::fromJson(data).object();
                  result(out.isEmpty() ? QJsonObject{{"error", "ssh"}} : out);
              });
}

// The gateway and the room database cannot share a transaction. Reserve the position, compare
// the live gateway receipt, then deliver the signed invitation. Retry in place.
class Change final : public QObject {
    Profile& user;
    HostSync sync;
    Action a;
    ChangeResult done;
    RosterTransport admin, roster;
    Room next;
    QByteArray token;

    void finish(bool ok, const QString& why) {
        deleteLater();
        done(ok, why);
    }
    void send(bool final) {
        QString op = a.remove ? (final ? "release" : "revoke") : (final ? "publish" : "reserve");
        QString expected = a.remove ? (final ? "removed" : "removing") : (final ? "approved" : "adding");
        QJsonObject msg{{"op", op}, {"room", a.room}, {"id", a.id}, {"device", a.device}, {"slot", a.slot}};
        if (!a.previous.isEmpty())
            msg.insert("previous", a.previous);
        if (final && !a.remove)
            msg.insert("invite", QString::fromLatin1(token));
        command(this, sync, admin, msg, [this, expected, final](QJsonObject out) {
            if (out["state"] != expected)
                return finish(false, explain(out["error"].toString()) + " 请刷新后重试。");
            if (final)
                return finish(true, a.remove ? "已从网关移除此成员。" : "网关已确认，好友可以领取邀请。");
            apply();
        });
    }
    Room original;
    void read(QByteArray response) {
        QString error;
        auto current = sync.response(response, error);
        if (!current)
            return finish(false, error);
        original = next = *current;
        auto& peers = next.plan.peers;
        if (!a.slot && !a.remove) {
            auto free = std::find(peers.begin() + 1, peers.end(), std::string{});
            if (free == peers.end())
                return finish(false, "小队已满，请先移除一名成员。");
            a.slot = 11 + int(free - peers.begin());
            if (std::find(peers.begin(), peers.end(), a.device.toStdString()) != peers.end())
                return finish(false, "此设备已在网关登记，请核对原名单。");
        }
        if (a.slot < 12 || a.slot > 17)
            return finish(false, "成员位置无效。");
        auto& slot = peers[a.slot - 11];
        // A retry may see either side of the transition if the receipt was lost.
        if (!a.previous.isEmpty() && (a.remove || slot.empty() ||
                                      (slot != a.previous.toStdString() && slot != a.device.toStdString())))
            return finish(false, "换绑位置与原设备不匹配，未覆盖。请核对网关名单。");
        if (a.previous.isEmpty() && !slot.empty() && slot != a.device.toStdString())
            return finish(false, "该位置已由其他设备使用，未覆盖。请核对网关名单。");
        slot = a.remove ? std::string{} : a.device.toStdString();
        if (!next.valid(error))
            return finish(false, error);
        if (!a.remove) {
            token = user.issue(next, a.slot, error);
            if (token.isEmpty())
                return finish(false, error);
        }
        send(false);
    }
    void apply() {
        auto payload = QByteArray::fromStdString(squad::sync::request(original.plan, next.plan));
        roster(this, sync.pin->endpoint, payload, [this](QByteArray response) {
            QString error;
            auto actual = sync.response(response, error);
            if (!actual || actual->encode() != next.encode()) {
                const auto why =
                    (error.isEmpty() ? QString("网关名单不一致。") : error) + " 请刷新后重试。";
                QJsonObject msg{{"op", "sync_failed"},
                                {"room", a.room},
                                {"id", a.id},
                                {"device", a.device},
                                {"slot", a.slot}};
                if (!a.previous.isEmpty())
                    msg.insert("previous", a.previous);
                return command(this, sync, admin, msg, [this, why](QJsonObject) { finish(false, why); });
            }
            if (!user.saveRoom(next, error))
                return finish(false, error + " 请刷新后重试。");
            send(true);
        });
    }

  public:
    Change(QObject* parent, Profile& p, Action action, ChangeResult result, RosterTransport remote,
           RosterTransport tunnel)
        : QObject(parent), user(p), sync(p), a(std::move(action)), done(std::move(result)),
          admin(std::move(remote)), roster(std::move(tunnel)) {}
    void start() {
        if (!sync.pin || !validRoom(a.room) || !squad::publicKey(a.device.toStdString()) ||
            a.device.toLatin1() == user.device())
            return finish(false, "请核对自动同步绑定和成员身份。");
        roster(this, sync.pin->endpoint,
               QByteArray::fromStdString(squad::sync::readRequest(sync.pin->plan)),
               [this](QByteArray data) { read(data); });
    }
};

class Manager final : public QDialog {
    Profile& user;
    HostSync sync;
    RosterTransport admin, roster;
    QLineEdit *title = new QLineEdit, *origin = new QLineEdit, *number = new QLineEdit;
    QWidget *form = new QWidget, *actions = new QWidget;
    QPushButton* history = new QPushButton("操作记录");
    QPushButton *pause = new QPushButton, *create = new QPushButton("创建房间"),
                *reload = new QPushButton("刷新");
    QTableWidget* people = new QTableWidget(0, 4);
    QLabel* note = new QLabel;
    QLabel* heading = new QLabel("管理我的小队");
    Directory config;
    bool accepting = false, waiting = false;
    QTimer timer;
    void done(int rc) override {
        if (!waiting)
            QDialog::done(rc);
    }
    void status(QString text, bool error = false) {
        note->setStyleSheet(error ? "color:#ab344b;" : "color:#505e80;");
        note->setText(text);
    }
    void busy(bool active) {
        waiting = active;
        history->setEnabled(!active);
        for (QWidget* box : {form, actions, static_cast<QWidget*>(people), static_cast<QWidget*>(reload)})
            box->setEnabled(!active);
    }
    void refresh(QString text = {}, bool error = false) {
        if (waiting)
            return;
        busy(true);
        command(this, sync, admin, {{"op", "list"}}, [this, text, error](QJsonObject out) {
            busy(false);
            if (out["error"] == "unregistered") {
                form->show();
                history->hide();
                actions->hide();
                people->hide();
                status(text.isEmpty() ? "首次创建后可导出固定小队配置，或直接分享房间号。" : text, error);
                return;
            }
            if (!validRoom(out["room"].toString()) || !validOrigin(out["origin"].toString()) ||
                !out["people"].isArray() || !out["open"].isBool()) {
                status("读取失败，请检查房间管理命令、数据库和 SSH。", true);
                return;
            }
            form->hide();
            history->show();
            actions->show();
            people->show();
            config.origin = out["origin"].toString();
            config.room = out["room"].toString();
            accepting = out["open"].toBool();
            heading->setText(out["title"].toString() + "   ·   " + config.room);
            pause->setText(accepting ? "暂停申请" : "开放申请");
            people->setRowCount(0);
            for (const auto& item : out["people"].toArray())
                row(item.toObject());
            if (!text.isEmpty())
                status(text, error);
            else
                status("同意前请和好友核对设备标识。固定小队和房间号共用这份名单。");
        });
    }
    void submit(QJsonObject input) {
        if (waiting)
            return;
        busy(true);
        command(this, sync, admin, input, [this](QJsonObject out) {
            busy(false);
            if (out.contains("error"))
                return status(explain(out["error"].toString()), true);
            refresh();
        });
    }
    void row(const QJsonObject& info) {
        int n = people->rowCount();
        people->insertRow(n);
        auto who = info["nickname"].toString();
        auto state = info["state"].toString();
        Action a{config.room, info["id"].toString(),      info["device"].toString(), info["slot"].toInt(),
                 false,       info["previous"].toString()};
        const bool replacing = !a.previous.isEmpty();
        bool pending = state == "pending", adding = state == "adding", removing = state == "removing";
        people->setItem(n, 0, new QTableWidgetItem(who));
        people->setItem(n, 1, new QTableWidgetItem(checkCode(a.device.toLatin1())));
        people->setItem(n, 2,
                        new QTableWidgetItem(replacing  ? (pending ? "换绑待审" : "换绑待同步")
                                             : pending  ? "待审批"
                                             : adding   ? "待同步"
                                             : removing ? "移除中"
                                                        : QString("已加入 .%1").arg(a.slot)));
        auto box = new QWidget;
        auto buttons = new QHBoxLayout(box);
        buttons->setContentsMargins(2, 2, 2, 2);
        auto btn = [buttons](QString caption, QString key) {
            auto b = new QPushButton(caption);
            b->setObjectName(key);
            buttons->addWidget(b);
            return b;
        };
        if (pending || adding)
            connect(btn(pending ? "同意" : "重试", "approve"), &QPushButton::clicked, this,
                    [this, a] { updateMember(a); });
        if (replacing && adding) {
            people->setCellWidget(n, 3, box);
            return;
        }
        connect(btn(pending    ? "拒绝"
                    : removing ? "重试"
                               : "移除",
                    pending ? "reject" : "remove"),
                &QPushButton::clicked, this, [this, a, pending, who]() mutable {
                    if (pending)
                        return submit(
                            {{"op", "reject"}, {"room", a.room}, {"id", a.id}, {"device", a.device}});
                    if (QMessageBox::question(this, "移除成员", "确认从游戏网移除 " + who + " 吗？",
                                              QMessageBox::Yes | QMessageBox::No,
                                              QMessageBox::No) != QMessageBox::Yes)
                        return;
                    a.remove = true;
                    updateMember(a);
                });
        people->setCellWidget(n, 3, box);
    }
    void showHistory() {
        if (waiting || !validRoom(config.room))
            return;
        busy(true);
        command(this, sync, admin, {{"op", "logs"}, {"room", config.room}}, [this](QJsonObject out) {
            busy(false);
            if (!out["logs"].isArray())
                return status(explain(out["error"].toString()), true);
            static const QMap<QString, QString> names{
                {"create", "创建小队"},        {"open", "开放申请"},       {"close", "暂停申请"},
                {"join", "申请入队"},          {"rebind", "申请换绑"},     {"cancel", "撤回申请"},
                {"reject", "拒绝申请"},        {"reserve", "确认席位"},    {"publish", "发放邀请"},
                {"sync_failed", "网关未确认"}, {"revoke", "停止发放邀请"}, {"release", "移除成员"}};
            QDialog dialog(this);
            dialog.setWindowTitle("小队操作记录");
            auto layout = new QVBoxLayout(&dialog);
            layout->addWidget(new QLabel("最近 50 条操作 · 按本机时间显示"));
            auto table = new QTableWidget(0, 5);
            table->setObjectName("events");
            table->setHorizontalHeaderLabels({"时间", "操作人", "操作", "申请编号", "结果"});
            table->verticalHeader()->hide();
            table->setEditTriggers(QAbstractItemView::NoEditTriggers);
            for (const auto& value : out["logs"].toArray()) {
                const auto item = value.toObject();
                int row = table->rowCount();
                table->insertRow(row);
                auto actor = item["user_id"].toString(), target = item["target_id"].toString();
                auto stamp = QDateTime::fromSecsSinceEpoch(item["created_at"].toString().toLongLong());
                QString action = names.value(item["action"].toString(), "其他");
                if (item["detail"] == "rebind")
                    action += "（换绑）";
                const QStringList labels{stamp.toString("yyyy-MM-dd HH:mm:ss"),
                                         actor.isEmpty() ? QString("申请人") : QString("账号 ") + actor,
                                         action, target.isEmpty() ? QString("—") : target,
                                         item["result"] == "ok" ? QString("成功") : QString("待重试")};
                for (int i = 0; i < labels.size(); ++i)
                    table->setItem(row, i, new QTableWidgetItem(labels[i]));
            }
            table->setColumnWidth(0, 170);
            table->setColumnWidth(2, 154);
            table->horizontalHeader()->setStretchLastSection(true);
            layout->addWidget(table);
            dialog.resize(668, 376);
            dialog.exec();
        });
    }
    void updateMember(const Action& a) {
        if (waiting)
            return;
        if (!a.previous.isEmpty() &&
            QMessageBox::question(
                this, "确认更换设备",
                QString("将位置 .%1 从 %2 换到 %3。旧设备会断开，请先与好友核对新设备标识。")
                    .arg(a.slot)
                    .arg(checkCode(a.previous.toLatin1()), checkCode(a.device.toLatin1())),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        busy(true);
        status("正在核对并更新网关名单，请稍候…");
        change(
            this, user, a,
            [this](bool ok, QString note) {
                busy(false);
                refresh(note, !ok);
            },
            admin, roster);
    }
    void exportConfig(bool fixed) {
        auto file =
            QFileDialog::getSaveFileName(this, "导出给好友的配置", "squadlink-rooms.json", "JSON (*.json)");
        if (file.isEmpty())
            return;
        auto exported = fixed ? config : Directory{config.origin, {}, {}};
        bool ok = writeAtomic(file, exported.encode());
        status(ok ? "请通过可信渠道发送配置，好友可以直接导入。" : "配置写入失败。", !ok);
    }

  public:
    Manager(Profile& p, QWidget* parent, RosterTransport a, RosterTransport r)
        : QDialog(parent), user(p), sync(p), admin(std::move(a)), roster(std::move(r)) {
        setObjectName("owner");
        setWindowTitle("小队管理 · SquadLink");
        setMinimumWidth(600);
        config.signer = QString::fromLatin1(p.invite->signer.toBase64());
        auto root = new QVBoxLayout(this);
        root->setContentsMargins(22, 20, 22, 18);
        root->setSpacing(12);
        heading->setObjectName("heading");
        heading->setTextFormat(Qt::PlainText);
        auto top = new QHBoxLayout;
        top->addWidget(heading, 1);
        history->setObjectName("roomHistory");
        history->hide();
        top->addWidget(history);
        connect(history, &QPushButton::clicked, this, [this] { showHistory(); });
        top->addWidget(reload);
        root->addLayout(top);
        auto fields = new QVBoxLayout(form);
        fields->setContentsMargins(0, 0, 0, 0);
        title->setPlaceholderText("小队名称");
        title->setMaxLength(24);
        number->setPlaceholderText("自选 6 位房间号");
        number->setMaxLength(6);
        origin->setPlaceholderText("房间服务地址，如 https://team.example.com");
        title->setObjectName("roomTitle");
        number->setObjectName("newRoomNumber");
        origin->setObjectName("newOrigin");
        create->setObjectName("createRoom");
        fields->addWidget(title);
        fields->addWidget(number);
        fields->addWidget(origin);
        fields->addWidget(create);
        form->hide();
        root->addWidget(form);
        auto tools = new QHBoxLayout(actions);
        tools->setContentsMargins(0, 0, 0, 0);
        auto copy = new QPushButton("复制房间号");
        auto fixed = new QPushButton("导出固定小队");
        auto numbered = new QPushButton("导出房间号模式");
        tools->addWidget(copy);
        tools->addWidget(fixed);
        tools->addWidget(numbered);
        tools->addWidget(pause);
        root->addWidget(actions);
        actions->hide();
        people->setHorizontalHeaderLabels({"昵称", "设备标识", "状态", "操作"});
        people->setEditTriggers(QAbstractItemView::NoEditTriggers);
        people->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        people->verticalHeader()->hide();
        people->verticalHeader()->setDefaultSectionSize(45);
        people->setColumnWidth(3, 162);
        people->setMinimumHeight(256);
        people->hide();
        root->addWidget(people);
        note->setWordWrap(true);
        note->setTextFormat(Qt::PlainText);
        root->addWidget(note);
        connect(create, &QPushButton::clicked, this, [this] {
            if (title->text().trimmed().isEmpty() || !validRoom(number->text()) ||
                !validOrigin(origin->text().trimmed()))
                return status("请核对名称、六位数字房间号和 HTTPS 地址。", true);
            submit({{"op", "create"},
                    {"title", title->text().trimmed()},
                    {"room", number->text()},
                    {"origin", origin->text().trimmed()}});
        });
        connect(reload, &QPushButton::clicked, this, [this] { refresh(); });
        timer.setInterval(15000);
        connect(&timer, &QTimer::timeout, this, [this] {
            if (!waiting && people->isVisible() && QApplication::activeModalWidget() == this &&
                !people->underMouse() && !QApplication::mouseButtons())
                refresh();
        });
        timer.start();
        connect(pause, &QPushButton::clicked, this,
                [this] { submit({{"op", accepting ? "close" : "open"}, {"room", config.room}}); });
        connect(fixed, &QPushButton::clicked, this, [this] { exportConfig(true); });
        connect(numbered, &QPushButton::clicked, this, [this] { exportConfig(false); });
        connect(copy, &QPushButton::clicked, this, [this] {
            QApplication::clipboard()->setText(config.room);
            status("房间号已复制。首次使用的好友还需要服务地址或配置。");
        });
        status("正在通过 SSH 获取小队信息…");
        refresh();
    }
};
} // namespace

void change(QObject* parent, Profile& p, const Action& action, ChangeResult done, RosterTransport admin,
            RosterTransport roster) {
    auto change = new Change(parent, p, action, std::move(done), std::move(admin), std::move(roster));
    change->start();
}

void manage(Profile& p, QWidget* parent, RosterTransport admin, RosterTransport roster) {
    HostSync sync(p);
    if (!sync.pin || !p.invite || p.invite->slot != 11 || sync.pin->endpoint != p.invite->endpoint ||
        p.invite->serverKey.toBase64().toStdString() != sync.pin->plan.server || p.invite->port != 51820) {
        QMessageBox::information(parent, "小队管理", "请先配置房主自动同步，保存并使用已绑定的房间。");
        return;
    }
    QString error;
    auto own = p.issue(*sync.pin, 11, error);
    auto signedRoom = Invite::parse(p.api, own, p.device(), error);
    if (!signedRoom || signedRoom->signer != p.invite->signer) {
        QMessageBox::warning(parent, "小队管理", "签名身份与当前房主不一致，请先核对房主配置。");
        return;
    }
    Manager dialog(p, parent, std::move(admin), std::move(roster));
    dialog.exec();
}
} // namespace lobby
