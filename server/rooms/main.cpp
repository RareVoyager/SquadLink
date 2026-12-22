// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#include <httplib.h>
#include "Service.h"
#include "../Plan.hpp"
#include <sodium.h>
#include <iostream>
#ifndef _WIN32
#include <sys/stat.h>
#endif

int main(int argc, char** argv) {
    if (argc != 1 && !(argc == 2 && std::string(argv[1]) == "--admin"))
        return 2;
#ifndef _WIN32
    // Also protect standalone SQLite files and rollback journals outside systemd.
    ::umask(0077);
#endif
    if (sodium_init() < 0)
        return 1;
    std::unique_ptr<rooms::Database> db;
    try {
        db = rooms::openDatabase();
    } catch (const rooms::Error& e) {
        std::cerr << "Room storage initialization failed (" << e.code
                  << "). Check SL_DB_DRIVER, path and schema.\n";
        if (argc == 2)
            std::cout << nlohmann::json{{"error", e.code}}.dump() << '\n';
        return 1;
    } catch (...) {
        std::cerr << "Room storage unavailable.\n";
        return 1;
    }
    if (argc == 2) {
        std::string input;
        char c;
        while (input.size() <= 4096 && std::cin.get(c))
            input += c;
        std::cout << rooms::execute(*db, "", input).dump() << '\n';
        return 0;
    }
    httplib::Server server;
    server.new_task_queue = [] { return new httplib::ThreadPool(4); };
    server.set_payload_max_length(4096);
    server.set_read_timeout(5, 0);
    server.set_write_timeout(5, 0);
    for (const std::string op : {"join", "status", "cancel"}) {
        server.Post("/v1/" + op, [op, &db](const httplib::Request& req, httplib::Response& res) {
            if (!req.get_header_value("Content-Type").starts_with("application/json")) {
                res.status = 415;
                return;
            }
            auto result = rooms::execute(*db, op, req.body);
            if (result.contains("error"))
                res.status = result["error"] == "database" ? 503 : 400;
            res.set_header("Cache-Control", "no-store");
            res.set_content(result.dump(), "application/json");
        });
    }
    auto port = std::getenv("SL_HTTP_PORT");
    auto parsed = squad::decimal(port ? port : "8787", 65535);
    return parsed && *parsed && server.listen("127.0.0.1", int(*parsed)) ? 0 : 1;
}
