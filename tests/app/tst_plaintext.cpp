// SPDX-License-Identifier: GPL-3.0-or-later
// Names from a harness file are shown as typed, never as HTML; and saving over a file another
// program changed asks first.
#include "Autosave.h"
#include "Document.h"
#include "commands/HarnessCommands.h"
#include "io/TbhFile.h"
#include "ui/MainWindow.h"
#include "ui/PlainText.h"
#include "ui/theme/Theme.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolTip>
#include <QVBoxLayout>

using namespace tbh;
using namespace tbh::app;
using namespace Qt::StringLiterals;

namespace {
const QString kMarkup = u"<b>J1</b><img src=\"file:///nowhere.png\">"_s;
}

class TestPlainText : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(u"tbh-tests"_s);
        QCoreApplication::setApplicationName(u"tst_plaintext"_s);
        QDir(Autosave::recoveryDirectory()).removeRecursively();
        installPlainText(*qApp);
    }

    void labels()
    {
        QWidget window;
        auto *layout = new QVBoxLayout(&window);
        auto *plain = new QLabel(kMarkup, &window);
        auto *rich = new QLabel(u"<b>Note</b>"_s, &window);
        rich->setTextFormat(Qt::RichText);
        layout->addWidget(plain);
        layout->addWidget(rich);
        window.show();
        QCOMPARE(plain->textFormat(), Qt::PlainText);
        QCOMPARE(rich->textFormat(), Qt::RichText); // asked for
        // Added to a window that is already open.
        auto *later = new QLabel(kMarkup, &window);
        layout->addWidget(later);
        later->show();
        QCOMPARE(later->textFormat(), Qt::PlainText);
    }

    void messageBox()
    {
        QMessageBox box(QMessageBox::Warning, u"Title"_s, kMarkup);
        box.setInformativeText(kMarkup);
        box.show();
        int texts = 0;
        for (const QLabel *label : box.findChildren<QLabel *>()) {
            if (label->text() == kMarkup) {
                ++texts;
                QCOMPARE(label->textFormat(), Qt::PlainText);
            }
        }
        QCOMPARE(texts, 2);
    }

    void toolTip()
    {
        QWidget window;
        window.resize(200, 100);
        window.show();
        QToolTip::showText(window.mapToGlobal(QPoint(10, 10)), kMarkup, &window);
        const QLabel *tip = nullptr;
        for (const QWidget *w : QApplication::topLevelWidgets()) {
            if (w->inherits("QTipLabel"))
                tip = qobject_cast<const QLabel *>(w);
        }
        QVERIFY(tip);
        QCOMPARE(tip->text(), kMarkup);
        QCOMPARE(tip->textFormat(), Qt::PlainText);
        QToolTip::hideText();
    }

    void changedOnDisk()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(u"a.tbh"_s);
        Harness harness;
        harness.info.name = u"First"_s;
        QString error;
        QVERIFY(io::writeTbhFile(path, harness, &error));

        Document document;
        QVERIFY(!document.changedOnDisk()); // no file
        QVERIFY(document.open(path, &error));
        QVERIFY(!document.changedOnDisk());
        harness.info.name = u"Someone else's"_s;
        QVERIFY(io::writeTbhFile(path, harness, &error));
        QVERIFY(document.changedOnDisk());
        QVERIFY(document.saveAs(path, &error));
        QVERIFY(!document.changedOnDisk());
        QVERIFY(QFile::remove(path));
        QVERIFY(!document.changedOnDisk()); // nothing to lose
    }

    void savingOverAChangedFileAsks()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(u"a.tbh"_s);
        Harness harness;
        harness.info.name = u"First"_s;
        QString error;
        QVERIFY(io::writeTbhFile(path, harness, &error));
        Theme theme;
        MainWindow window(&theme);
        window.show();
        QVERIFY(window.openFile(path));
        harness.info.name = u"Someone else's"_s;
        QVERIFY(io::writeTbhFile(path, harness, &error));

        QAction *save = nullptr;
        for (QAction *action : window.findChildren<QAction *>()) {
            if (action->shortcut() == QKeySequence(QKeySequence::Save))
                save = action;
        }
        QVERIFY(save);
        int asked = 0;
        const auto answer = [&](QMessageBox::StandardButton button) {
            QTimer::singleShot(0, &window, [&asked, button] {
                if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                    ++asked;
                    box->button(button)->click();
                }
            });
        };
        answer(QMessageBox::No);
        save->trigger();
        QCOMPARE(asked, 1);
        QCOMPARE(io::readTbhFile(path, &error)->info.name, u"Someone else's"_s);
        answer(QMessageBox::Yes);
        save->trigger();
        QCOMPARE(asked, 2);
        QCOMPARE(io::readTbhFile(path, &error)->info.name, u"First"_s);
        save->trigger(); // its own version now: no question
        QCOMPARE(asked, 2);
    }
};

QTEST_MAIN(TestPlainText)
#include "tst_plaintext.moc"
