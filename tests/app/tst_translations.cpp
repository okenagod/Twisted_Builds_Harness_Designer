// SPDX-License-Identifier: GPL-3.0-or-later
// The languages of the program: choosing one, adding one, and what every catalog must hold.
#include "Autosave.h"
#include "Portable.h"
#include "Preferences.h"
#include "Translations.h"
#include "ui/MainWindow.h"
#include "ui/PreferencesDialog.h"
#include "ui/theme/Theme.h"

#include <QAction>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QMenu>
#include <QMenuBar>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTranslator>
#include <QXmlStreamReader>

using namespace Qt::StringLiterals;
using namespace tbh::app;

namespace {

// %1, %2, %n and %L1 in `text`, sorted, each once per use.
QStringList placeholders(const QString &text)
{
    static const QRegularExpression pattern(u"%(?:L?\\d|n)"_s);
    QStringList found;
    for (auto it = pattern.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

QStringList repeatedMnemonics(const QMenu *menu)
{
    static const QRegularExpression mnemonic(u"&([^&\\s])"_s);
    QStringList repeated;
    QStringList seen;
    for (const QAction *action : menu->actions()) {
        const QString key = mnemonic.match(action->text()).captured(1).toLower();
        if (!key.isEmpty() && seen.contains(key))
            repeated << menu->title() + u" > "_s + action->text();
        seen << key;
        if (action->menu())
            repeated << repeatedMnemonics(action->menu());
    }
    return repeated;
}

} // namespace

class TestTranslations : public QObject
{
    Q_OBJECT

private:
    void useLanguage(const QString &code)
    {
        removeTranslators();
        installTranslators(*qApp, code);
    }
    void removeTranslators()
    {
        const auto translators = qApp->findChildren<QTranslator *>(Qt::FindDirectChildrenOnly);
        for (QTranslator *translator : translators) {
            QCoreApplication::removeTranslator(translator);
            delete translator;
        }
    }

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(u"tbh-tests"_s);
        QCoreApplication::setApplicationName(u"tst_translations"_s);
        QSettings().clear();
        QDir(Autosave::recoveryDirectory()).removeRecursively();
    }

    void cleanup()
    {
        removeTranslators();
        QDir(translationsFolder()).removeRecursively();
        QSettings().clear();
    }

    void builtInLanguages()
    {
        QCOMPARE(availableLanguages(), (QStringList{u"cs"_s, u"en"_s}));
        QCOMPARE(languageName(u"en"_s), u"English"_s);
        QCOMPARE(languageName(u"cs"_s), u"čeština"_s);
        QCOMPARE(languageName(u"zz"_s), u"zz"_s); // no such language
    }

    void chosenLanguageIsUsed()
    {
        useLanguage(u"cs"_s);
        QCOMPARE(PreferencesDialog::tr("Preferences"), u"Předvolby"_s);
        // Czech has three forms: 1, 2 to 4, 5 and more.
        QCOMPARE(MainWindow::tr("%n item(s) selected", nullptr, 1), u"Vybrána 1 položka"_s);
        QCOMPARE(MainWindow::tr("%n item(s) selected", nullptr, 3), u"Vybrány 3 položky"_s);
        QCOMPARE(MainWindow::tr("%n item(s) selected", nullptr, 5), u"Vybráno 5 položek"_s);
        useLanguage(u"en"_s);
        QCOMPARE(PreferencesDialog::tr("Preferences"), u"Preferences"_s);
        QCOMPARE(MainWindow::tr("%n item(s) selected", nullptr, 1), u"1 item selected"_s);
        QCOMPARE(MainWindow::tr("%n item(s) selected", nullptr, 5), u"5 items selected"_s);
        // No catalog for it: English, plural forms included.
        useLanguage(u"ja"_s);
        QCOMPARE(MainWindow::tr("%n item(s) selected", nullptr, 5), u"5 items selected"_s);
    }

    // Built in, so that they are Czech in every package whatever the deploy tool copies.
    void standardButtonsAreBuiltIn()
    {
        QTranslator catalog;
        QVERIFY(catalog.load(u":/i18n/qtbase_cs.qm"_s));
        QCOMPARE(catalog.translate("QPlatformTheme", "Cancel"), u"Zrušit"_s);
    }

    void preferencesKeepTheLanguage()
    {
        QCOMPARE(preferences::language(), QString()); // the system's
        {
            PreferencesDialog dialog;
            auto *combo = dialog.findChild<QComboBox *>(u"language"_s);
            QVERIFY(combo);
            QCOMPARE(combo->count(), 3); // system, Czech, English
            QCOMPARE(combo->currentIndex(), 0);
            combo->setCurrentIndex(combo->findData(u"cs"_s));
            dialog.accept();
        }
        QCOMPARE(preferences::language(), u"cs"_s);
        PreferencesDialog again;
        QCOMPARE(again.findChild<QComboBox *>(u"language"_s)->currentData().toString(), u"cs"_s);
    }

    void addedTranslationIsCopiedAndOffered()
    {
        QTemporaryDir folder;
        const QString file = folder.filePath(u"any name.qm"_s);
        QVERIFY(QFile::copy(u":/i18n/twisted-harness-designer_cs.qm"_s, file));
        QString error;
        QCOMPARE(addTranslationFile(file, &error), u"cs"_s);
        QVERIFY(error.isEmpty());
        QVERIFY(QFile::exists(translationsFolder() + u"/twisted-harness-designer_cs.qm"_s));
        QCOMPARE(addTranslationFile(file, &error), u"cs"_s); // a newer one replaces it
        QCOMPARE(availableLanguages(), (QStringList{u"cs"_s, u"en"_s})); // listed once
        // A language the program does not come with. The name is what counts.
        QVERIFY(QFile::copy(file, translationsFolder() + u"/twisted-harness-designer_sk.qm"_s));
        QCOMPARE(availableLanguages(), (QStringList{u"cs"_s, u"en"_s, u"sk"_s}));
        useLanguage(u"sk"_s);
        QCOMPARE(PreferencesDialog::tr("Preferences"), u"Předvolby"_s);
    }

    void otherFilesAreRefused()
    {
        QTemporaryDir folder;
        QFile file(folder.filePath(u"notes.qm"_s));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("not a translation");
        file.close();
        QString error;
        QCOMPARE(addTranslationFile(file.fileName(), &error), QString());
        QVERIFY(!error.isEmpty());
        error.clear();
        QCOMPARE(addTranslationFile(folder.filePath(u"missing.qm"_s), &error), QString());
        QVERIFY(!error.isEmpty());
        QVERIFY(!QDir(translationsFolder()).exists());
    }

    // A lost %1 drops a value from a message, a doubled one shows it twice.
    void catalogsKeepPlaceholders()
    {
        const QDir folder(QStringLiteral(TBH_TRANSLATIONS_DIR));
        const QStringList files = folder.entryList({u"*.ts"_s});
        QVERIFY(files.size() >= 2);
        for (const QString &name : files) {
            QFile file(folder.filePath(name));
            QVERIFY(file.open(QIODevice::ReadOnly));
            QXmlStreamReader xml(&file);
            QString source;
            bool plural = false;
            int checked = 0;
            auto check = [&](const QString &translation) {
                if (translation.isEmpty())
                    return; // not translated: shown in English
                ++checked;
                QStringList expected = placeholders(source);
                if (plural && !translation.contains(u"%n"_s))
                    expected.removeAll(u"%n"_s); // "Parts library read again" for one
                QVERIFY2(placeholders(translation) == expected,
                         qPrintable(name + u": "_s + source + u" -> "_s + translation));
            };
            while (!xml.atEnd()) {
                if (xml.readNext() != QXmlStreamReader::StartElement)
                    continue;
                if (xml.name() == u"message"_s)
                    plural = xml.attributes().value(u"numerus"_s) == u"yes"_s;
                else if (xml.name() == u"source"_s)
                    source = xml.readElementText();
                else if (xml.name() == u"numerusform"_s)
                    check(xml.readElementText());
                else if (xml.name() == u"translation"_s && !plural)
                    check(xml.readElementText());
                if (QTest::currentTestFailed())
                    return;
            }
            QVERIFY2(!xml.hasError(), qPrintable(name + u": "_s + xml.errorString()));
            QVERIFY(checked > 0);
        }
    }

    void menusHaveNoRepeatedMnemonics_data()
    {
        QTest::addColumn<QString>("language");
        QTest::newRow("cs") << u"cs"_s;
    }

    void menusHaveNoRepeatedMnemonics()
    {
        QFETCH(QString, language);
        useLanguage(language);
        Theme theme;
        MainWindow window(&theme);
        QStringList repeated;
        QStringList seen;
        for (const QAction *action : window.menuBar()->actions()) {
            const qsizetype at = action->text().indexOf(u'&');
            QVERIFY2(at >= 0, qPrintable(action->text()));
            const QString key = action->text().mid(at + 1, 1).toLower();
            QVERIFY2(!seen.contains(key), qPrintable(action->text()));
            seen << key;
            repeated << repeatedMnemonics(action->menu());
        }
        QVERIFY2(repeated.isEmpty(), qPrintable(repeated.join(u"; "_s)));
    }
};

QTEST_MAIN(TestTranslations)
#include "tst_translations.moc"
