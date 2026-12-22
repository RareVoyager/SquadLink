// SPDX-License-Identifier: LicenseRef-MITNC-1.0
#pragma once
#include <QLabel>
#include <QVBoxLayout>
#include <QPainter>

class Banner : public QWidget {
    QLabel* statusLabel = nullptr;
    QLabel* headlineLabel = nullptr;
    QLabel* subLabel = nullptr;

  public:
    Banner() {
        setFixedHeight(134);
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(21, 14, 14, 16);

        // 辅助 lambda：创建透明底色的横幅文字标签
        auto addLine = [&](const QString& text, int px, const QString& color, bool bold) {
            auto* label = new QLabel(text);
            label->setStyleSheet(
                QString("color:%1; font-size:%2px; font-weight:%3; background:transparent;")
                    .arg(color)
                    .arg(px)
                    .arg(bold ? "bold" : "normal"));
            layout->addWidget(label);
            return label;
        };

        statusLabel = addLine("●  尚未连接", 12, "#E2E2FF", false);
        headlineLabel = addLine("加入游戏网", 24, "white", true);
        subLabel = addLine("尚未配对", 13, "#CECFF2", false);
    }

    // 根据当前所在页面（房间页 / 配对页）更新横幅文案
    void setBannerText(const QString& status, const QString& headline, const QString& sub) {
        statusLabel->setText(status);
        headlineLabel->setText(headline);
        subLabel->setText(sub);
    }

  protected:
    // 重写 paintEvent，用 QPainter 绘制圆角渐变底色、虚线轨道与两只小幽灵
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);

        // 1. 深紫蓝色线性渐变圆角背景
        QLinearGradient grad(0, 0, width(), height() / 2);
        grad.setColorAt(0, QColor("#192040"));
        grad.setColorAt(1, QColor("#352D73"));
        p.setBrush(grad);
        p.drawRoundedRect(rect(), 18, 18);

        // 2. 将坐标原点平移到右侧插图区域
        p.translate(width() - 158, 8);

        // 半透明光晕圆背景
        p.setBrush(QColor("#20A19BFF"));
        p.drawEllipse(25, 7, 104, 104);

        // 倾斜 -29° 的虚线星环轨道
        p.save();
        p.translate(76, 56);
        p.rotate(-29);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor("#A19BFF"), 1.6, Qt::DashLine));
        p.drawEllipse(-67, -30, 134, 60);
        p.restore();

        // 3. 绘制两只小幽灵（左侧浅紫、右侧薄荷绿）
        for (int i = 0; i < 2; ++i) {
            p.save();
            p.translate(i ? 70 : 31, i ? 23 : 39);
            p.setBrush(QColor(i ? "#6FE4CA" : "#B8BCFF"));
            p.drawRoundedRect(0, 0, 43, 43, 21, 21); // 圆顶头部
            p.drawRect(0, 21, 43, 19);               // 躯干下半部分
            // 底部三个波浪锯齿裙摆
            for (int n = 0; n < 3; ++n) {
                int x = n * 14;
                p.drawPolygon(QPolygon({QPoint(x, 39), QPoint(x + 7, 46), QPoint(x + 14, 39)}));
            }
            // 两只圆角竖眼
            p.setBrush(QColor("#192440"));
            for (int n = 0; n < 2; ++n) {
                p.drawRoundedRect((i ? 11 : 18) + 11 * n, 16, 5, 11, 2, 2);
            }
            p.restore();
        }

        // 4. 两颗暖黄色点缀星点
        p.setBrush(QColor("#F7D477"));
        p.drawEllipse(12, 26, 9, 9);
        p.drawEllipse(120, 80, 7, 7);
    }
};
