// Copyright (c) 2026 Dennis Lang
// llimgshrink [file or folder]
#include "ui/MainWindow.h"

#include <QApplication>
#include <QImageReader>

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("LanDenLabs"));
    QApplication::setApplicationName(QStringLiteral("llimgshrink"));
    QApplication::setApplicationVersion(QStringLiteral(APP_VERSION));
    QImageReader::setAllocationLimit(2048);     // MB; the default rejects very large photos

    MainWindow window;
    window.show();
    if (app.arguments().size() > 1)
        window.openPath(app.arguments().at(1));
    return app.exec();
}
