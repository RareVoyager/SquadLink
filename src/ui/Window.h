// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "Model.h"
#include "HostSync.h"
#include <QWidget>
#include <memory>

bool editHost(Profile&, QWidget*, RosterTransport = sendRoster);
std::unique_ptr<QWidget> createWindow(Profile&, bool resume = false, bool relay = false);
QByteArray resumeId(const Profile&);
