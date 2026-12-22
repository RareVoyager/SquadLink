// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <net/if.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include "LobbyCode.h"
#include "MemberNetwork.h"
#include <cstring>
#include <QRandomGenerator>

namespace games {
namespace {
sockaddr_in address(int slot, quint16 port) {
    sockaddr_in addr{};
#ifdef __APPLE__
    addr.sin_len = sizeof addr;
#endif
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(0x0a4d3000u + unsigned(slot));
    addr.sin_port = htons(port);
    return addr;
}

// Keep both ends on the same game interface as the team roster. No wildcard bind or public listener.
class GameSocket final : public LobbySocket {
#ifdef _WIN32
    SOCKET fd = INVALID_SOCKET;
    bool ready = false;
#else
    int fd = -1;
#endif
    int self = 0;
    unsigned index = 0;

  public:
    ~GameSocket() override {
#ifdef _WIN32
        if (fd != INVALID_SOCKET) closesocket(fd);
        if (ready) WSACleanup();
#else
        if (fd >= 0) close(fd);
#endif
    }
    bool bindTo(int slot) {
        self = slot;
#ifdef _WIN32
        WSADATA data{};
        ready = WSAStartup(MAKEWORD(2, 2), &data) == 0;
        if (!ready) return false;
#endif
        index = gameInterface(self, 1);
        if (!index) return false;
#ifdef _WIN32
        fd = WSASocketW(AF_INET, SOCK_DGRAM, IPPROTO_UDP, nullptr, 0,
                        WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT);
        u_long nonBlocking = 1;
        const auto nic = htonl(index);
        if (fd == INVALID_SOCKET || ioctlsocket(fd, FIONBIO, &nonBlocking) ||
            setsockopt(fd, IPPROTO_IP, IP_UNICAST_IF, reinterpret_cast<const char*>(&nic), sizeof nic))
            return false;
#else
        fd = socket(AF_INET, SOCK_DGRAM, 0);
        if (fd < 0 || fcntl(fd, F_SETFD, FD_CLOEXEC) < 0 || fcntl(fd, F_SETFL, O_NONBLOCK) < 0)
            return false;
#ifdef __APPLE__
        if (setsockopt(fd, IPPROTO_IP, IP_BOUND_IF, &index, sizeof index)) return false;
#else
        char name[IF_NAMESIZE];
        if (!if_indextoname(index, name) ||
            setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, name, std::strlen(name) + 1))
            return false;
#endif
#endif
        const auto local = address(self, self == hostSlot ? lobbyPort : 0);
        return bind(fd, reinterpret_cast<const sockaddr*>(&local), sizeof local) == 0;
    }

    bool send(const Datagram& packet) override {
        if (!squad::roster::member(packet.slot) || !packet.port || packet.data.size() > 96 ||
            gameInterface(self, packet.slot) != index)
            return false;
        const auto to = address(packet.slot, packet.port);
        return sendto(fd, packet.data.constData(), int(packet.data.size()), 0,
                      reinterpret_cast<const sockaddr*>(&to), sizeof to) == packet.data.size();
    }
    std::optional<Datagram> receive() override {
        sockaddr_in from{};
#ifdef _WIN32
        int size = sizeof from;
#else
        socklen_t size = sizeof from;
#endif
        char buf[97];
        const auto n = recvfrom(fd, buf, sizeof buf, 0, reinterpret_cast<sockaddr*>(&from), &size);
        if (n <= 0 || n > 96) return {};
        return Datagram{squad::roster::sourceSlot(ntohl(from.sin_addr.s_addr)), ntohs(from.sin_port),
                        QByteArray(buf, n)};
    }
};
} // namespace

std::unique_ptr<LobbySocket> openLobbySocket(int self) {
    auto socket = std::make_unique<GameSocket>();
    if (!socket->bindTo(self)) return {};
    return socket;
}

void LobbyCode::stop() {
    socket.reset();
    code.clear();
    prefix.clear();
    game = nullptr;
}

bool LobbyCode::start(Id id, int self, const QString& share) {
    stop();
    game = find(int(id));
    if (!game || !game->codeLetters || !squad::roster::member(self)) return false;
    if (self == hostSlot) {
        code = game->normalizeCode(share).toLatin1();
        if (code.isEmpty()) return false;
    } else if (!share.isEmpty()) {
        return false;
    }
    socket = open(self);
    if (!socket) {
        stop();
        return false;
    }
    prefix = "SL-CODE/1 " + QByteArray::number(int(id)) + ' ';
    if (code.isEmpty())
        prefix += QByteArray::number(QRandomGenerator::system()->generate64(), 16).rightJustified(16, '0');
    nextRequest = 0;
    return true;
}

std::optional<QString> LobbyCode::poll(qint64 elapsedMs) {
    if (!socket) return {};
    const bool hosting = !code.isEmpty();
    if (elapsedMs >= (hosting ? 600000 : 2400)) {
        stop();
        return QString{};
    }
    if (!hosting && elapsedMs >= nextRequest) {
        if (!socket->send({hostSlot, lobbyPort, prefix})) {
            stop();
            return QString{};
        }
        nextRequest = elapsedMs + 800;
    }
    // Bound work per event. A reply repeats the exact game ID and this particular request's nonce.
    for (int i = 0; i < 8; ++i) {
        const auto packet = socket->receive();
        if (!packet) break;
        const auto& data = packet->data;
        if (!data.startsWith(prefix)) continue;
        if (hosting) {
            if (packet->slot <= hostSlot || !squad::roster::member(packet->slot) || !packet->port ||
                data.size() != prefix.size() + 16)
                continue;
            const auto nonce = data.last(16);
            if (QByteArray::fromHex(nonce).toHex() != nonce) continue;
            socket->send({packet->slot, packet->port, data + ' ' + code});
        } else if (packet->slot == hostSlot && packet->port == lobbyPort &&
                   data.size() == prefix.size() + 1 + game->codeLetters && data[prefix.size()] == ' ') {
            const auto result = game->normalizeCode(QString::fromLatin1(data.last(game->codeLetters)));
            if (result.isEmpty()) continue;
            stop();
            return result;
        }
    }
    return {};
}
} // namespace games
