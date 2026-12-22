// SPDX-License-Identifier: GPL-3.0-or-later
// "Run from the USB stick" mode (Phase 10 item 1).
#include "Autosave.h"
#include "LibraryStore.h"
#include "Portable.h"
#include "ui/MainWindow.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace tbh::app;

class TestPortable : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(u"tbh-tests"_s);
        QCoreApplication::setApplicationName(u"tst_portable"_s);
    }

    void cleanup()
    {
        portable::apply(portable::Setup{}); // back to normal after each test
        qunsetenv("APPIMAGE");
    }

    // Nothing beside the program: the usual per-user places, exactly as before.
    void normalModeUnchanged()
    {
        QTemporaryDir stick;
        const QString settingsBefore = QSettings().fileName();
        const portable::Setup setup = portable::detect(stick.path());
        QCOMPARE(setup.mode, portable::Mode::Normal);
        QVERIFY(setup.dataFolder.isEmpty());
        QVERIFY(!QFileInfo::exists(stick.filePath(u"portable-data"_s))); // nothing created
        portable::apply(setup);
        const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QCOMPARE(portable::dataLocation(), appData);
        QCOMPARE(libraryStore::userLibraryPath(), appData + u"/library.json"_s);
        QCOMPARE(Autosave::recoveryDirectory(), appData + u"/recovery"_s);
        QCOMPARE(QSettings().fileName(), settingsBefore);
        QVERIFY(portable::fallbackWarning(setup).isEmpty());
    }

    // A portable-data folder beside the program: everything goes in there.
    void portableDataFolder()
    {
        QTemporaryDir stick;
        QVERIFY(QDir(stick.path()).mkdir(u"portable-data"_s));
        const QString data = stick.filePath(u"portable-data"_s);
        const portable::Setup setup = portable::detect(stick.path());
        QCOMPARE(setup.mode, portable::Mode::Portable);
        QCOMPARE(QDir(setup.dataFolder).canonicalPath(), QDir(data).canonicalPath());
        const QString settingsBefore = QSettings().fileName();
        const QString iniBefore = QSettings(QSettings::IniFormat, QSettings::UserScope, u"tbh-tests"_s, u"tst_portable"_s).fileName(); // explicit INI files too
        portable::apply(setup);
        QCOMPARE(portable::current().mode, portable::Mode::Portable);
        QVERIFY(portable::dataLocation().startsWith(setup.dataFolder));
        QCOMPARE(libraryStore::userLibraryPath(), setup.dataFolder + u"/library.json"_s);
        QCOMPARE(libraryStore::assemblyFolder(QString()), setup.dataFolder + u"/assemblies"_s);
        QCOMPARE(Autosave::recoveryDirectory(), setup.dataFolder + u"/recovery"_s);
        // Settings: an INI file on the stick, written there.
        QVERIFY2(QSettings().fileName().startsWith(setup.dataFolder + u"/settings/"_s),
                 qPrintable(QSettings().fileName()));
        QCOMPARE(QSettings().format(), QSettings::IniFormat);
        {
            QSettings settings;
            settings.setValue(u"preferences/companyName"_s, u"Shop B"_s);
        }
        QVERIFY(QFileInfo::exists(QSettings().fileName()));
        QCOMPARE(QSettings().value(u"preferences/companyName"_s).toString(), u"Shop B"_s);
        // Back to normal: the usual settings file again, without the stick's value.
        portable::apply(portable::Setup{});
        QCOMPARE(QSettings().fileName(), settingsBefore);
        QVERIFY(!QSettings().contains(u"preferences/companyName"_s));
        QCOMPARE(QSettings(QSettings::IniFormat, QSettings::UserScope, u"tbh-tests"_s, u"tst_portable"_s).fileName(), iniBefore);
        QVERIFY(portable::aboutText().contains(QDir::toNativeSeparators(
            QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))));
    }

    // portable.ini alone (what the Windows zip ships): the folder is made on first start.
    void portableIniMakesTheFolder()
    {
        QTemporaryDir stick;
        QFile ini(stick.filePath(u"portable.ini"_s));
        QVERIFY(ini.open(QIODevice::WriteOnly));
        ini.close();
        const portable::Setup setup = portable::detect(stick.path());
        QCOMPARE(setup.mode, portable::Mode::Portable);
        QVERIFY(QFileInfo(stick.filePath(u"portable-data"_s)).isDir());
        portable::apply(setup);
        // Help > About says so and names the folder.
        const QString about = portable::aboutText();
        QVERIFY2(about.contains(u"Portable"_s), qPrintable(about));
        QVERIFY2(about.contains(QDir::toNativeSeparators(setup.dataFolder).toHtmlEscaped()), qPrintable(about));
        QVERIFY(MainWindow::aboutText().contains(about)); // in the About box
        QVERIFY(MainWindow::aboutText().contains(u"no network connections"_s));
        if (const QString out = qEnvironmentVariable("TBH_SCREENSHOT_DIR"); !out.isEmpty()) {
            QMessageBox box(QMessageBox::NoIcon, u"About Twisted Builds Harness Designer"_s, MainWindow::aboutText());
            box.show();
            QVERIFY(QTest::qWaitForWindowExposed(&box));
            box.grab().save(out + u"/about-portable.png"_s);
        }
        // No probe file left behind.
        QCOMPARE(QDir(setup.dataFolder).entryList(QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot), QStringList());
    }

    // A read-only stick: the usual places, and one plain warning naming the folder.
    void readOnlyFallsBack()
    {
        QTemporaryDir stick;
        QVERIFY(QDir(stick.path()).mkdir(u"portable-data"_s));
        const QString data = stick.filePath(u"portable-data"_s);
        QFile::setPermissions(data, QFile::ReadOwner | QFile::ExeOwner);
        {
            QFile probe(data + u"/probe"_s);
            if (probe.open(QIODevice::WriteOnly)) { // e.g. running as root
                probe.remove();
                QFile::setPermissions(data, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
                QSKIP("Cannot make a read-only folder here");
            }
        }
        const portable::Setup setup = portable::detect(stick.path());
        QFile::setPermissions(data, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QCOMPARE(setup.mode, portable::Mode::ReadOnlyFallback);
        const QString settingsBefore = QSettings().fileName();
        portable::apply(setup);
        QCOMPARE(portable::dataLocation(), QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
        QCOMPARE(QSettings().fileName(), settingsBefore);
        const QString warning = portable::fallbackWarning(setup);
        QVERIFY2(warning.contains(QDir::toNativeSeparators(setup.dataFolder)), qPrintable(warning));
        QVERIFY2(warning.contains(u"cannot"_s), qPrintable(warning));
        QVERIFY(portable::aboutText().contains(u"read-only"_s));
        // Read-only stick with only portable.ini: no folder can be made, same fallback.
        QTemporaryDir stick2;
        QFile ini(stick2.filePath(u"portable.ini"_s));
        QVERIFY(ini.open(QIODevice::WriteOnly));
        ini.close();
        QFile::setPermissions(stick2.path(), QFile::ReadOwner | QFile::ExeOwner);
        const portable::Setup setup2 = portable::detect(stick2.path());
        QFile::setPermissions(stick2.path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QCOMPARE(setup2.mode, portable::Mode::ReadOnlyFallback);
    }

    // AppImage: the folder of the .AppImage file, not the mounted image's.
    void programFolderOfAnAppImage()
    {
        QCOMPARE(portable::programFolder(), QCoreApplication::applicationDirPath());
        qputenv("APPIMAGE", "/media/stick/Harness/TwistedHarnessDesigner-0.1.3-x86_64.AppImage");
        QCOMPARE(portable::programFolder(), u"/media/stick/Harness"_s);
    }
};

QTEST_MAIN(TestPortable)
#include "tst_portable.moc"
