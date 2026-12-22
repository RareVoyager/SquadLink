// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include "Model.h"
#include "HostSync.h"
#include "WindowLink.h"
#include <QWidget>
#include <memory>

bool editHost(Profile&, QWidget*, RosterTransport = sendRoster);
std::unique_ptr<QWidget> createWindow(Profile&, LinkOptions = {});
QByteArray resumeId(const Profile&);
