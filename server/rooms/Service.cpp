// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include "Service.h"
#include <sodium.h>
#include <chrono>
#include "../Plan.hpp"
#include <regex>

namespace rooms {
using Json = nlohmann::json;
using std::string;
string field(const Json& in, const char* key) {
    if (!in.contains(key) || !in[key].is_string())
        throw Error{"invalid"};
    auto s = in[key].get<string>();
    if (s.empty() || s.find_first_of("\r\n\t") != string::npos || s.find('\0') != string::npos)
        throw Error{"invalid"};
    return s;
}
string label(const Json& in, const char* name) {
    auto s = field(in, name);
    if (s.front() == ' ' || s.back() == ' ' ||
        std::any_of(s.begin(), s.end(), [](unsigned char c) { return c < 32 || c == 127; }) ||
        std::count_if(s.begin(), s.end(), [](unsigned char c) { return (c & 0xc0) != 0x80; }) > 24)
        throw Error{"invalid"};
    return s;
}
string number(const Json& in) {
    auto s = field(in, "room");
    if (s.size() != 6 || s.find_first_not_of("0123456789") != string::npos)
        throw Error{"invalid"};
    return s;
}
string key(const Json& in, const char* name) {
    auto k = field(in, name);
    if (!squad::publicKey(k))
        throw Error{"invalid"};
    return k;
}

// Tickets are 32 random bytes from the client. A separate context for the
// recovery value lets status be retried without storing a recoverable secret.
string digest(const string& text) {
    unsigned char bytes[crypto_hash_sha256_BYTES];
    crypto_hash_sha256(bytes, reinterpret_cast<const unsigned char*>(text.data()), text.size());
    char hex[2 * sizeof bytes + 1];
    return sodium_bin2hex(hex, sizeof hex, bytes, sizeof bytes);
}
string secret(const Json& in, const char* name) {
    const auto value = field(in, name);
    if (value.size() != 64 || value.find_first_not_of("0123456789abcdef") != string::npos)
        throw Error{"invalid"};
    return value;
}
string recoveryCode(const string& ticket) {
    return digest("SquadLink/recovery/v1/" + ticket);
}
struct Clock {
    const long long seconds = std::chrono::duration_cast<std::chrono::seconds>(
                                  std::chrono::system_clock::now().time_since_epoch())
                                  .count();
    const string now = std::to_string(seconds);
    const string deadline = std::to_string(seconds + 20 * 60);
};
void audit(Transaction& db, const Clock& time, const string& team, const string& actor,
           const string& action, const string& request = {}, const string& detail = {},
           const string& result = "ok") {
    db.run("INSERT INTO sl_logs(team_id,user_id,action,target_id,result,detail,created_at) "
           "VALUES(?,NULLIF(?,''),?,NULLIF(?,''),?,?,?)",
           {team, actor, action, request, result, detail, time.now});
}
void expire(Transaction& db, const string& team, const Clock& time) {
    db.run("UPDATE sl_requests SET state='expired',next_hash=NULL,updated_at=? "
           "WHERE team_id=? AND state='pending' AND expires_at<=?",
           {time.now, team, time.now});
    db.run("UPDATE sl_requests SET invitation=NULL WHERE team_id=? AND invitation IS NOT NULL "
           "AND expires_at<=?",
           {team, time.now});
    db.run(
        "DELETE FROM sl_requests WHERE team_id=? AND state IN ('expired','rejected','removed','cancelled') "
        "AND updated_at<?",
        {team, std::to_string(time.seconds - 86400)});
}

Json join(Transaction& db, const Json& in, const string& ticket) {
    auto room = number(in), device = key(in, "device");
    auto rows = db.lock("SELECT id,gateway,status,max_members FROM sl_teams WHERE join_code=?", {room});
    if (rows.empty() || rows[0][2] != "open")
        throw Error{"closed"};
    const auto& team = rows[0][0];
    if (device == rows[0][1])
        throw Error{"invalid"};
    Clock time;
    expire(db, team, time);
    if (!db.run("SELECT id FROM sl_users WHERE public_key=?", {device}).empty())
        throw Error{"conflict"};
    const bool change = in.contains("recovery");
    string user, previous, nickname;
    if (change) {
        auto found = db.run("SELECT u.id,u.public_key,u.nickname FROM sl_users u "
                            "JOIN sl_team_members m ON m.user_id=u.id "
                            "WHERE m.team_id=? AND m.slot<>11 AND u.recovery_hash=? "
                            "AND u.status='active' AND m.status='active'",
                            {team, digest(secret(in, "recovery"))});
        if (found.empty())
            throw Error{"recovery"};
        user = found[0][0];
        previous = found[0][1];
        nickname = found[0][2];
    } else {
        nickname = label(in, "nickname");
        auto count = db.run("SELECT COUNT(*) FROM sl_team_members WHERE team_id=?", {team});
        if (std::stoi(count[0][0]) >= std::stoi(rows[0][3]))
            throw Error{"full"};
    }
    if (std::stoi(db.run("SELECT COUNT(*) FROM sl_requests WHERE team_id=? AND state='pending'",
                         {team})[0][0]) >= 16)
        throw Error{"busy"};
    db.run("INSERT INTO sl_requests(team_id,user_id,nickname,device,previous_key,ticket_hash,next_hash,"
           "state,created_at,updated_at,expires_at) "
           "VALUES(?,NULLIF(?,''),?,?,NULLIF(?,''),?,?,'pending',?,?,?)",
           {team, user, nickname, device, previous, digest(ticket), digest(recoveryCode(ticket)), time.now,
            time.now, time.deadline});
    const auto id = db.insertedId();
    audit(db, time, team, user, change ? "rebind" : "join", id);
    return {{"state", "pending"}};
}

Json guest(Transaction& db, const string& op, const Json& in) {
    auto ticket = secret(in, "ticket");
    if (op == "join")
        return join(db, in, ticket);
    const auto hash = digest(ticket);
    const string query =
        "SELECT id,team_id,user_id,state,invitation,expires_at FROM sl_requests WHERE ticket_hash=?";
    auto rows = op == "cancel" ? db.lock(query, {hash}) : db.run(query, {hash});
    if (rows.empty())
        throw Error{"missing"};
    const auto& row = rows[0];
    const auto& state = row[3];
    Clock time;
    if (state == "adding")
        return {{"state", "pending"}};
    if ((state == "approved" || state == "pending") && std::stoll(row[5]) <= time.seconds)
        return {{"state", "expired"}};
    if (op == "cancel" && state == "pending") {
        db.run("UPDATE sl_requests SET state='cancelled',next_hash=NULL,updated_at=? WHERE id=?",
               {time.now, row[0]});
        audit(db, time, row[1], row[2], "cancel", row[0]);
        return {{"state", "cancelled"}};
    }
    if (state == "approved") {
        auto active =
            db.run("SELECT u.recovery_hash FROM sl_users u JOIN sl_team_members m ON m.user_id=u.id "
                   "WHERE m.team_id=? AND u.id=? AND m.status='active' AND u.status='active'",
                   {row[1], row[2]});
        auto code = recoveryCode(ticket);
        if (active.empty() || active[0][0] != digest(code) || row[4].empty())
            return {{"state", "removed"}};
        return {{"state", "approved"}, {"user_id", row[2]}, {"invite", row[4]}, {"recovery", code}};
    }
    return {{"state", state}};
}

string addUser(Transaction& db, const Clock& time, const string& name, const string& device,
               const string& status) {
    db.run("INSERT INTO sl_users(nickname,public_key,status,created_at,updated_at) VALUES(?,?,?,?,?)",
           {name, device, status, time.now, time.now});
    return db.insertedId();
}
void createTeam(Transaction& db, const Json& in, const string& gateway, const string& owner) {
    auto url = field(in, "origin");
    if (owner == gateway || url.size() > 255 ||
        !std::regex_match(url, std::regex("https://[A-Za-z0-9.-]+(:[0-9]{1,5})?")))
        throw Error{"invalid"};
    Clock time;
    auto user =
        addUser(db, time, in.contains("nickname") ? label(in, "nickname") : "房主", owner, "active");
    db.run("INSERT INTO sl_teams(join_code,name,origin,gateway,owner_id,created_at,updated_at) "
           "VALUES(?,?,?,?,?,?,?)",
           {number(in), label(in, "title"), url, gateway, user, time.now, time.now});
    auto team = db.insertedId();
    db.run("INSERT INTO sl_team_members(team_id,user_id,slot,status,joined_at) VALUES(?,?,11,'active',?)",
           {team, user, time.now});
    audit(db, time, team, user, "create");
}
Json directory(Transaction& db, const Params& info) {
    Json people = Json::array();
    for (const auto& row : db.run(
             "SELECT r.id,r.nickname,r.device,r.state,m.slot,r.previous_key,r.user_id FROM sl_requests r "
             "LEFT JOIN sl_team_members m ON m.team_id=r.team_id AND m.user_id=r.user_id "
             "WHERE r.team_id=? AND r.state IN ('pending','adding','approved','removing') "
             "AND NOT (r.state='approved' AND m.status='replacing') ORDER BY r.id",
             {info[0]})) {
        Json person = {{"id", row[0]},
                       {"nickname", row[1]},
                       {"device", row[2]},
                       {"state", row[3]},
                       {"slot", row[4].empty() ? 0 : std::stoi(row[4])},
                       {"user_id", row[6]}};
        if ((row[3] == "pending" || row[3] == "adding") && !row[5].empty())
            person["previous"] = row[5];
        people.push_back(person);
    }
    return {{"room", info[1]},
            {"title", info[2]},
            {"origin", info[3]},
            {"open", info[4] == "open"},
            {"people", people}};
}
Json history(Transaction& db, const string& team) {
    Json events = Json::array();
    for (const auto& e : db.run("SELECT user_id,action,target_id,result,detail,created_at FROM sl_logs "
                                "WHERE team_id=? ORDER BY id DESC LIMIT 50",
                                {team}))
        events.push_back({{"user_id", e[0]},
                          {"action", e[1]},
                          {"target_id", e[2]},
                          {"result", e[3]},
                          {"detail", e[4]},
                          {"created_at", e[5]}});
    return {{"logs", events}};
}

// Only available on the authenticated SSH command's stdin. Reserve a slot before
// touching the gateway. A missing receipt leaves an idempotent retry in place.
Json admin(Transaction& db, const Json& in) {
    auto op = field(in, "op"), gateway = key(in, "gateway"), owner = key(in, "owner");
    if (op == "create")
        createTeam(db, in, gateway, owner);
    auto found = db.lock("SELECT t.id,t.join_code,t.name,t.origin,t.status,t.owner_id,t.max_members "
                         "FROM sl_teams t JOIN sl_users u ON u.id=t.owner_id "
                         "WHERE t.gateway=? AND u.public_key=? AND u.status='active'",
                         {gateway, owner});
    if (found.empty())
        throw Error{"unregistered"};
    const auto& info = found[0];
    const auto& team = info[0];
    const auto& actor = info[5];
    Clock time;
    expire(db, team, time);
    if (op == "list" || op == "create")
        return directory(db, info);
    if (info[1] != number(in))
        throw Error{"conflict"};
    if (op == "logs")
        return history(db, team);
    if (op == "open" || op == "close") {
        db.run("UPDATE sl_teams SET status=?,updated_at=? WHERE id=?",
               {op == "open" ? "open" : "closed", time.now, team});
        audit(db, time, team, actor, op);
        return {{"state", op}};
    }
    auto id = field(in, "id"), device = key(in, "device");
    if (id.size() > 20 || id.find_first_not_of("0123456789") != string::npos)
        throw Error{"invalid"};
    auto requests = db.lock("SELECT state,user_id,nickname,previous_key,next_hash FROM sl_requests "
                            "WHERE team_id=? AND id=? AND device=?",
                            {team, id, device});
    if (requests.empty())
        throw Error{"missing"};
    const auto& request = requests[0];
    const auto& state = request[0];
    auto user = request[1];
    const bool changing = !request[3].empty() && (state == "pending" || state == "adding");
    auto success = [&](const string& value) {
        audit(db, time, team, actor, op, id, changing ? "rebind" : "");
        return Json{{"state", value}};
    };
    if (op == "reject" && state == "pending") {
        db.run(
            "UPDATE sl_requests SET state='rejected',handled_by=?,next_hash=NULL,updated_at=? WHERE id=?",
            {actor, time.now, id});
        return success("rejected");
    }
    int position = in.at("slot").get<int>();
    if (position < 12 || position > 17)
        throw Error{"invalid"};
    auto target = std::to_string(position);
    if (changing && (!in.contains("previous") || key(in, "previous") != request[3]))
        throw Error{"conflict"};
    if (!changing && in.contains("previous"))
        throw Error{"conflict"};
    if (op == "reserve" && state == "pending" && !changing) {
        auto count = db.run("SELECT COUNT(*) FROM sl_team_members WHERE team_id=?", {team});
        if (std::stoi(count[0][0]) >= std::stoi(info[6]))
            throw Error{"full"};
        user = addUser(db, time, request[2], device, "adding");
        db.run(
            "INSERT INTO sl_team_members(team_id,user_id,slot,status,joined_at) VALUES(?,?,?,'adding',?)",
            {team, user, target, time.now});
    } else {
        if (user.empty())
            throw Error{"conflict"};
        auto members = db.run("SELECT m.slot,m.status,u.public_key FROM sl_team_members m "
                              "JOIN sl_users u ON u.id=m.user_id WHERE m.team_id=? AND m.user_id=?",
                              {team, user});
        if (members.empty() || members[0][0] != target || members[0][2] != (changing ? request[3] : device))
            throw Error{"conflict"};
        const auto& membership = members[0][1];
        if (changing) {
            if (membership != (state == "pending" ? "active" : "replacing"))
                throw Error{"conflict"};
            if (op == "reserve" && state == "pending") {
                if (!db.run("SELECT id FROM sl_users WHERE public_key=?", {device}).empty())
                    throw Error{"conflict"};
                db.run("UPDATE sl_team_members SET status='replacing' WHERE team_id=? AND user_id=?",
                       {team, user});
            }
        } else if (membership == "replacing")
            throw Error{"conflict"};
    }
    if (op == "reserve" && state == "pending") {
        db.run("UPDATE sl_requests SET state='adding',user_id=?,handled_by=?,updated_at=? WHERE id=?",
               {user, actor, time.now, id});
        return success("adding");
    }
    if (op == "reserve" && state == "adding")
        return success("adding");
    if (op == "sync_failed" && (state == "adding" || state == "removing")) {
        audit(db, time, team, actor, "sync_failed", id, state, "retry");
        return {{"state", state}};
    }
    if (op == "publish" && state == "adding") {
        auto invite = field(in, "invite");
        if (!invite.starts_with("PL1.") || invite.size() > 2048)
            throw Error{"invalid"};
        if (changing)
            db.run("UPDATE sl_requests SET state='removed',invitation=NULL,updated_at=? "
                   "WHERE team_id=? AND user_id=? AND state='approved'",
                   {time.now, team, user});
        db.run("UPDATE sl_users SET status='active',public_key=?,recovery_hash=?,updated_at=? WHERE id=?",
               {device, request[4], time.now, user});
        db.run("UPDATE sl_team_members SET status='active' WHERE team_id=? AND user_id=?", {team, user});
        db.run("UPDATE sl_requests SET "
               "state='approved',invitation=?,next_hash=NULL,updated_at=?,expires_at=? WHERE id=?",
               {invite, time.now, time.deadline, id});
        return success("approved");
    }
    if (op == "revoke" && !changing && (state == "approved" || state == "adding" || state == "removing")) {
        // An unapproved request to replace the revoked device must never resurrect it.
        db.run("UPDATE sl_requests SET state='rejected',next_hash=NULL,handled_by=?,updated_at=? "
               "WHERE team_id=? AND user_id=? AND state='pending'",
               {actor, time.now, team, user});
        db.run("UPDATE sl_requests SET state='removing',invitation=NULL,next_hash=NULL,updated_at=? WHERE "
               "id=?",
               {time.now, id});
        db.run("UPDATE sl_team_members SET status='removing' WHERE team_id=? AND user_id=?", {team, user});
        return success("removing");
    }
    if (op == "release" && state == "removing") {
        db.run("DELETE FROM sl_team_members WHERE team_id=? AND user_id=?", {team, user});
        db.run("UPDATE sl_users SET status='removed',public_key=NULL,recovery_hash=NULL,updated_at=? WHERE "
               "id=?",
               {time.now, user});
        db.run("UPDATE sl_requests SET state='removed',updated_at=? WHERE id=?", {time.now, id});
        return success("removed");
    }
    throw Error{"conflict"};
}

Json execute(const Database& db, const string& route, const string& body) {
    try {
        if (body.size() > 4096)
            throw Error{"invalid"};
        auto input = Json::parse(body);
        if (!input.is_object())
            throw Error{"invalid"};
        auto tx = db.begin(route != "status");
        auto response = route.empty() ? admin(*tx, input) : guest(*tx, route, input);
        tx->commit();
        return response;
    } catch (const Error& e) {
        return {{"error", e.code}};
    } catch (const Json::exception&) {
        return {{"error", "invalid"}};
    } catch (...) {
        return {{"error", "database"}};
    }
}
} // namespace rooms
