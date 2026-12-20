// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "Model.h"
#include <QWidget>
#include <memory>

bool editHost(Profile&, QWidget*);
std::unique_ptr<QWidget> createWindow(Profile&, bool resume = false, bool relay = false);
QByteArray resumeId(const Profile&);
