// SPDX-License-Identifier: GPL-3.0-or-later
#include "Portable.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

namespace tbh::app::portable {

namespace {

constexpr auto kIniName = "portable.ini";
constexpr auto kDataName = "portable-data";

Setup &currentSetup()
{
    static Setup setup;
    return setup;
}

// Where QSettings keeps INI files when nothing changed it (there is no getter for it), taken
// the first time apply() runs, so Normal can put it back exactly.
QString usualIniFolder()
{
    static const QString folder = [] {
        const QString probe =
            QSettings(QSettings::IniFormat, QSettings::UserScope, u"tbh-probe-org"_s, u"tbh-probe-app"_s).fileName();
        return QFileInfo(QFileInfo(probe).absolutePath()).absolutePath(); // minus "<org>/<app>.ini"
    }();
    return folder;
}

const QSettings::Format usualFormat = QSettings::defaultFormat();

} // namespace

bool canWriteIn(const QString &folder)
{
    QFile probe(QDir(folder).filePath(u".tbh-write-test"_s));
    if (!probe.open(QIODevice::WriteOnly) || probe.write("x", 1) != 1)
        return false;
    probe.close();
    probe.remove();
    return true;
}

QString programFolder()
{
#ifdef Q_OS_LINUX
    // An AppImage runs from a temporary mount: look beside the .AppImage file itself.
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    if (!appImage.isEmpty())
        return QFileInfo(appImage).absolutePath();
#endif
#ifdef Q_OS_WIN
    // The zip has portable.ini at its top, the program in bin\.
    return portableFolderFor(QCoreApplication::applicationDirPath());
#else
    return QCoreApplication::applicationDirPath();
#endif
}

QString portableFolderFor(const QString &exeFolder)
{
    auto hasMarker = [](const QDir &dir) {
        return QFileInfo(dir.filePath(QLatin1StringView(kDataName))).isDir()
               || QFileInfo::exists(dir.filePath(QLatin1StringView(kIniName)));
    };
    const QDir own(exeFolder);
    if (hasMarker(own))
        return exeFolder;
    if (own.dirName().compare(u"bin"_s, Qt::CaseInsensitive) == 0) {
        QDir parent = own;
        if (parent.cdUp() && hasMarker(parent))
            return QDir::cleanPath(parent.absolutePath());
    }
    return exeFolder;
}

Setup detect(const QString &folder, const WriteCheck &canWrite)
{
    const QDir dir(folder);
    const QString data = QDir::cleanPath(dir.absoluteFilePath(QLatin1StringView(kDataName)));
    const bool hasData = QFileInfo(data).isDir();
    if (!hasData && !QFileInfo::exists(dir.filePath(QLatin1StringView(kIniName))))
        return {};
    Setup setup;
    setup.dataFolder = data;
    const bool writable = (hasData || QDir().mkpath(data)) && (canWrite ? canWrite(data) : canWriteIn(data));
    setup.mode = writable ? Mode::Portable : Mode::ReadOnlyFallback;
    return setup;
}

void apply(const Setup &setup)
{
    const QString usual = usualIniFolder(); // before the first change
    currentSetup() = setup;
    if (setup.mode == Mode::Portable) {
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, setup.dataFolder + u"/settings"_s);
    } else {
        QSettings::setDefaultFormat(usualFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, usual);
    }
}

const Setup &current()
{
    return currentSetup();
}

QString dataLocation()
{
    if (currentSetup().mode == Mode::Portable)
        return currentSetup().dataFolder;
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
}

QString fallbackWarning(const Setup &setup)
{
    if (setup.mode != Mode::ReadOnlyFallback)
        return QString();
    return QCoreApplication::translate(
               "Portable", "This copy of the program is set up to keep its settings and parts library in %1, "
                           "but it cannot write there (the drive may be read-only or locked).\n\n"
                           "Your settings, parts library and recovery files are kept on this computer "
                           "instead, as for an installed copy.")
        .arg(QDir::toNativeSeparators(setup.dataFolder));
}

QString aboutText()
{
    const Setup &setup = currentSetup();
    const QString data = QDir::toNativeSeparators(dataLocation()).toHtmlEscaped();
    switch (setup.mode) {
    case Mode::Portable:
        return QCoreApplication::translate("Portable",
                                           "<p><b>Portable mode:</b> settings, parts library, assemblies and "
                                           "recovery files are kept beside the program, in %1.</p>")
            .arg(data);
    case Mode::ReadOnlyFallback:
        return QCoreApplication::translate("Portable",
                                           "<p><b>Portable mode is off:</b> %1 is read-only. Settings, parts "
                                           "library, assemblies and recovery files are kept in %2.</p>")
            .arg(QDir::toNativeSeparators(setup.dataFolder).toHtmlEscaped(), data);
    case Mode::Normal:
        break;
    }
    return QCoreApplication::translate("Portable",
                                       "<p>Parts library, assemblies and recovery files are kept in %1.</p>")
        .arg(data);
}

} // namespace tbh::app::portable
