#include "MainWindow.h"

#include <QApplication>
#include <QColor>
#include <QIcon>
#include <QPalette>
#include <QStyleFactory>

namespace {
void applyLightThemePalette(QApplication &app) {
    if (QStyle *fusion = QStyleFactory::create(QStringLiteral("Fusion"))) {
        app.setStyle(fusion);
    }

    QPalette palette;
    palette.setColor(QPalette::Window, QColor(0xf7, 0xf6, 0xf2));
    palette.setColor(QPalette::WindowText, QColor(0x18, 0x18, 0x1b));
    palette.setColor(QPalette::Base, QColor(0xff, 0xff, 0xff));
    palette.setColor(QPalette::AlternateBase, QColor(0xfa, 0xf9, 0xf6));
    palette.setColor(QPalette::ToolTipBase, QColor(0xff, 0xff, 0xff));
    palette.setColor(QPalette::ToolTipText, QColor(0x18, 0x18, 0x1b));
    palette.setColor(QPalette::Text, QColor(0x18, 0x18, 0x1b));
    palette.setColor(QPalette::Button, QColor(0xf3, 0xf2, 0xee));
    palette.setColor(QPalette::ButtonText, QColor(0x18, 0x18, 0x1b));
    palette.setColor(QPalette::BrightText, QColor(0xff, 0xff, 0xff));
    palette.setColor(QPalette::Highlight, QColor(0x7c, 0x5c, 0xff));
    palette.setColor(QPalette::HighlightedText, QColor(0xff, 0xff, 0xff));
    app.setPalette(palette);
}
} // namespace

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("SmartHomeGui"));
    app.setOrganizationName(QStringLiteral("SmartHome"));
    app.setWindowIcon(QIcon(QStringLiteral(":/icons/smarthome-gui.png")));
    app.setDesktopFileName(QStringLiteral("smarthome-gui"));
    applyLightThemePalette(app);

    MainWindow window;
    window.show();

    return app.exec();
}
