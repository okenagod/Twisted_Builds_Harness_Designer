// SPDX-License-Identifier: GPL-3.0-or-later
#include "Portable.h"
#include "Translations.h"
#include "ui/MainWindow.h"
#include "ui/theme/Theme.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>
#include <QMessageBox>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("Twisted Builds"));
    QApplication::setApplicationName(QStringLiteral("Harness Designer"));
    QApplication::setApplicationDisplayName(QStringLiteral("Twisted Builds Harness Designer"));
    QApplication::setApplicationVersion(QStringLiteral(TBH_APP_VERSION));
    // Run from the USB stick (portable.ini or portable-data/ beside the program): before
    // anything reads the settings.
    const tbh::app::portable::Setup portableSetup = tbh::app::portable::detect(tbh::app::portable::programFolder());
    tbh::app::portable::apply(portableSetup);
#ifndef Q_OS_MACOS
    // macOS takes the Dock icon from the bundle's .icns instead.
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/twisted-harness-designer.png")));
#endif
    tbh::app::installTranslators(app);

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("file"),
                                 QApplication::translate("main", "Harness file to open."));
    parser.process(app);

    tbh::app::Theme theme;
    tbh::app::MainWindow window(&theme);
    window.show();
    if (const QString warning = tbh::app::portable::fallbackWarning(portableSetup); !warning.isEmpty()) {
        QTimer::singleShot(0, &window, [&window, warning] {
            QMessageBox::warning(&window, QApplication::translate("main", "Portable Mode Is Off"), warning);
        });
    }
    if (!parser.positionalArguments().isEmpty())
        window.openFile(parser.positionalArguments().constFirst());
    return app.exec();
}
