// SPDX-License-Identifier: GPL-3.0-or-later
// #7 step 2: Preferences > Parts libraries (the list of library folders and which one gets
// the edits), the main window reading them all, saving only to the writable one, and
// File > Reload Parts Libraries.
#include "Autosave.h"
#include "Document.h"
#include "LibraryStore.h"
#include "Preferences.h"
#include "Translations.h"
#include "io/HarnessJson.h"
#include "model/HarnessModel.h"
#include "SelectionModel.h"
#include "io/TbhFile.h"
#include "ui/AssemblyDialogs.h"
#include "ui/LibraryDialog.h"
#include "ui/LibraryFoldersBox.h"
#include "ui/LibraryPartsPages.h"
#include "ui/MainWindow.h"
#include "ui/PreferencesDialog.h"
#include "ui/theme/Theme.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHeaderView>
#include <QLineEdit>
#include <QListWidget>
#include <QMap>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

using namespace tbh;
using namespace tbh::app;
using namespace Qt::StringLiterals;

namespace {

QAction *actionNamed(QWidget *root, const QString &text)
{
    for (QAction *action : root->findChildren<QAction *>()) {
        if (action->text() == text)
            return action;
    }
    return nullptr;
}

QPushButton *button(QWidget *root, const QString &text)
{
    for (QPushButton *b : root->findChildren<QPushButton *>()) {
        if (b->text() == text)
            return b;
    }
    return nullptr;
}

Library wireLibrary(const QStringList &idEqualsName)
{
    Library library;
    for (const QString &entry : idEqualsName)
        library.wireTypes.push_back(WireType{entry.section(u'=', 0, 0), entry.section(u'=', 1), {}, false, {}});
    return library;
}

QStringList wireTypes(const Library &library)
{
    QStringList names;
    for (const WireType &t : library.wireTypes)
        names << t.id + u'=' + t.name;
    return names;
}

QByteArray readAll(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

void writeLibrary(const QString &folder, const Library &library)
{
    QVERIFY(QDir().mkpath(folder));
    QFile file(folder + u"/library.json"_s);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(io::serializeLibrary(library));
}

// Accepts the next modal dialog (Parts Library) as soon as it is up.
void acceptNextDialog()
{
    QTimer::singleShot(0, [] {
        if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget()))
            dialog->accept();
    });
}

} // namespace

class TestLibraryFolders : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(u"tbh-tests"_s);
        QCoreApplication::setApplicationName(u"tst_libraryfolders"_s);
        installTranslators(*qApp, u"en"_s); // plural forms ("1 wire"), as in the program
    }

    void init()
    {
        QSettings().clear();
        QDir(Autosave::recoveryDirectory()).removeRecursively();
        QFile::remove(libraryStore::userLibraryPath());
        // Every seed entry already offered: the personal library loads exactly as saved.
        QSettings().setValue(u"library/seedEntriesOffered"_s, libraryStore::seedEntryKeys(libraryStore::defaultLibrary()));
    }

    void cleanup()
    {
        QSettings().clear();
        QFile::remove(libraryStore::userLibraryPath());
    }

    // The list: personal library first and fixed, folders added once, moved within the
    // folders only, removed (a removed writable folder hands the edits back to personal),
    // and saved to the settings only on OK, reporting whether anything changed.
    void listInPreferences()
    {
        QTemporaryDir dir;
        const QString a = dir.filePath(u"a"_s), b = dir.filePath(u"b"_s), c = dir.filePath(u"c"_s);
        libraryStore::setLibraryFolders({a});
        PreferencesDialog dialog;
        auto *box = dialog.findChild<LibraryFoldersBox *>();
        QVERIFY(box);
        auto *list = box->findChild<QListWidget *>();
        auto *writable = box->findChild<QComboBox *>();
        QCOMPARE(list->count(), 2);
        QVERIFY(list->item(0)->text().startsWith(u"My library"_s));
        QCOMPARE(box->folders(), QStringList{a});
        QCOMPARE(box->writableFolder(), QString());

        box->addFolder(b);
        box->addFolder(c + u"/"_s);
        box->addFolder(a); // already listed
        QCOMPARE(box->folders(), (QStringList{a, b, c}));
        QCOMPARE(writable->count(), 4); // personal + 3 folders
        QPushButton *remove = button(box, u"Re&move"_s), *up = button(box, u"Mo&ve Up"_s),
                    *down = button(box, u"Move Dow&n"_s);
        QVERIFY(remove && up && down);

        // The personal library can't be removed or moved, and nothing moves above it.
        list->setCurrentRow(0);
        QVERIFY(!remove->isEnabled() && !up->isEnabled() && !down->isEnabled());
        list->setCurrentRow(1);
        QVERIFY(!up->isEnabled() && down->isEnabled());
        down->click();
        QCOMPARE(box->folders(), (QStringList{b, a, c}));
        up->click();
        QCOMPARE(box->folders(), (QStringList{a, b, c}));
        list->setCurrentRow(3);
        QVERIFY(!down->isEnabled());

        // Edits to b; b removed: back to the personal library.
        writable->setCurrentIndex(writable->findData(b));
        QCOMPARE(box->writableFolder(), b);
        list->setCurrentRow(2);
        remove->click();
        QCOMPARE(box->folders(), (QStringList{a, c}));
        QCOMPARE(box->writableFolder(), QString());
        writable->setCurrentIndex(writable->findData(c));

        // Nothing saved before OK.
        QCOMPARE(libraryStore::libraryFolders(), QStringList{a});
        dialog.accept();
        QVERIFY(dialog.librariesChanged());
        QCOMPARE(libraryStore::libraryFolders(), (QStringList{a, c}));
        QCOMPARE(libraryStore::writableLibraryFolder(), c);

        // Shown again as saved; OK without changes: nothing to read again.
        PreferencesDialog again;
        auto *againBox = again.findChild<LibraryFoldersBox *>();
        QCOMPARE(againBox->folders(), (QStringList{a, c}));
        QCOMPARE(againBox->writableFolder(), c);
        again.accept();
        QVERIFY(!again.librariesChanged());
    }

    // The main window uses every library merged; Reload Parts Libraries picks up a change
    // made outside the app (a teammate, a git pull); Parts Library edits are saved to the
    // writable library only, and a read-only folder is never written.
    void mainWindowReadsAndReloads()
    {
        QTemporaryDir dir;
        const QString team = dir.filePath(u"team"_s);
        QVERIFY(libraryStore::saveUserLibrary(wireLibrary({u"gxl=GXL mine"_s}), nullptr));
        writeLibrary(team, wireLibrary({u"gxl=GXL team"_s, u"txl=TXL team"_s}));
        libraryStore::setLibraryFolders({team});

        Theme theme;
        MainWindow window(&theme);
        auto *document = window.findChild<Document *>();
        QVERIFY(document);
        auto library = [&] { return wireTypes(document->model()->library()); };
        QCOMPARE(library(), (QStringList{u"gxl=GXL mine"_s, u"txl=TXL team"_s}));

        // A teammate adds SXL to the shared file; Reload reads it.
        writeLibrary(team, wireLibrary({u"gxl=GXL team"_s, u"txl=TXL team"_s, u"sxl=SXL team"_s}));
        const QByteArray teamChanged = readAll(team + u"/library.json"_s);
        QAction *reload = actionNamed(&window, u"Reload Parts Li&braries"_s);
        QVERIFY(reload);
        reload->trigger();
        QCOMPARE(library(), (QStringList{u"gxl=GXL mine"_s, u"txl=TXL team"_s, u"sxl=SXL team"_s}));

        // Edit > Parts Library, OK: the personal library is saved; the team folder isn't touched.
        QAction *edit = actionNamed(&window, u"Parts &Library..."_s);
        QVERIFY(edit);
        acceptNextDialog();
        edit->trigger();
        QCOMPARE(wireTypes(*io::deserializeLibrary(readAll(libraryStore::userLibraryPath()), nullptr)),
                 QStringList{u"gxl=GXL mine"_s}); // only its own entries, not the merged ones
        QCOMPARE(readAll(team + u"/library.json"_s), teamChanged);
        QCOMPARE(QDir(team).entryList(QDir::Files | QDir::NoDotAndDotDot), QStringList{u"library.json"_s});
    }

    // With a shared folder as the writable one, the edits go there, as the folder's own
    // entries (not the personal library's, nor other folders'); the personal file and the
    // other folder stay as they were.
    void editsGoToTheWritableFolder()
    {
        QTemporaryDir dir;
        const QString team = dir.filePath(u"team"_s), vendor = dir.filePath(u"vendor"_s);
        QVERIFY(libraryStore::saveUserLibrary(wireLibrary({u"gxl=GXL mine"_s}), nullptr));
        writeLibrary(team, wireLibrary({u"txl=TXL team"_s}));
        writeLibrary(vendor, wireLibrary({u"sxl=SXL vendor"_s}));
        libraryStore::setLibraryFolders({vendor, team});
        libraryStore::setWritableLibraryFolder(team);
        const QByteArray personalBefore = readAll(libraryStore::userLibraryPath());
        const QByteArray vendorBefore = readAll(vendor + u"/library.json"_s);
        QFile::remove(team + u"/library.json"_s); // a new team folder: created on the first save

        Theme theme;
        MainWindow window(&theme);
        auto *document = window.findChild<Document *>();
        QCOMPARE(wireTypes(document->model()->library()), (QStringList{u"gxl=GXL mine"_s, u"sxl=SXL vendor"_s}));
        acceptNextDialog();
        actionNamed(&window, u"Parts &Library..."_s)->trigger();
        QVERIFY(QFile::exists(team + u"/library.json"_s));
        QCOMPARE(wireTypes(*io::deserializeLibrary(readAll(team + u"/library.json"_s), nullptr)), QStringList{});
        QCOMPARE(readAll(libraryStore::userLibraryPath()), personalBefore);
        QCOMPARE(readAll(vendor + u"/library.json"_s), vendorBefore);
    }

    // A teammate saves the shared library after this program read it: OK in the Parts Library
    // keeps their parts and adds this edit (here: GXL renamed), instead of writing over them.
    void teammatesChangesAreKept()
    {
        QTemporaryDir dir;
        const QString team = dir.filePath(u"team"_s);
        writeLibrary(team, wireLibrary({u"gxl=GXL"_s, u"txl=TXL"_s, u"old=Old"_s}));
        libraryStore::setLibraryFolders({team});
        libraryStore::setWritableLibraryFolder(team);
        Theme theme;
        MainWindow window(&theme);
        // Theirs: TXL renamed, Old deleted, SXL added.
        writeLibrary(team, wireLibrary({u"gxl=GXL"_s, u"txl=TXL theirs"_s, u"sxl=SXL"_s}));
        QTimer::singleShot(0, [] {
            auto *dialog = qobject_cast<LibraryDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QLineEdit *name = nullptr;
            for (QLineEdit *edit : dialog->findChildren<QLineEdit *>())
                if (edit->text() == u"GXL"_s)
                    name = edit;
            if (name) {
                name->selectAll();
                QTest::keyClicks(name, u"GXL mine"_s);
            }
            dialog->accept();
        });
        actionNamed(&window, u"Parts &Library..."_s)->trigger();
        QCOMPARE(wireTypes(*io::deserializeLibrary(readAll(team + u"/library.json"_s), nullptr)),
                 (QStringList{u"gxl=GXL mine"_s, u"txl=TXL theirs"_s, u"sxl=SXL"_s}));
    }

    // The shared folder is offline (drive not connected): said so, and the edits go to the
    // personal library; no folder is made in its place, and the shared file is as it was when
    // the drive is back.
    void offlineWritableFolder()
    {
        QTemporaryDir dir;
        const QString team = dir.filePath(u"team"_s), away = dir.filePath(u"away"_s);
        QVERIFY(libraryStore::saveUserLibrary(wireLibrary({u"gxl=GXL mine"_s}), nullptr));
        writeLibrary(team, wireLibrary({u"txl=TXL team"_s}));
        const QByteArray teamBefore = readAll(team + u"/library.json"_s);
        libraryStore::setLibraryFolders({team});
        libraryStore::setWritableLibraryFolder(team);
        QVERIFY(QDir().rename(team, away));
        const auto offline = libraryStore::loadLibraries();
        QCOMPARE(offline.writableFolder, QString());
        QCOMPARE(wireTypes(offline.writable), QStringList{u"gxl=GXL mine"_s});
        QCOMPARE(offline.warnings.size(), 1);
        QVERIFY(offline.warnings[0].contains(QDir::toNativeSeparators(team)));

        // It goes away while the program runs: not saved, said so, the edit kept for the session.
        QVERIFY(QDir().rename(away, team));
        Theme theme;
        MainWindow window(&theme);
        QVERIFY(QDir().rename(team, away));
        QString said;
        QTimer::singleShot(0, [&said] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QTimer::singleShot(0, [&said] {
                if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                    said = box->text();
                    box->accept();
                }
            });
            dialog->accept();
        });
        actionNamed(&window, u"Parts &Library..."_s)->trigger();
        QVERIFY(!QDir(team).exists());
        QVERIFY2(said.contains(QDir::toNativeSeparators(team)), qPrintable(said));
        QVERIFY(QDir().rename(away, team));
        QCOMPARE(readAll(team + u"/library.json"_s), teamBefore);
    }

    // Saving to a shared folder never guesses: a folder that is gone is not made again (even
    // when its library was empty), and a library.json that cannot be read (half written by a
    // sync program, say) is not replaced.
    void sharedSaveRefusals()
    {
        QTemporaryDir dir;
        const QString team = dir.filePath(u"team"_s);
        const Library mine = wireLibrary({u"gxl=GXL"_s});
        libraryStore::LoadedLibraries loaded;
        loaded.writableFolder = team;
        QString error;
        QVERIFY(!libraryStore::saveLibraryEdits(loaded, mine, &error));
        QVERIFY2(error.contains(QDir::toNativeSeparators(team)), qPrintable(error));
        QVERIFY(!QDir(team).exists());

        QVERIFY(QDir().mkpath(team));
        const QByteArray half = "{\"wireTypes\": [";
        QFile file(team + u"/library.json"_s);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(half);
        file.close();
        error.clear();
        QVERIFY(!libraryStore::saveLibraryEdits(loaded, mine, &error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(readAll(file.fileName()), half);

        // The file was there when the program started and is gone now: someone may be replacing it.
        QVERIFY(file.remove());
        loaded.writableRead = wireLibrary({u"gxl=GXL"_s, u"txl=TXL"_s});
        QVERIFY(!libraryStore::saveLibraryEdits(loaded, mine, &error));
        QVERIFY(!file.exists());
        // A new, empty shared folder is fine: the library starts there.
        loaded.writableRead = {};
        QVERIFY2(libraryStore::saveLibraryEdits(loaded, mine, &error), qPrintable(error));
        QCOMPARE(wireTypes(*io::deserializeLibrary(readAll(file.fileName()), nullptr)), QStringList{u"gxl=GXL"_s});
    }

    // Preferences in tabs (General, Printing, Splices, Pre-made Parts, Parts Libraries) so it fits a 768 px laptop
    // screen with the taskbar: under 600 px tall; every control is on a tab and still saves
    // (each check box flipped comes back flipped, keys unchanged).
    void preferencesTabsFitSmallScreens()
    {
        PreferencesDialog dialog;
        QVERIFY2(dialog.sizeHint().height() < 600, qPrintable(QString::number(dialog.sizeHint().height())));
        auto *tabs = dialog.findChild<QTabWidget *>();
        QVERIFY(tabs);
        QStringList titles;
        for (int i = 0; i < tabs->count(); ++i)
            titles << tabs->tabText(i);
        QCOMPARE(titles,
                 (QStringList{u"General"_s, u"Printing"_s, u"Splices"_s, u"Pre-made Parts"_s, u"Parts Libraries"_s}));
        auto onATab = [&](QWidget *w) {
            for (int i = 0; i < tabs->count(); ++i)
                if (tabs->widget(i)->isAncestorOf(w))
                    return true;
            return false;
        };
        const QList<QWidget *> inputs = dialog.findChildren<QWidget *>();
        int controls = 0;
        for (QWidget *w : inputs) {
            if (qobject_cast<QCheckBox *>(w) || qobject_cast<QComboBox *>(w) || qobject_cast<QSpinBox *>(w)
                || qobject_cast<QLineEdit *>(w) || qobject_cast<QPlainTextEdit *>(w) || qobject_cast<QListWidget *>(w)) {
                if (w->parentWidget() && qobject_cast<QSpinBox *>(w->parentWidget()))
                    continue; // a spin box's own line edit
                if (w->parentWidget() && qobject_cast<QComboBox *>(w->parentWidget()))
                    continue;
                QVERIFY2(onATab(w), qPrintable(w->metaObject()->className() + u' ' + w->objectName()));
                ++controls;
            }
        }
        QVERIFY(controls >= 16);
        if (const QString out = qEnvironmentVariable("TBH_SCREENSHOT_DIR"); !out.isEmpty()) {
            dialog.show();
            for (int i = 0; i < tabs->count(); ++i) {
                tabs->setCurrentIndex(i);
                QTest::qWait(30);
                dialog.grab().save(out + u"/preferences-tab%1.png"_s.arg(i + 1));
            }
            qInfo("Preferences size hint: %dx%d", dialog.sizeHint().width(), dialog.sizeHint().height());
        }
        QMap<QString, bool> flipped;
        for (QCheckBox *box : dialog.findChildren<QCheckBox *>()) {
            box->setChecked(!box->isChecked());
            flipped.insert(box->text(), box->isChecked());
        }
        QCOMPARE(flipped.size(), 6); // + the slack warning (Pre-made Parts)
        // #14: the new-wire spacing, on General, 1 grid step by default, Off at 0.
        auto spacingBox = [](PreferencesDialog &d) {
            for (QSpinBox *box : d.findChildren<QSpinBox *>())
                if (box->accessibleName() == u"New wire spacing"_s)
                    return box;
            return static_cast<QSpinBox *>(nullptr);
        };
        QSpinBox *spacing = spacingBox(dialog);
        QVERIFY(spacing && tabs->widget(0)->isAncestorOf(spacing));
        QCOMPARE(spacing->value(), 1);
        QCOMPARE(spacing->specialValueText(), u"Off"_s);
        spacing->setValue(3);
        dialog.accept();
        PreferencesDialog again;
        for (QCheckBox *box : again.findChildren<QCheckBox *>())
            QCOMPARE(box->isChecked(), flipped.value(box->text()));
        QCOMPARE(spacingBox(again)->value(), 3);
        QCOMPARE(preferences::newWireSpacing(), 3);
    }

    // #13 step 1: assemblies are .tbh files in an "assemblies" folder beside each library,
    // listed from every library in merge order, one per name; unreadable files are named
    // in a warning; a name that cannot be a file name is made safe.
    void assembliesInLibraryFolders()
    {
        QTemporaryDir dir;
        const QString team = dir.filePath(u"team"_s);
        libraryStore::setLibraryFolders({team});
        QCOMPARE(libraryStore::assemblyFolder(QString()),
                 QFileInfo(libraryStore::userLibraryPath()).absolutePath() + u"/assemblies"_s);
        QCOMPARE(libraryStore::assemblyFolder(team), team + u"/assemblies"_s);
        QCOMPARE(QFileInfo(libraryStore::assemblyPath(team, u"ECU: A/B?"_s)).fileName(), u"ECU_ A_B_.tbh"_s);
        // Names Windows cannot use as files get a "_", on every platform, so a shared folder
        // works the same on Windows, macOS and Linux: reserved device names in any case, also
        // before a dot, and names ending in a dot or space.
        const std::pair<QString, QString> windowsNames[] = {
            {u"CON"_s, u"_CON.tbh"_s},         {u"prn"_s, u"_prn.tbh"_s},     {u"Aux"_s, u"_Aux.tbh"_s},
            {u"nul.x"_s, u"_nul.x.tbh"_s},     {u"COM1"_s, u"_COM1.tbh"_s},   {u"com9"_s, u"_com9.tbh"_s},
            {u"LPT1"_s, u"_LPT1.tbh"_s},       {u"lpt9.old"_s, u"_lpt9.old.tbh"_s},
            {u"ECU."_s, u"ECU._.tbh"_s},       {u"ECU. ."_s, u"ECU. ._.tbh"_s},
            {u"CONSOLE"_s, u"CONSOLE.tbh"_s},  {u"COM10"_s, u"COM10.tbh"_s},  {u"LPT0x"_s, u"LPT0x.tbh"_s},
            {u"My ECU"_s, u"My ECU.tbh"_s},
        };
        for (const auto &[name, file] : windowsNames)
            QCOMPARE(QFileInfo(libraryStore::assemblyPath(team, name)).fileName(), file);

        auto assembly = [](const QString &name, const QString &description, int pins) {
            Harness h;
            h.info.name = name;
            h.info.description = description;
            Connector c;
            c.id = u"c"_s;
            c.label = u"ECU"_s;
            for (int i = 1; i <= pins; ++i)
            {
                Pin pin;
                pin.id = u"p%1"_s.arg(i);
                pin.label = QString::number(i);
                c.pins.push_back(pin);
            }
            h.connectors = {c};
            return h;
        };
        QDir(libraryStore::assemblyFolder(QString())).removeRecursively();
        QVERIFY(libraryStore::saveAssembly(QString(), assembly(u"MotoHawk 112"_s, u"Mine"_s, 3), nullptr));
        QVERIFY(libraryStore::saveAssembly(team, assembly(u"motohawk 112"_s, u"Team"_s, 5), nullptr)); // same name
        QVERIFY(libraryStore::saveAssembly(team, assembly(u"Dash"_s, u"Team dash"_s, 2), nullptr));
        {
            QFile broken(team + u"/assemblies/broken.tbh"_s);
            QVERIFY(broken.open(QIODevice::WriteOnly));
            broken.write("not a zip");
        }
        QStringList warnings;
        auto list = libraryStore::listAssemblies(&warnings);
        auto describe = [](const libraryStore::AssemblyFile &a) {
            return u"%1|%2|%3|%4"_s.arg(a.name, a.description, a.libraryFolder).arg(a.contents.pins);
        };
        QCOMPARE(list.size(), size_t(2));
        QCOMPARE(describe(list[0]), u"MotoHawk 112|Mine||3"_s); // personal first: it wins
        QCOMPARE(describe(list[1]), u"Dash|Team dash|%1|2"_s.arg(team));
        QCOMPARE(warnings.size(), 1);
        QVERIFY(warnings[0].contains(u"broken.tbh"_s));

        // The team folder edited: its assemblies come first.
        libraryStore::setWritableLibraryFolder(team);
        list = libraryStore::listAssemblies();
        QCOMPARE(list[0].name, u"Dash"_s);
        QCOMPARE(describe(list[1]), u"motohawk 112|Team|%1|5"_s.arg(team));
        QCOMPARE(list.size(), size_t(2));
        // Saving again under a name replaces the file.
        QVERIFY(libraryStore::saveAssembly(team, assembly(u"Dash"_s, u"New dash"_s, 4), nullptr));
        QCOMPARE(libraryStore::listAssemblies()[0].description, u"New dash"_s);
        QDir(libraryStore::assemblyFolder(QString())).removeRecursively();
    }

    // #13 step 3, through the menus: Save Selection as Assembly (name, description, the
    // parts used embedded, replace asked), Insert Assembly (from the list and from any
    // .tbh file): copies with numbered labels, one undo step each, selected.
    void assembliesThroughTheMenus()
    {
        QTemporaryDir dir;
        QDir(libraryStore::assemblyFolder(QString())).removeRecursively();
        Library mine;
        ConnectorPart dt;
        dt.partNumber = u"DT06-2S"_s;
        dt.cavityLabels = {u"1"_s, u"2"_s};
        mine.connectorParts = {dt};
        QVERIFY(libraryStore::saveUserLibrary(mine, nullptr));
        Harness drawing;
        drawing.info.name = u"Engine"_s;
        auto connector = [](const QString &id, const QString &label) {
            Connector c;
            c.id = id;
            c.label = label;
            c.partNumber = u"DT06-2S"_s;
            for (int i = 1; i <= 2; ++i) {
                Pin pin;
                pin.id = id + u"-%1"_s.arg(i);
                pin.label = QString::number(i);
                c.pins.push_back(pin);
            }
            return c;
        };
        drawing.connectors = {connector(u"a"_s, u"ECU A"_s), connector(u"b"_s, u"ECU B"_s), connector(u"x"_s, u"X1"_s)};
        Wire w;
        w.id = u"w1"_s;
        w.circuitId = u"C001"_s;
        w.endA = PinRef{u"a"_s, u"a-1"_s};
        w.endB = PinRef{u"b"_s, u"b-1"_s};
        drawing.wires = {w};
        drawing.schematic.placements[u"a"_s] = SchematicPlacement{QPointF(0, 0), false, 0, {}};
        drawing.schematic.placements[u"b"_s] = SchematicPlacement{QPointF(300, 0), false, 0, {}};
        drawing.schematic.placements[u"x"_s] = SchematicPlacement{QPointF(0, 300), false, 0, {}};
        const QString drawingPath = dir.filePath(u"engine.tbh"_s);
        QVERIFY(io::writeTbhFile(drawingPath, drawing, nullptr));

        Theme theme;
        MainWindow window(&theme);
        window.resize(1200, 800);
        window.show();
        QVERIFY(window.openFile(drawingPath));
        auto *document = window.findChild<Document *>();
        auto *selection = window.findChild<SelectionModel *>();
        QVERIFY(document && selection);
        const QString out = qEnvironmentVariable("TBH_SCREENSHOT_DIR");

        // Nothing selected: no dialog, nothing saved.
        actionNamed(&window, u"Save Selection as Asse&mbly..."_s)->trigger();
        QVERIFY(!QDir(libraryStore::assemblyFolder(QString())).exists());

        Selection pick;
        pick.connectors = {u"a"_s, u"b"_s};
        selection->setSelection(pick);
        // Answers whatever modal comes up: the name dialog, then (2nd save) the replace question.
        int questions = 0;
        QTimer driver;
        driver.setInterval(10);
        connect(&driver, &QTimer::timeout, [&] {
            QWidget *modal = QApplication::activeModalWidget();
            if (auto *save = qobject_cast<SaveAssemblyDialog *>(modal)) {
                save->findChild<QLineEdit *>()->setText(u"ECU pair"_s);
                save->findChild<QPlainTextEdit *>()->setPlainText(u"Two plugs"_s);
                if (!out.isEmpty())
                    save->grab().save(out + u"/save-assembly.png"_s);
                save->accept();
            } else if (auto *box = qobject_cast<QMessageBox *>(modal)) {
                ++questions;
                box->button(QMessageBox::Yes)->click();
            }
        });
        driver.start();
        actionNamed(&window, u"Save Selection as Asse&mbly..."_s)->trigger();
        const QString saved = libraryStore::assemblyPath(QString(), u"ECU pair"_s);
        QVERIFY(QFile::exists(saved));
        auto assembly = io::readTbhFile(saved, nullptr);
        QVERIFY(assembly);
        QCOMPARE(assembly->info.name, u"ECU pair"_s);
        QCOMPARE(assembly->info.description, u"Two plugs"_s);
        QCOMPARE(assemblyContents(*assembly), (AssemblyContents{2, 4, 0, 1}));
        QVERIFY(assembly->library.connectorPart(u"DT06-2S"_s)); // the part goes along
        QCOMPARE(questions, 0);
        actionNamed(&window, u"Save Selection as Asse&mbly..."_s)->trigger(); // same name again
        QCOMPARE(questions, 1);
        driver.stop();

        // Insert it from the list: a copy, numbered labels, one undo step, selected.
        const int undoBefore = document->undoStack()->count();
        QTimer::singleShot(0, [out] {
            auto *dialog = qobject_cast<InsertAssemblyDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto *table = dialog->findChild<QTableWidget *>();
            QCOMPARE(table->rowCount(), 1);
            QCOMPARE(table->item(0, 0)->text(), u"ECU pair"_s);
            QCOMPARE(table->item(0, 2)->text(), u"2 connectors, 4 pins, 1 wire"_s);
            if (!out.isEmpty()) {
                table->selectRow(0);
                dialog->grab().save(out + u"/insert-assembly.png"_s);
            }
            dialog->chooseRow(0);
        });
        actionNamed(&window, u"&Insert Assembly..."_s)->trigger();
        const Harness &h = document->model()->harness();
        QStringList labels;
        for (const Connector &c : h.connectors)
            labels << c.label;
        QCOMPARE(labels, (QStringList{u"ECU A"_s, u"ECU B"_s, u"X1"_s, u"ECU A-2"_s, u"ECU B-2"_s}));
        QCOMPARE(h.wires.size(), size_t(2));
        QCOMPARE(document->undoStack()->count(), undoBefore + 1);
        QCOMPARE(selection->selection().connectors, (QSet<QString>{h.connectors[3].id, h.connectors[4].id}));
        if (!out.isEmpty()) {
            QTest::qWait(30);
            window.grab().save(out + u"/assembly-inserted.png"_s);
        }

        // Insert from File...: any harness file, here the drawing itself (all 3 connectors).
        QTimer::singleShot(0, [drawingPath] {
            auto *dialog = qobject_cast<InsertAssemblyDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->chooseFile(drawingPath);
        });
        actionNamed(&window, u"&Insert Assembly..."_s)->trigger();
        QCOMPARE(document->model()->harness().connectors.size(), size_t(8));
        QCOMPARE(document->model()->harness().connectors[7].label, u"X1-2"_s);
        document->undoStack()->undo();
        document->undoStack()->undo();
        QCOMPARE(document->model()->harness().connectors.size(), size_t(3));
        QDir(libraryStore::assemblyFolder(QString())).removeRecursively();
    }

    // #16 (Phase 12 step 2): Edit > Save Selection as Pre-made Part... saves the selection as
    // an assembly marked pre-made with its part number and crimped ends; Insert Assembly lists
    // it with that part number, and each insert tags what it brings with a new instance id.
    void premadeThroughTheMenus()
    {
        QTemporaryDir dir;
        QDir(libraryStore::assemblyFolder(QString())).removeRecursively();
        // A DT 2-pin housing with a 300 mm lead on each pin to a flying lead.
        Harness drawing;
        Connector dt;
        dt.id = u"dt"_s;
        dt.label = u"DT"_s;
        dt.partNumber = u"DT06-2S"_s;
        for (int i = 1; i <= 2; ++i) {
            Pin pin;
            pin.id = u"p%1"_s.arg(i);
            pin.label = QString::number(i);
            pin.terminalPartNumber = u"0462-201-16141"_s;
            dt.pins.push_back(pin);
        }
        drawing.connectors = {dt};
        for (int i = 1; i <= 2; ++i) {
            drawing.freeEnds.push_back(FreeEnd{u"f%1"_s.arg(i), FreeEndKind::FlyingLead, u"L%1"_s.arg(i), {}, {}});
            Wire w;
            w.id = u"w%1"_s.arg(i);
            w.endA = PinRef{u"dt"_s, u"p%1"_s.arg(i)};
            w.endB = FreeEndRef{u"f%1"_s.arg(i)};
            drawing.wires.push_back(w);
            drawing.schematic.placements[u"f%1"_s.arg(i)] = SchematicPlacement{QPointF(400, 40.0 * i), false, 0, {}};
        }
        drawing.schematic.placements[u"dt"_s] = SchematicPlacement{QPointF(0, 0), false, 0, {}};
        const QString drawingPath = dir.filePath(u"pigtail.tbh"_s);
        auto save = [&] { QVERIFY(io::writeTbhFile(drawingPath, drawing, nullptr)); };
        save();

        Theme theme;
        MainWindow window(&theme);
        window.resize(1200, 800);
        window.show();
        QVERIFY(window.openFile(drawingPath));
        auto *document = window.findChild<Document *>();
        auto *selection = window.findChild<SelectionModel *>();
        Selection pick;
        pick.connectors = {u"dt"_s};
        pick.freeEnds = {u"f1"_s, u"f2"_s};
        const QString out = qEnvironmentVariable("TBH_SCREENSHOT_DIR");
        QString warning;
        QStringList boxNames, startTicked;
        QTimer driver;
        driver.setInterval(10);
        connect(&driver, &QTimer::timeout, [&] {
            QWidget *modal = QApplication::activeModalWidget();
            if (auto *dialog = qobject_cast<SaveAssemblyDialog *>(modal)) {
                QVERIFY(dialog->sizeHint().height() < 600);
                const auto edits = dialog->findChildren<QLineEdit *>();
                for (QLineEdit *edit : edits) {
                    if (edit->accessibleName() == u"Name"_s)
                        edit->setText(u"DT 2-way pigtail"_s);
                    if (edit->accessibleName() == u"Part number"_s)
                        edit->setText(u"PT-DT06-2"_s);
                }
                // Included parts: Housing + Seals ticked to start with; this one comes
                // without seals, with its cavity plugs and its boot.
                // (Checked after the dialog: a failure in here would leave it open.)
                QMap<QString, QCheckBox *> boxes;
                for (QCheckBox *box : dialog->findChildren<QCheckBox *>())
                    boxes[box->accessibleName()] = box;
                boxNames = boxes.keys();
                startTicked.clear();
                for (auto it = boxes.cbegin(); it != boxes.cend(); ++it)
                    if (it.value()->isChecked())
                        startTicked << it.key();
                for (const QString &name : {u"Seals"_s, u"Cavity plugs"_s, u"Boot / backshell"_s})
                    if (QCheckBox *box = boxes.value(name))
                        box->setChecked(name != u"Seals"_s);
                if (!out.isEmpty())
                    dialog->grab().save(out + u"/save-premade.png"_s);
                dialog->accept();
            } else if (auto *box = qobject_cast<QMessageBox *>(modal)) {
                warning = box->text();
                box->accept();
            }
        });
        driver.start();
        // The leads have no supplied length yet: a message before the form is filled in, not
        // after, and nothing saved.
        selection->setSelection(pick);
        actionNamed(&window, u"Save Selection as Pre-made &Part..."_s)->trigger();
        QVERIFY2(warning.contains(u"length"_s), qPrintable(warning));
        const QString saved = libraryStore::assemblyPath(QString(), u"DT 2-way pigtail"_s);
        QVERIFY(!QFile::exists(saved));
        QVERIFY(boxNames.isEmpty()); // the form never opened
        // With lengths: saved as a pigtail, the pin ends crimped, the flying-lead ends bare.
        for (Wire &w : drawing.wires)
            w.lengthOverrideMm = 300.0;
        save();
        QVERIFY(window.openFile(drawingPath));
        selection->setSelection(pick);
        actionNamed(&window, u"Save Selection as Pre-made &Part..."_s)->trigger();
        driver.stop();
        QCOMPARE(boxNames, (QStringList{u"Boot / backshell"_s, u"Cavity plugs"_s, u"Housing"_s, u"Seals"_s,
                                        u"Wedgelock, TPA, CPA and other accessories"_s}));
        QCOMPARE(startTicked, (QStringList{u"Housing"_s, u"Seals"_s})); // the defaults
        QVERIFY(QFile::exists(saved));
        const auto part = io::readTbhFile(saved, nullptr);
        QVERIFY(part);
        QCOMPARE(part->info.premade, PremadeKind::Pigtail);
        QCOMPARE(part->info.partNumber, u"PT-DT06-2"_s);
        const PremadeIncludes ticked{true, false, true, false, true};
        QCOMPARE(part->info.premadeIncludes, ticked);
        QCOMPARE(part->wires.size(), size_t(2));
        for (const Wire &w : part->wires) {
            QCOMPARE(w.crimpA, std::optional<QString>(u""_s));
            QCOMPARE(w.crimpB, std::nullopt);
            QCOMPARE(w.lengthOverrideMm, std::optional<double>(300.0));
            QVERIFY(!w.premade.isSet()); // tags only on placed copies
        }

        // Insert it twice from the list: listed with its part number; each insert one undo
        // step, its connector and wires tagged with the part number and their own instance.
        auto insert = [&] {
            QTimer::singleShot(0, [] {
                auto *dialog = qobject_cast<InsertAssemblyDialog *>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                auto *table = dialog->findChild<QTableWidget *>();
                QCOMPARE(table->rowCount(), 1);
                QCOMPARE(table->horizontalHeaderItem(4)->text(), u"Pre-made part"_s);
                QCOMPARE(table->item(0, 4)->text(), u"PT-DT06-2"_s);
                dialog->chooseRow(0);
            });
            actionNamed(&window, u"&Insert Assembly..."_s)->trigger();
        };
        const int undoBefore = document->undoStack()->count();
        insert();
        insert();
        QCOMPARE(document->undoStack()->count(), undoBefore + 2);
        const Harness &h = document->model()->harness();
        QCOMPARE(h.connectors.size(), size_t(3));
        QSet<QString> instances;
        for (size_t c = 1; c < 3; ++c) {
            QCOMPARE(h.connectors[c].premade.partNumber, u"PT-DT06-2"_s);
            QCOMPARE(h.connectors[c].premade.includes, ticked); // each copy gets the checklist
            instances.insert(h.connectors[c].premade.instance);
        }
        QCOMPARE(instances.size(), 2);
        QVERIFY(!h.connectors[0].premade.isSet()); // the drawing's own housing
        int tagged = 0;
        for (const Wire &w : h.wires) {
            if (!w.premade.isSet())
                continue;
            ++tagged;
            QVERIFY(instances.contains(w.premade.instance));
            QCOMPARE(w.crimpA, std::optional<QString>(u""_s));
        }
        QCOMPARE(tagged, 4);
        document->undoStack()->undo();
        QCOMPARE(document->model()->harness().connectors.size(), size_t(2));
        QDir(libraryStore::assemblyFolder(QString())).removeRecursively();
    }

    // Changing the list in Preferences reads the libraries again without a restart.
    void preferencesChangeRereads()
    {
        QTemporaryDir dir;
        const QString team = dir.filePath(u"team"_s);
        QVERIFY(libraryStore::saveUserLibrary(wireLibrary({u"gxl=GXL mine"_s}), nullptr));
        writeLibrary(team, wireLibrary({u"txl=TXL team"_s}));
        Theme theme;
        MainWindow window(&theme);
        auto *document = window.findChild<Document *>();
        QCOMPARE(wireTypes(document->model()->library()), QStringList{u"gxl=GXL mine"_s});
        QTimer::singleShot(0, [team] {
            auto *dialog = qobject_cast<PreferencesDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->findChild<LibraryFoldersBox *>()->addFolder(team);
            dialog->accept();
        });
        actionNamed(&window, u"&Preferences..."_s)->trigger();
        QCOMPARE(wireTypes(document->model()->library()), (QStringList{u"gxl=GXL mine"_s, u"txl=TXL team"_s}));
    }

    // #7 step 3 (D7-1): the Parts Library dialog lists the other libraries' parts read-only,
    // with the library each comes from: not the ones the edited library has, and a part in
    // two libraries once, from the first. Copy puts the selected ones into the edited
    // library, unchanged: an approximate seed part stays marked approximate.
    void otherLibrariesTab()
    {
        Library editable = wireLibrary({u"gxl=GXL mine"_s});
        Library team = wireLibrary({u"gxl=GXL team"_s, u"txl=TXL team"_s});
        team.wireTypes[1].approximate = true;
        ConnectorPart housing;
        housing.partNumber = u"DT06-2S"_s;
        housing.description = u"2-way plug"_s;
        housing.cavityLabels = {u"1"_s, u"2"_s};
        housing.approximate = true;
        team.connectorParts.push_back(housing);
        Library vendor = wireLibrary({u"txl=TXL vendor"_s});
        BootPart boot;
        boot.partNumber = u"B-1"_s;
        vendor.bootParts.push_back(boot);

        LibraryDialog dialog(editable);
        QVERIFY(!dialog.findChild<QPushButton *>(u"copyOtherEntries"_s)); // no other libraries: no tab
        dialog.setOtherLibraries({{u"Team"_s, team}, {u"Vendor"_s, vendor}}, u"My Library"_s);
        QTableWidget *table = nullptr;
        for (QTableWidget *t : dialog.findChildren<QTableWidget *>())
            if (t->accessibleName() == u"Parts in other libraries"_s)
                table = t;
        QVERIFY(table);
        auto rowText = [&](int row) {
            QStringList cells;
            for (int c = 0; c < table->columnCount(); ++c)
                cells << table->item(row, c)->text();
            return cells.join(u" | "_s);
        };
        QCOMPARE(table->rowCount(), 3);
        QCOMPARE(rowText(0), u"Wire type | TXL team (approx.) |  | Team"_s);
        QCOMPARE(rowText(1), u"Connector | DT06-2S (approx.) | 2-way plug | Team"_s);
        QCOMPARE(rowText(2), u"Boot | B-1 |  | Vendor"_s);
        QCOMPARE(table->editTriggers(), QAbstractItemView::NoEditTriggers); // read-only
        if (const QString out = qEnvironmentVariable("TBH_SCREENSHOT_DIR"); !out.isEmpty()) {
            auto *tabs = dialog.findChild<QTabWidget *>();
            tabs->setCurrentIndex(tabs->count() - 1);
            dialog.show();
            QTest::qWait(30);
            dialog.grab().save(out + u"/other-libraries.png"_s);
        }

        auto *copy = dialog.findChild<QPushButton *>(u"copyOtherEntries"_s);
        QVERIFY(copy && !copy->isEnabled());
        QCOMPARE(copy->text(), u"Copy to My Library"_s);
        table->selectRow(0);
        table->selectionModel()->select(table->model()->index(1, 0),
                                        QItemSelectionModel::Select | QItemSelectionModel::Rows);
        QVERIFY(copy->isEnabled());
        copy->click();
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(rowText(0), u"Boot | B-1 |  | Vendor"_s);
        dialog.accept();
        const Library &result = dialog.library();
        QCOMPARE(wireTypes(result), (QStringList{u"gxl=GXL mine"_s, u"txl=TXL team"_s}));
        QVERIFY(result.wireType(u"txl"_s)->approximate);
        QVERIFY(result.connectorPart(u"DT06-2S"_s));
        QVERIFY(result.connectorPart(u"DT06-2S"_s)->approximate); // copied, not verified
        QVERIFY(!result.bootPart(u"B-1"_s));
    }

    // Phase 11 item 3 (#7, blessedbiped: "the new Other Libraries tab needs a way to sort and
    // filter"): a filter box as on the My Library tabs (part number, type, description,
    // maker, family, library), and sorting by a column header click. Copy takes the parts
    // on the selected rows as shown, sorted or filtered.
    void otherLibrariesFilterAndSort()
    {
        Library team = wireLibrary({u"txl=TXL team"_s});
        ConnectorPart dt;
        dt.partNumber = u"DT06-2S"_s;
        dt.manufacturer = u"Deutsch"_s;
        dt.family = u"Deutsch DT"_s;
        dt.cavityLabels = {u"1"_s, u"2"_s};
        ConnectorPart at;
        at.partNumber = u"AT06-2S"_s;
        at.manufacturer = u"Amphenol"_s;
        at.description = u"2-way plug"_s;
        at.cavityLabels = {u"1"_s, u"2"_s};
        team.connectorParts = {dt, at};
        Library vendor;
        BootPart boot;
        boot.partNumber = u"B-1"_s;
        boot.openings = {BootOpening{u"A"_s, 25.0, 10.0}, BootOpening{u"B"_s, 12.0, 6.0}}; // valid: it is copied
        vendor.bootParts.push_back(boot);
        LibraryDialog dialog(wireLibrary({u"gxl=GXL mine"_s}));
        dialog.setOtherLibraries({{u"Team"_s, team}, {u"Vendor"_s, vendor}}, u"My Library"_s);
        QTableWidget *table = nullptr;
        for (QTableWidget *t : dialog.findChildren<QTableWidget *>())
            if (t->accessibleName() == u"Parts in other libraries"_s)
                table = t;
        QLineEdit *filter = nullptr;
        for (QLineEdit *e : dialog.findChildren<QLineEdit *>())
            if (e->accessibleName() == u"Filter parts in other libraries"_s)
                filter = e;
        QVERIFY(table && filter);
        QVERIFY(filter->isClearButtonEnabled());
        auto shown = [&] {
            QStringList parts;
            for (int row = 0; row < table->rowCount(); ++row)
                if (!table->isRowHidden(row))
                    parts << table->item(row, 1)->text();
            return parts;
        };
        QCOMPARE(shown(), (QStringList{u"TXL team"_s, u"DT06-2S"_s, u"AT06-2S"_s, u"B-1"_s})); // library order
        // Filter: any of the shown cells, or the part's maker or family; any case.
        filter->setText(u"dt06"_s);
        QCOMPARE(shown(), QStringList{u"DT06-2S"_s});
        filter->setText(u"amphenol"_s); // the maker, not a column
        QCOMPARE(shown(), QStringList{u"AT06-2S"_s});
        filter->setText(u"deutsch dt"_s); // the family
        QCOMPARE(shown(), QStringList{u"DT06-2S"_s});
        filter->setText(u"vendor"_s); // the library column
        QCOMPARE(shown(), QStringList{u"B-1"_s});
        filter->setText(u"2-way"_s); // the description
        QCOMPARE(shown(), QStringList{u"AT06-2S"_s});
        filter->setText(u"Connector"_s); // the type
        QCOMPARE(shown(), (QStringList{u"DT06-2S"_s, u"AT06-2S"_s}));
        filter->clear();
        QCOMPARE(shown().size(), 4);

        // Sort: click the Part header; again for descending.
        QHeaderView *header = table->horizontalHeader();
        QVERIFY(header->sectionsClickable());
        QTest::mouseClick(header->viewport(), Qt::LeftButton, {},
                          QPoint(header->sectionViewportPosition(1) + 5, header->height() / 2));
        QCOMPARE(shown(), (QStringList{u"AT06-2S"_s, u"B-1"_s, u"DT06-2S"_s, u"TXL team"_s}));
        QTest::mouseClick(header->viewport(), Qt::LeftButton, {},
                          QPoint(header->sectionViewportPosition(1) + 5, header->height() / 2));
        QCOMPARE(shown(), (QStringList{u"TXL team"_s, u"DT06-2S"_s, u"B-1"_s, u"AT06-2S"_s}));
        // A filter on a sorted table keeps the order.
        filter->setText(u"-2S"_s);
        QCOMPARE(shown(), (QStringList{u"DT06-2S"_s, u"AT06-2S"_s}));

        // Copy the row shown second (AT06-2S, the fourth part listed): that part, not the
        // part listed second.
        int atRow = -1; // the table row shown second (hidden rows count in row numbers)
        for (int row = 0; row < table->rowCount(); ++row)
            if (table->item(row, 1)->text() == u"AT06-2S"_s)
                atRow = row;
        QCOMPARE(atRow, 3);
        table->selectRow(atRow);
        QVERIFY(dialog.findChild<QPushButton *>(u"copyOtherEntries"_s)->isEnabled());
        dialog.findChild<QPushButton *>(u"copyOtherEntries"_s)->click();
        QCOMPARE(shown(), QStringList{u"DT06-2S"_s});
        filter->clear();
        QCOMPARE(shown(), (QStringList{u"TXL team"_s, u"DT06-2S"_s, u"B-1"_s}));
        // The filter hides rows: a selection made before filtering does not copy hidden rows.
        table->selectAll();
        filter->setText(u"B-1"_s);
        dialog.findChild<QPushButton *>(u"copyOtherEntries"_s)->click();
        filter->clear();
        QCOMPARE(shown(), (QStringList{u"TXL team"_s, u"DT06-2S"_s}));
        dialog.accept();
        const Library &result = dialog.library();
        QVERIFY(result.connectorPart(u"AT06-2S"_s));
        QVERIFY(!result.connectorPart(u"DT06-2S"_s));
        QVERIFY(result.bootPart(u"B-1"_s));
        QVERIFY(!result.wireType(u"txl"_s));
    }

    // Phase 11 item 3: My Library's Terminals, Seals & Plugs table sorts by a header click
    // too (Kind included). Sorting is for looking: rows do not jump while being edited, and
    // the library keeps its order when saved.
    void myLibraryTableSorts()
    {
        auto part = [](PinPartKind kind, const QString &number) {
            PinPart p;
            p.kind = kind;
            p.partNumber = number;
            return p;
        };
        PinPartsPage page;
        page.load({part(PinPartKind::Terminal, u"Z-1"_s), part(PinPartKind::Seal, u"A-1"_s),
                   part(PinPartKind::Plug, u"M-1"_s)});
        page.resize(900, 400);
        page.show();
        QVERIFY(QTest::qWaitForWindowExposed(&page));
        auto *table = page.findChild<QTableWidget *>();
        QHeaderView *header = table->horizontalHeader();
        auto click = [&](int logical) {
            QTest::mouseClick(header->viewport(), Qt::LeftButton, {},
                              QPoint(header->sectionViewportPosition(logical) + 5, header->height() / 2));
        };
        auto rows = [&] {
            QStringList out;
            for (int row = 0; row < table->rowCount(); ++row)
                out << static_cast<QComboBox *>(table->cellWidget(row, PinPartsPage::Kind))->currentText() + u' '
                           + table->item(row, PinPartsPage::PartNumber)->text();
            return out;
        };
        click(PinPartsPage::PartNumber);
        QCOMPARE(rows(), (QStringList{u"Seal A-1"_s, u"Plug M-1"_s, u"Terminal Z-1"_s})); // kinds move with rows
        click(PinPartsPage::Kind);
        QCOMPARE(rows(), (QStringList{u"Plug M-1"_s, u"Seal A-1"_s, u"Terminal Z-1"_s}));
        // A kind changed in its drop-down sorts by the new kind next time.
        static_cast<QComboBox *>(table->cellWidget(0, PinPartsPage::Kind))->setCurrentIndex(0); // Terminal
        QCOMPARE(rows().at(0), u"Terminal M-1"_s); // no jump while editing
        click(PinPartsPage::Kind);                 // descending now
        QCOMPARE(rows(), (QStringList{u"Terminal M-1"_s, u"Terminal Z-1"_s, u"Seal A-1"_s}));
        table->item(2, PinPartsPage::PartNumber)->setText(u"0-1"_s);
        QCOMPARE(rows().at(2), u"Seal 0-1"_s); // edited in place
        std::vector<PinPart> saved;
        QString error;
        QVERIFY2(page.store(&saved, &error), qPrintable(error));
        QStringList order;
        for (const PinPart &p : saved)
            order << p.partNumber;
        QCOMPARE(order, (QStringList{u"Z-1"_s, u"0-1"_s, u"M-1"_s})); // the library's order
    }

    // From the main window: the team folder's parts show on the tab; a copy is saved to the
    // personal library and the team file stays as it was.
    void copyFromTheMainWindow()
    {
        QTemporaryDir dir;
        const QString team = dir.filePath(u"team"_s);
        QVERIFY(libraryStore::saveUserLibrary(wireLibrary({u"gxl=GXL mine"_s}), nullptr));
        writeLibrary(team, wireLibrary({u"txl=TXL team"_s}));
        libraryStore::setLibraryFolders({team});
        const QByteArray teamBefore = readAll(team + u"/library.json"_s);
        Theme theme;
        MainWindow window(&theme);
        QTimer::singleShot(0, [team] {
            auto *dialog = qobject_cast<LibraryDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            QTableWidget *table = nullptr;
            for (QTableWidget *t : dialog->findChildren<QTableWidget *>())
                if (t->accessibleName() == u"Parts in other libraries"_s)
                    table = t;
            QVERIFY(table);
            QCOMPARE(table->rowCount(), 1);
            QCOMPARE(table->item(0, 3)->text(), QDir::toNativeSeparators(team));
            QVERIFY(dialog->copyOtherEntries({0}));
            dialog->accept();
        });
        actionNamed(&window, u"Parts &Library..."_s)->trigger();
        QCOMPARE(wireTypes(*io::deserializeLibrary(readAll(libraryStore::userLibraryPath()), nullptr)),
                 (QStringList{u"gxl=GXL mine"_s, u"txl=TXL team"_s}));
        QCOMPARE(readAll(team + u"/library.json"_s), teamBefore);
    }
};

QTEST_MAIN(TestLibraryFolders)
#include "tst_libraryfolders.moc"
