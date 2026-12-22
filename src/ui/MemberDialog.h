// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include "MemberNetwork.h"
#include <QDialog>
#include <QThreadPool>
#include <QTimer>
class QLabel;
class QPushButton;

class MemberDialog final : public QDialog {
  public:
    MemberDialog(int self, bool online, QWidget* parent = nullptr, MemberNetwork = {});
    ~MemberDialog() override;
    void setOnline(bool online);

  private:
    struct Row {
        int slot{};
        bool measuring = false;
        QLabel *role{}, *ip{}, *age{}, *delay{};
        QPushButton *copy{}, *ping{};
    };
    std::array<Row, 8> rows{};
    int self;
    bool online = false, loading = false;
    unsigned generation = 0;
    MemberNetwork net;
    QLabel *count, *hint;
    QPushButton* refresh;
    QTimer timer;
    QThreadPool pool;
    void request();
    void render(const std::optional<squad::roster::Ages>& ages);
    void ping(size_t index);
};
