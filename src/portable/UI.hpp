// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include "Process.hpp"
#include <iostream>
#include <termios.h>

namespace squad::desktop {
struct Cancel {};
struct UI {
    void note(const std::string& text) const { std::cerr << text << '\n'; }
    std::string input(const std::string& label, bool secret = false) const {
        std::cerr << label << "\n> ";
        termios old{};
        bool hide = secret && tcgetattr(STDIN_FILENO, &old) == 0;
        if (hide) {
            auto t = old;
            t.c_lflag &= ~ECHO;
            if (tcsetattr(STDIN_FILENO, TCSANOW, &t)) throw std::runtime_error("无法隐藏密码输入。");
        }
        std::string value;
        const bool ok = bool(std::getline(std::cin, value));
        if (hide) {
            tcsetattr(STDIN_FILENO, TCSANOW, &old);
            std::cerr << '\n';
        }
        if (!ok) throw Cancel{};
        return value;
    }
    bool confirm(const std::string& text) const { return input(text + "\n确认请输入 yes") == "yes"; }
};
} // namespace squad::desktop
