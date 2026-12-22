// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include <QUrl>
#include <array>

namespace games {
// choice.bin stores these IDs, independently of the order of buttons.
enum class Id : unsigned char { ChickenHorse = 0, Overcooked2 = 1, PlateUp = 2 };

struct Game {
    Id id;
    const char* name;
    const char* title;
    const char* hint;
    bool relay = false;
    unsigned steamApp = 0;
    int playerLimit = 0;
    unsigned short directPort = 0;
    int codeLetters = 0;
    const char* hostDirect = "";
    const char* joinDirect = "";
    const char* hostCode = "";
    const char* joinCode = "";

    QUrl launchUrl() const {
        return steamApp ? QUrl(QString("steam://run/%1").arg(steamApp)) : QUrl{};
    }

    QString normalizeCode(const QString& text) const {
        const auto trimmed = text.trimmed();
        if (!codeLetters || trimmed.size() != codeLetters) return {};
        for (const auto c : trimmed)
            if (!(c >= 'A' && c <= 'Z') && !(c >= 'a' && c <= 'z')) return {};
        return trimmed.toUpper();
    }
};

inline constexpr std::array catalog{
    Game{.id = Id::ChickenHorse,
         .name = "超级鸡马",
         .title = "手动连接",
         .hint = "若游戏没有手动连接，请切换到邀请码。",
         .steamApp = 386940,
         .playerLimit = 4,
         .directPort = 17778,
         .codeLetters = 4,
         .hostDirect = "连接游戏网后，在「网络对战」的「手动连接」选择 Host P2P 建房。保持游戏网连接。",
         .joinDirect = "等房主建好房，在「网络对战」的「手动连接」中填入房主 IP 和端口。",
         .hostCode = "在「网络对战」建房。树屋中暂停，打开「大厅」，点 **** 查看本局四字母码。",
         .joinCode = "在「网络对战」输入房主的四字母码。通过游戏大厅加入时，对局可能不走北京网关。"},
    Game{.id = Id::Overcooked2,
         .name = "胡闹厨房 2",
         .title = "Steam 好友邀请",
         .hint = "选择相同的游戏分支，在大厅接受 Steam 好友邀请。"},
    Game{.id = Id::PlateUp,
         .name = "速速上菜",
         .title = "房间码或好友邀请",
         .hint = "通过房间码或好友邀请加入餐厅。默认仅连接游戏网。",
         .relay = true},
};

constexpr const Game* find(int savedId) {
    for (const auto& game : catalog)
        if (static_cast<int>(game.id) == savedId) return &game;
    return nullptr;
}
static_assert([] {
    for (const auto& game : catalog)
        if (find(int(game.id)) != &game) return false;
    return true;
}(), "Duplicate game ID in catalog");

inline constexpr auto defaultId = Id::PlateUp;
inline constexpr int hostSlot = 11;
inline QString hostAddress() { return QString("10.77.48.%1").arg(hostSlot); }
} // namespace games
