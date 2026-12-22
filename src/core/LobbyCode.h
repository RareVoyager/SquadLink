// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include "Games.h"
#include <functional>
#include <memory>
#include <optional>

namespace games {
// Only a host explicitly sharing a code listens at a fixed port. Guests use ephemeral ports.
inline constexpr quint16 lobbyPort = 51822;
struct Datagram {
    int slot;
    quint16 port;
    QByteArray data;
};
struct LobbySocket {
    virtual ~LobbySocket() = default;
    virtual bool send(const Datagram&) = 0;
    virtual std::optional<Datagram> receive() = 0;
};
std::unique_ptr<LobbySocket> openLobbySocket(int self);

class LobbyCode {
  public:
    using Open = std::function<std::unique_ptr<LobbySocket>(int)>;
    explicit LobbyCode(Open open = openLobbySocket) : open(std::move(open)) {}
    bool start(Id, int self, const QString& share = {});
    void stop();
    bool active() const { return socket != nullptr; }
    // Drive from a UI timer. A result ends the operation, an empty string means timeout.
    std::optional<QString> poll(qint64 elapsedMs);

  private:
    Open open;
    std::unique_ptr<LobbySocket> socket;
    const Game* game{};
    QByteArray prefix, code;
    qint64 nextRequest{};
};
} // namespace games
