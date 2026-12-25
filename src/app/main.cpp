// SPDX-License-Identifier: GPL-3.0-or-later
#include "Portable.h"
#include "Preferences.h"
#include "Translations.h"
#include "mcp/McpServer.h"
#include "ui/MainWindow.h"
#include "ui/PlainText.h"
#include "ui/theme/Theme.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>
#include <QLocale>
#include <QMessageBox>
#include <QTimer>

#include <cstring>

namespace {

// Where the settings and libraries are found; the same for the window and the MCP server.
void setNames()
{
    QCoreApplication::setOrganizationName(QStringLiteral("Twisted Builds"));
    QCoreApplication::setApplicationName(QStringLiteral("Harness Designer"));
    QCoreApplication::setApplicationVersion(QStringLiteral(TBH_APP_VERSION));
}

// --mcp <folder>...: no window; an AI assistant on this computer started the program and
// talks to it over standard input and output (docs/MCP.md).
int runMcpServer(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    setNames();
    tbh::app::portable::apply(tbh::app::portable::detect(tbh::app::portable::programFolder()));
    // The assistant reads English whatever the user's language, as docs/MCP.md describes it, and
    // numbers with a decimal point.
    QLocale::setDefault(QLocale::c());
    tbh::app::installTranslators(app, QStringLiteral("en"));
    return tbh::mcp::runStdio(QCoreApplication::arguments().sliced(2));
}

} // namespace

int main(int argc, char *argv[])
{
    if (argc > 1 && std::strcmp(argv[1], "--mcp") == 0)
        return runMcpServer(argc, argv);
    QApplication app(argc, argv);
    setNames();
    tbh::app::installPlainText(app);
    QApplication::setApplicationDisplayName(QStringLiteral("Twisted Builds Harness Designer"));
    // Run from the USB stick (portable.ini or portable-data/ beside the program): before
    // anything reads the settings.
    const tbh::app::portable::Setup portableSetup = tbh::app::portable::detect(tbh::app::portable::programFolder());
    tbh::app::portable::apply(portableSetup);
#ifndef Q_OS_MACOS
    // macOS takes the Dock icon from the bundle's .icns instead.
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/twisted-harness-designer.png")));
#endif
    tbh::app::installTranslators(app, tbh::app::preferences::language());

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
