// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include <QString>

enum class Stage { Idle, Starting, Waiting, Online, Retry, Failed };
struct Status {
    Stage stage = Stage::Idle;
    QString text;
    bool active() const { return stage != Stage::Idle && stage != Stage::Failed; }
};
