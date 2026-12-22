// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include <QString>

inline QString squadStyle() {
    return QString::fromUtf8(R"(
        QWidget {font-family:"Microsoft YaHei UI","PingFang SC","Noto Sans CJK SC","WenQuanYi Zen Hei",sans-serif;font-size:14px;color:#202745;}
        QWidget#main, QDialog#owner, QDialog#unlock {background:#F4F5FB;}
        QFrame#card {background:white;border-radius:16px;}
        QLabel#heading {font-weight:700;font-size:17px;}
        QLabel#muted, QLabel#note {font-size:13px;color:#596487;}
        QCheckBox {color:#493CBC;font-weight:600;}
        QPushButton {border:none; border-radius:10px; min-height:38px; background:#EAE7FB;
                     color:#463AB4; font-weight:600; padding:0 12px;}
        QPushButton#teams, QPushButton#edit, QPushButton#host {background:transparent; padding:0 7px;}
        QPushButton:hover, QPushButton#teams:hover, QPushButton#edit:hover, QPushButton#host:hover {background:#E1DCFD;}
        QPushButton:pressed {background:#D4CCFA;}
        QPushButton:checked, QPushButton#go, QPushButton#save {background:#5746D7;color:white;}
        QPushButton:checked:hover, QPushButton#go:hover, QPushButton#save:hover {background:#4B3BC4;}
        QPushButton#go, QPushButton#save {min-height:46px;font-size:16px;}
        QPushButton:disabled, QPushButton#go:disabled, QCheckBox:disabled {color:#8D92A8;}
        QLineEdit, QSpinBox {padding:9px 10px;background:#F9FAFF;border:1px solid #DADFF0;
                             border-radius:8px;selection-background-color:#5746D7;}
        QLineEdit:focus, QSpinBox:focus {border-color:#5746D7;background:white;}
        QDialog#owner QLineEdit, QDialog#owner QSpinBox {padding:7px;font-size:13px;background:white;}
        QDialog#owner QPushButton {min-height:34px;font-size:13px;}
    )");
}
