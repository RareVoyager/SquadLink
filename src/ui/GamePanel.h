// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include "LinkStatus.h"
#include "LobbyCode.h"
#include "MemberNetwork.h"
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QFrame>
#include <QThreadPool>
#include <QTimer>

class QLabel;
class QLineEdit;
class QPushButton;
class QCheckBox;

struct GameActions {
    std::function<bool(const QUrl&)> launch = QDesktopServices::openUrl;
    std::function<PingResult(int, int)> ping = pingMember;
    games::LobbyCode::Open open = games::openLobbySocket;
};

// One view for every game. Mode changes do not alter the current tunnel.
class GamePanel final : public QFrame {
  public:
    explicit GamePanel(GameActions = {});
    ~GamePanel() override;
    void select(const games::Game&, int slot, const QStringList& targets, bool codeMode = false);
    void setStatus(const Status&);
    void restoreRelay();
    bool useRelay() const;
    bool byCode() const;

  private:
    GameActions actions;
    games::LobbyCode lobby;
    QTimer timer;
    QElapsedTimer elapsed;
    QThreadPool pool;
    const games::Game* game = nullptr;
    int self = 0;
    unsigned generation = 0;
    bool online = false, measuring = false, relayAvailable = false, usingCode = false;
    QLabel *title, *detail, *feedback, *routes, *address;
    QPushButton *direct, *codeMode, *launch, *test, *copyHost, *exchange, *copyCode;
    QLineEdit* code;
    QCheckBox* relay;
    void resetSession();
    void setMode(bool useCode);
    void updateActions();
    void showResult(const QString&, bool error = false);
    void probe();
    void exchangeCode();
    void tick();
};
