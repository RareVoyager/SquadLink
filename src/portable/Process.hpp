// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include <cerrno>
#include <chrono>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <string>
#include <string_view>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>
#include <stdexcept>
#ifdef __APPLE__
#include <crt_externs.h>
#else
extern char** environ;
#endif

namespace squad::desktop {
using Args = std::vector<std::string>;
inline void closeFd(int& fd) {
    if (fd >= 0) close(fd);
    fd = -1;
}
inline void sendAll(int fd, std::string_view message) {
    while (!message.empty()) {
        const ssize_t n = write(fd, message.data(), message.size());
        if (n < 0 && errno == EINTR) continue;
        if (n < 1) throw std::runtime_error("无法向系统组件写入数据。");
        message.remove_prefix(static_cast<size_t>(n));
    }
}

struct Process {
    int input = -1, output = -1;
    pid_t pid = -1;
    Process(const Process&) = delete;
    Process& operator=(const Process&) = delete;
    explicit Process(const Args& args, bool capture = true) {
        if (args.empty() || !args[0].starts_with('/')) throw std::runtime_error("系统工具路径不正确。");
        std::vector<char*> argv;
        for (const auto& arg : args)
            argv.push_back(const_cast<char*>(arg.c_str()));
        argv.push_back(nullptr);
        int in[2] = {-1, -1}, out[2] = {-1, -1};
        posix_spawn_file_actions_t actions;
        int err = posix_spawn_file_actions_init(&actions);
        if (err) throw std::runtime_error("系统资源不足。");
        if (pipe(in) != 0 || pipe(out) != 0) err = errno;
        for (int fd : {in[0], in[1], out[0], out[1]})
            if (!err && (fd < 3 || fcntl(fd, F_SETFD, FD_CLOEXEC) < 0)) err = EBADF;
        if (!err) err = posix_spawn_file_actions_adddup2(&actions, in[0], STDIN_FILENO);
        if (!err)
            err = capture
                      ? posix_spawn_file_actions_adddup2(&actions, out[1], STDOUT_FILENO)
                      : posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
        if (!err) err = posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
#ifdef __APPLE__
        auto env = *_NSGetEnviron();
#else
        auto env = environ;
#endif
        if (!err) err = posix_spawn(&pid, argv.front(), &actions, nullptr, argv.data(), env);
        posix_spawn_file_actions_destroy(&actions);
        closeFd(in[0]);
        closeFd(out[1]);
        if (err) {
            closeFd(in[1]);
            closeFd(out[0]);
            throw std::runtime_error("无法启动 " + args[0] + "，请检查依赖是否安装。");
        }
        input = in[1];
        output = out[0];
    }
    ~Process() {
        closeFd(input);
        closeFd(output);
        if (pid > 0) {
            for (int i = 0; i < 250; ++i) {
                int status = 0;
                if (waitpid(pid, &status, WNOHANG) == pid) return;
                usleep(20000);
            }
            kill(pid, SIGTERM);
            for (int i = 0; i < 100; ++i) {
                int status = 0;
                if (waitpid(pid, &status, WNOHANG) == pid) return;
                usleep(20000);
            }
            kill(pid, SIGKILL);
            while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
            }
        }
    }
    std::string readText(int timeoutMs, bool oneLine = false) {
        using namespace std::chrono;
        const auto end = steady_clock::now() + milliseconds(timeoutMs);
        std::string result;
        while (true) {
            pollfd watch{output, POLLIN, 0};
            auto ms = duration_cast<milliseconds>(end - steady_clock::now()).count();
            int n = poll(&watch, 1, timeoutMs < 0 ? -1 : static_cast<int>(ms < 0 ? 0 : ms));
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) throw std::runtime_error("系统操作超时。");
            char chunk[2048];
            const ssize_t count = read(output, chunk, sizeof chunk);
            if (count < 0 && errno == EINTR) continue;
            if (count < 0 || result.size() > 65536) throw std::runtime_error("系统返回的数据无效。");
            if (!count) break;
            result.append(chunk, static_cast<size_t>(count));
            if (oneLine && result.find('\n') != std::string::npos) break;
        }
        return result;
    }
};
struct Result {
    int status;
    std::string text;
};
inline Result run(const Args& args, std::string_view input = {}, int timeoutMs = 5000,
                  bool capture = true) {
    Process p(args, capture);
    sendAll(p.input, input);
    closeFd(p.input);
    std::string text = p.readText(timeoutMs);
    int status = 0;
    while (waitpid(p.pid, &status, 0) < 0)
        if (errno != EINTR) throw std::runtime_error("读取系统状态失败。");
    p.pid = -1;
    return {WIFEXITED(status) ? WEXITSTATUS(status) : -1, std::move(text)};
}
} // namespace squad::desktop
