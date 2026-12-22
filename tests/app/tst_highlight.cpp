// SPDX-License-Identifier: GPL-3.0-or-later
#include "calc/PartFit.h"
#include "../core/SampleHarness.h"
#include "Autosave.h"
#include "Document.h"
#include "Highlighter.h"
#include "LibraryStore.h"
#include "SelectionModel.h"
#include "Translations.h"
#include "calc/Bundle.h"
#include "commands/EntityCommands.h"
#include "layout/LayoutScene.h"
#include "layout/LayoutView.h"
#include "schematic/SchematicScene.h"
#include "schematic/SchematicView.h"
#include "io/TbhFile.h"
#include "ui/LibraryDialog.h"
#include "ui/LibraryPartsPages.h"
#include "ui/MainWindow.h"
#include "ui/theme/Theme.h"
#include "ui/properties/ConnectorPanel.h"
#include "ui/properties/LayoutPanels.h"
#include "ui/properties/PropertiesPanel.h"

#include <QComboBox>
#include <QCompleter>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QSettings>
#include <QSignalSpy>
#include <QSplitter>
#include <QStandardItemModel>
#include <QToolBar>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QApplication>
#include <QMessageBox>
#include <QPushButton>
#include <QUndoStack>
#include <QTabWidget>
#include <QTest>
#include <QTimer>

using namespace tbh;
using namespace tbh::app;
using namespace tbh::testing;

namespace {

Library testLibrary()
{
    Library lib;
    lib.wireTypes = {WireType{u"gxl"_s, u"GXL"_s,
                              {{Gauge{18, GaugeSystem::Awg}, 2.0}, {Gauge{20, GaugeSystem::Awg}, 1.5},
                               {Gauge{10, GaugeSystem::Awg}, 4.0}},
                              true, {}}};
    lib.sleevings = {Sleeving{u"pet-3"_s, u"PET"_s, SleevingKind::Braided, u"1/8 in"_s, 3.2, std::nullopt, true, {}},
                     Sleeving{u"pet-6"_s, u"PET"_s, SleevingKind::Braided, u"1/4 in"_s, 6.4, std::nullopt, true, {}},
                     Sleeving{u"pet-9"_s, u"PET"_s, SleevingKind::Braided, u"3/8 in"_s, 9.5, std::nullopt, true, {}}};
    return lib;
}

// sample() with w1, w2, w4 typed GXL (2.0, 2.0, 1.5 mm): seg1 bundle 3.8266 mm.
Harness typedSample()
{
    Harness h = sample();
    h.info.units = Units::Millimeters;
    for (Wire &w : h.wires) {
        if (w.id == u"w1"_s || w.id == u"w2"_s || w.id == u"w4"_s) {
            w.wireTypeId = u"gxl"_s;
            w.gauge = Gauge{w.id == u"w4"_s ? 20.0 : 18.0, GaugeSystem::Awg};
        }
    }
    return h;
}

QString labelContaining(QWidget *root, const QString &needle)
{
    for (QLabel *label : root->findChildren<QLabel *>()) {
        if (label->text().contains(needle))
            return label->text();
    }
    return {};
}

} // namespace

class TestHighlight : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(u"tbh-tests"_s);
        QCoreApplication::setApplicationName(u"tst_highlight"_s);
        QSettings().clear();
        QDir(Autosave::recoveryDirectory()).removeRecursively(); // no recovery prompt
        QFile::remove(libraryStore::userLibraryPath());
    }

    void highlightDimsBothViews()
    {
        Document document;
        SelectionModel selection(document.model());
        SchematicView schematic(&document, &selection);
        LayoutView layout(&document, &selection);
        Highlighter highlighter(document.model(), &selection);
        QObject::connect(&highlighter, &Highlighter::changed, [&] {
            schematic.schematicScene()->setHighlight(highlighter.current());
            layout.layoutScene()->setHighlight(highlighter.current());
        });
        document.model()->reset(sample());

        Selection s;
        s.connectors.insert(u"sensor"_s);
        selection.setSelection(s);
        QTRY_VERIFY(highlighter.current().has_value());
        SchematicScene *sc = schematic.schematicScene();
        LayoutScene *ls = layout.layoutScene();
        // Related: ECU, sensor, w1, w4, seg1, seg2. Unrelated: lamp, splice, w2, seg3.
        QCOMPARE(sc->connectorItem(u"ecu"_s)->opacity(), 1.0);
        QVERIFY(sc->connectorItem(u"lamp"_s)->opacity() < 0.5);
        QCOMPARE(sc->wireItem(u"w1"_s)->opacity(), 1.0);
        QVERIFY(sc->wireItem(u"w2"_s)->opacity() < 0.5);
        QVERIFY(sc->spliceItem(u"sp"_s)->opacity() < 0.5);
        QCOMPARE(ls->segmentItem(u"seg2"_s)->opacity(), 1.0);
        QVERIFY(ls->segmentItem(u"seg3"_s)->opacity() < 0.5);
        QVERIFY(ls->nodeItem(u"n4"_s)->opacity() < 0.5);

        // Selecting a layout segment highlights its wires in the schematic.
        Selection seg;
        seg.layoutSegments.insert(u"seg3"_s);
        selection.setSelection(seg);
        QTRY_COMPARE(sc->wireItem(u"w2"_s)->opacity(), 1.0);
        QVERIFY(sc->wireItem(u"w1"_s)->opacity() < 0.5);

        // Turning highlight off, or clearing the selection, restores everything.
        highlighter.setEnabled(false);
        QCOMPARE(sc->wireItem(u"w1"_s)->opacity(), 1.0);
        highlighter.setEnabled(true);
        QTRY_VERIFY(sc->wireItem(u"w1"_s)->opacity() < 0.5);
        selection.setSelection({});
        QTRY_COMPARE(sc->wireItem(u"w1"_s)->opacity(), 1.0);
        QCOMPARE(ls->segmentItem(u"seg3"_s)->opacity(), 1.0);
    }

    void splitViewShowsBothEditors()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(u"split.tbh"_s);
        QVERIFY(io::writeTbhFile(file, typedSample(), nullptr));
        Theme theme;
        MainWindow window(&theme);
        window.show();
        QVERIFY(window.openFile(file));
        auto *tabs = window.findChild<QTabWidget *>();
        auto *schematic = window.findChild<SchematicView *>();
        auto *layout = window.findChild<LayoutView *>();
        auto *split = window.findChild<QAction *>(u"splitViewAction"_s);
        auto *stacked = window.findChild<QAction *>(u"splitStackedAction"_s);
        QVERIFY(split && stacked);

        // Off by default: Schematic, Layout, BOM tabs.
        QVERIFY(!split->isChecked());
        QCOMPARE(tabs->count(), 3);

        split->trigger();
        QCOMPARE(tabs->count(), 2); // "Schematic + Layout", BOM
        auto *splitter = qobject_cast<QSplitter *>(tabs->currentWidget());
        QVERIFY(splitter);
        QCOMPARE(splitter->orientation(), Qt::Horizontal);
        QVERIFY(splitter->isAncestorOf(schematic) && splitter->isAncestorOf(layout));
        QVERIFY(schematic->isVisible() && layout->isVisible());
        for (QToolBar *bar : window.findChildren<QToolBar *>())
            QVERIFY(bar->isVisible());
        QVERIFY(QSettings().value(u"view/split"_s).toBool());
        // Opens about 50/50.
        QTRY_VERIFY(std::abs(splitter->sizes().at(0) - splitter->sizes().at(1)) <= splitter->handleWidth() + 2);
        // Screenshot of the split view and its corner button, light then dark.
        if (const QString out = qEnvironmentVariable("TBH_SCREENSHOT_DIR"); !out.isEmpty()) {
            window.grab().save(out + u"/split-light.png"_s);
            theme.setMode(Theme::Mode::Dark);
            QTest::qWait(20);
            window.grab().save(out + u"/split-dark.png"_s);
            split->setChecked(false);
            QTest::qWait(20);
            window.grab().save(out + u"/split-off-dark.png"_s);
            theme.setMode(Theme::Mode::Light);
            QTest::qWait(20);
            window.grab().save(out + u"/split-off-light.png"_s);
            split->setChecked(true);
            theme.setMode(Theme::Mode::System);
        }

        // One selection highlights in both visible editors.
        Selection s;
        s.connectors.insert(u"sensor"_s);
        window.findChild<SelectionModel *>()->setSelection(s);
        QTRY_VERIFY(schematic->schematicScene()->connectorItem(u"lamp"_s)->opacity() < 0.5);
        QVERIFY(layout->layoutScene()->segmentItem(u"seg3"_s)->opacity() < 0.5);

        // Menu Delete acts on the editor that last had focus: the layout here.
        Selection seg;
        seg.layoutSegments.insert(u"seg3"_s);
        window.findChild<SelectionModel *>()->setSelection(seg);
        layout->setFocus();
        QTRY_VERIFY(layout->hasFocus());
        const auto segments = window.findChild<Document *>()->model()->harness().layoutSegments.size();
        QAction *del = nullptr;
        for (QAction *action : window.findChildren<QAction *>())
            if (action->text() == u"&Delete"_s)
                del = action;
        QVERIFY(del);
        del->trigger();
        QCOMPARE(window.findChild<Document *>()->model()->harness().layoutSegments.size(), segments - 1);

        stacked->trigger();
        QCOMPARE(splitter->orientation(), Qt::Vertical);

        // Back to tabs; the layout stays the shown editor.
        split->trigger();
        QCOMPARE(tabs->count(), 3);
        QVERIFY(tabs->currentWidget()->isAncestorOf(layout));
        QSettings().clear();
    }

    void clickingPinNarrowsSelection()
    {
        Document document;
        SelectionModel selection(document.model());
        SchematicView view(&document, &selection);
        view.resize(1200, 800);
        view.show();
        Harness h = sample();
        h.schematic.placements[u"ecu"_s] = SchematicPlacement{QPointF(0, 0), false, 0, {}};
        document.model()->reset(h);
        QTest::qWait(1);
        view.resetTransform();
        view.centerOn(150, 100);
        ConnectorItem *ecu = view.schematicScene()->connectorItem(u"ecu"_s);
        QTest::mouseClick(view.viewport(), Qt::LeftButton, {},
                          view.mapFromScene(ecu->mapToScene(ecu->circuitCellRect(1).center())));
        QCOMPARE(selection.selection().pins, (QSet<QString>{u"ecu/ecu2"_s}));
        QCOMPARE(selection.selection().connectors, (QSet<QString>{u"ecu"_s}));
    }

    // M4 acceptance: sleeving recommendation updates live when gauges change.
    void sleevingRecommendationUpdatesLive()
    {
        Document document;
        document.model()->setUserLibrary(testLibrary());
        document.model()->reset(typedSample());
        SegmentPanel panel(&document);
        panel.show();
        panel.setSegment(u"seg1"_s);
        // seg1: D = 3.8266 mm, needs 4.21 mm with 10 % margin -> PET is the only family.
        QVERIFY2(labelContaining(&panel, u"Recommended: 1/4 in"_s).size() > 0,
                 qPrintable(labelContaining(&panel, u"Recommended"_s)));
        QVERIFY(!labelContaining(&panel, u"Ø 3.8 mm"_s).isEmpty());

        // w4 to 10 AWG (4.0 mm): sum 4 + 4 + 16 = 24; / 0.7 = 34.2857; D = 5.8554 mm;
        // needs 6.441 mm -> 3/8 in (9.5) since 1/4 in (6.4) is now too small.
        Wire w4 = *document.model()->find<Wire>(u"w4"_s);
        w4.gauge = Gauge{10, GaugeSystem::Awg};
        document.undoStack()->push(new UpdateEntityCommand<Wire>(document.model(), w4, u"gauge"_s));
        QVERIFY(!labelContaining(&panel, u"Recommended: 3/8 in"_s).isEmpty());
        QVERIFY(!labelContaining(&panel, u"Ø 5.9 mm"_s).isEmpty());

        // Assign 1/4 in and see it reported as too small.
        LayoutSegment seg = *document.model()->find<LayoutSegment>(u"seg1"_s);
        seg.sleevingId = u"pet-6"_s;
        document.undoStack()->push(new UpdateEntityCommand<LayoutSegment>(document.model(), seg, u"sleeve"_s));
        QVERIFY(!labelContaining(&panel, u"too small"_s).isEmpty());
        // Undoing the gauge change makes it fit again.
        document.undoStack()->undo();
        document.undoStack()->undo();
        Wire back = *document.model()->find<Wire>(u"w4"_s);
        QCOMPARE(back.gauge.value, 20.0);
        document.undoStack()->push(new UpdateEntityCommand<LayoutSegment>(document.model(), seg, u"sleeve"_s));
        QVERIFY(!labelContaining(&panel, u"fits"_s).isEmpty());
    }

    // Hands-on request: several segments selected (a branch split by splices) take one
    // sleeving together, as one undo step, sized for the largest bundle.
    void sleevingForSeveralSegments()
    {
        installTranslators(*QCoreApplication::instance()); // English plural forms
        Document document;
        document.model()->setUserLibrary(testLibrary());
        document.model()->reset(typedSample());
        SelectionModel selection(document.model());
        PropertiesPanel properties(&document, &selection);
        properties.show();
        // seg1 (ECU - branch n2, 300 mm): w1, w2, w4, D = 3.8266 mm. seg2 (n2 - sensor, 450 mm):
        // w1 (2.0) and w4 (1.5): sqrt((4 + 2.25) / 0.7) = 2.988 mm. A rubber band also picks up
        // the branch point between them.
        Selection s;
        s.layoutSegments = {u"seg1"_s, u"seg2"_s};
        s.layoutNodes = {u"n2"_s};
        selection.setSelection(s);
        auto *panel = qobject_cast<SegmentsSleevingPanel *>(properties.currentWidget());
        QVERIFY(panel);
        QVERIFY2(!labelContaining(panel, u"2 segments selected, 750"_s).isEmpty(),
                 qPrintable(labelContaining(panel, u"selected"_s)));
        QVERIFY(!labelContaining(panel, u"Largest bundle: Ø 3.8 mm (ECU to branch point)"_s).isEmpty());
        // Needs 3.8266 * 1.1 = 4.21 mm inside: 1/4 in (6.4).
        QVERIFY(!labelContaining(panel, u"Recommended for the largest bundle: 1/4 in"_s).isEmpty());

        const int undoBase = document.undoStack()->count();
        auto sleevingOf = [&](const QString &id) { return document.model()->find<LayoutSegment>(id)->sleevingId; };
        panel->findChild<QPushButton *>(u"segmentsUseRecommended"_s)->click();
        QCOMPARE(sleevingOf(u"seg1"_s), u"pet-6"_s);
        QCOMPARE(sleevingOf(u"seg2"_s), u"pet-6"_s);
        QCOMPARE(sleevingOf(u"seg3"_s), QString()); // not selected
        QCOMPARE(document.undoStack()->count(), undoBase + 1);
        QVERIFY(!labelContaining(panel, u"fits every selected segment"_s).isEmpty());
        if (const QString out = qEnvironmentVariable("TBH_SCREENSHOT_DIR"); !out.isEmpty()) {
            properties.resize(380, 520);
            properties.grab().save(out + u"/segments-sleeving-panel.png"_s);
        }
        document.undoStack()->undo();
        QCOMPARE(sleevingOf(u"seg1"_s), QString());
        QCOMPARE(sleevingOf(u"seg2"_s), QString());

        // Different sleeving on each: said so; a size from the list sets it on both.
        LayoutSegment seg1 = *document.model()->find<LayoutSegment>(u"seg1"_s);
        seg1.sleevingId = u"pet-9"_s;
        document.undoStack()->push(new UpdateEntityCommand<LayoutSegment>(document.model(), seg1, u"sleeve"_s));
        QVERIFY(!labelContaining(panel, u"different sleeving"_s).isEmpty());
        auto *size = panel->findChild<QComboBox *>(u"segmentsSleevingSize"_s);
        size->setCurrentIndex(size->findData(u"pet-3"_s));
        emit size->activated(size->currentIndex());
        QCOMPARE(sleevingOf(u"seg1"_s), u"pet-3"_s);
        QCOMPARE(sleevingOf(u"seg2"_s), u"pet-3"_s);
        QVERIFY(!panel->findChild<QLabel *>(u"segmentsMixed"_s)->isVisible());
        // 1/8 in (3.2) is too small for both: seg1 needs 4.21, seg2 2.988 * 1.1 = 3.29.
        QVERIFY2(!labelContaining(panel, u"too small for 2 of the segments"_s).isEmpty(),
                 qPrintable(labelContaining(panel, u"Assigned"_s)));

        // Type None removes it from both.
        auto *family = panel->findChild<QComboBox *>(u"segmentsSleevingFamily"_s);
        family->setCurrentIndex(family->findData(QString()));
        emit family->activated(family->currentIndex());
        QCOMPARE(sleevingOf(u"seg1"_s), QString());
        QCOMPARE(sleevingOf(u"seg2"_s), QString());

        // One segment selected: its own panel, as before.
        s.layoutNodes.clear();
        s.layoutSegments = {u"seg1"_s};
        selection.setSelection(s);
        QVERIFY(qobject_cast<SegmentPanel *>(properties.currentWidget()));
    }

    void protectionLayersInSegmentPanel()
    {
        auto named = [](QWidget *parent, const QString &name) -> QWidget * {
            for (QWidget *w : parent->findChildren<QWidget *>()) {
                if (w->accessibleName() == name)
                    return w;
            }
            return nullptr;
        };
        Document document;
        document.model()->setUserLibrary(testLibrary());
        document.model()->reset(typedSample());
        Harness h = document.model()->harness();
        h.info.units = Units::Millimeters;
        document.model()->reset(h);
        SegmentPanel panel(&document);
        panel.resize(380, 900);
        panel.show();
        panel.setSegment(u"seg1"_s);
        auto *list = qobject_cast<QListWidget *>(named(&panel, u"Protection layers"_s));
        auto *sleeving = qobject_cast<QComboBox *>(named(&panel, u"Layer sleeving"_s));
        auto *from = qobject_cast<QComboBox *>(named(&panel, u"Layer measured from"_s));
        auto *length = qobject_cast<QLineEdit *>(named(&panel, u"Layer covered length"_s));
        auto *cut = qobject_cast<QLineEdit *>(named(&panel, u"Layer cut length"_s));
        auto *reason = qobject_cast<QLineEdit *>(named(&panel, u"Why the cut length differs"_s));
        QVERIFY(list && sleeving && from && length && cut && reason);
        QVERIFY(list->isHidden());

        auto *add = [&]() -> QPushButton * {
            for (QPushButton *b : panel.findChildren<QPushButton *>())
                if (b->text() == u"Add Layer"_s)
                    return b;
            return nullptr;
        }();
        QVERIFY(add);
        add->click();
        const auto layers = [&] { return document.model()->find<LayoutSegment>(u"seg1"_s)->protectionLayers; };
        QCOMPARE(layers().size(), size_t(1));
        QCOMPARE(list->count(), 1);
        sleeving->setCurrentIndex(sleeving->findData(u"pet-6"_s));
        emit sleeving->activated(sleeving->currentIndex());
        from->setCurrentIndex(1);
        emit from->activated(1);
        length->setText(u"120"_s);
        emit length->editingFinished();
        cut->setText(u"130"_s);
        emit cut->editingFinished();
        reason->setText(u"overlap at the branch"_s);
        emit reason->editingFinished();
        const ProtectionLayer layer = layers().front();
        QCOMPARE(layer.sleevingId, u"pet-6"_s);
        QVERIFY(layer.fromNodeB);
        QCOMPARE(layer.lengthMm, std::optional(120.0));
        QCOMPARE(layer.cutLengthMm, std::optional(130.0));
        QCOMPARE(layer.cutLengthReason, u"overlap at the branch"_s);
        // seg1's bundle is 3.8266 mm: PET 1/4 (6.4) fits over it.
        QVERIFY(!labelContaining(&panel, u"Fits over 3.8"_s).isEmpty());
        QVERIFY(!labelContaining(&panel, u"Cut length: 130"_s).isEmpty());
        length->setText(u"long"_s); // not a length: kept as it was
        emit length->editingFinished();
        QCOMPARE(layers().front().lengthMm, std::optional(120.0));
        QCOMPARE(length->text(), u"120"_s);

        const QString out = qEnvironmentVariable("TBH_SCREENSHOT_DIR");
        if (!out.isEmpty())
            panel.grab().save(out + u"/segment-layers.png"_s);

        // Each step undoes on its own, back to no layers.
        QUndoStack *stack = document.undoStack();
        for (int i = 0; i < 6; ++i)
            stack->undo();
        QVERIFY(layers().empty());
        QVERIFY(list->isHidden());
    }

    void saveEmbedsUsedLibraryEntries()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(u"embedded.tbh"_s);
        Document author;
        author.model()->setUserLibrary(testLibrary());
        Harness h = typedSample();
        h.layoutSegments[1].sleevingId = u"pet-9"_s;
        author.model()->reset(h);
        QString error;
        QVERIFY2(author.saveAs(path, &error), qPrintable(error));

        // Another machine with an empty library still resolves the parts.
        Document reader;
        QVERIFY2(reader.open(path, &error), qPrintable(error));
        const Library &lib = reader.model()->library();
        QVERIFY(lib.wireType(u"gxl"_s));
        QVERIFY(lib.sleeving(u"pet-9"_s));
        QVERIFY(!lib.sleeving(u"pet-3"_s)); // unused entries are not embedded
        const Harness &loaded = reader.model()->harness();
        const auto usage = calc::wiresBySegment(loaded, calc::LayoutGraph(loaded));
        QVERIFY(std::abs(calc::bundleDiameter(loaded, lib, usage.value(u"seg1"_s)).diameterMm - 3.826599) < 1e-6);
    }

    void libraryDialogClearsApproximateOnEdit()
    {
        Library lib = testLibrary();
        lib.wireTypes.push_back(WireType{u"txl"_s, u"TXL"_s, {{Gauge{18, GaugeSystem::Awg}, 1.57}}, true, {}});
        LibraryDialog dialog(lib);
        auto named = [](QWidget *parent, const QString &name) -> QWidget * {
            for (QWidget *w : parent->findChildren<QWidget *>()) {
                if (w->accessibleName() == name)
                    return w;
            }
            return nullptr;
        };
        auto *types = qobject_cast<QListWidget *>(named(&dialog, u"Wire types"_s));
        auto *ods = qobject_cast<QTableWidget *>(named(&dialog, u"Outer diameters by gauge"_s));
        QVERIFY(types && ods);
        types->setCurrentRow(1); // TXL
        QCOMPARE(ods->rowCount(), 1);
        ods->item(0, 2)->setText(u"1.60"_s);
        dialog.accept();
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        QCOMPARE(dialog.library().wireType(u"txl"_s)->outerDiameters[0].odMm, 1.60);
        QVERIFY(!dialog.library().wireType(u"txl"_s)->approximate); // edited
        QVERIFY(dialog.library().wireType(u"gxl"_s)->approximate);  // untouched
        QVERIFY(dialog.library().sleeving(u"pet-3"_s)->approximate);

        // Invalid input keeps the dialog open.
        LibraryDialog bad(lib);
        auto *badOds = qobject_cast<QTableWidget *>(named(&bad, u"Outer diameters by gauge"_s));
        badOds->item(0, 2)->setText(u"-1"_s);
        QTimer::singleShot(0, [] {
            for (QWidget *w : QApplication::topLevelWidgets()) {
                if (auto *box = qobject_cast<QMessageBox *>(w))
                    box->accept();
            }
        });
        bad.accept();
        QCOMPARE(bad.result(), int(QDialog::Rejected));
    }

    // Splice covering (Phase 12, Dale): the Sleeving tab has an "Adhesive-lined" check box
    // column; ticking it marks the entry (and makes it the user's: no longer approximate).
    void libraryDialogAdhesiveLined()
    {
        Library lib = testLibrary();
        lib.sleevings.push_back(Sleeving{u"hs-3"_s, u"Shrink"_s, SleevingKind::HeatShrink, u"1/8 in"_s, 3.2, 1.6, true, {}});
        LibraryDialog dialog(lib);
        QTableWidget *table = nullptr;
        for (QTableWidget *t : dialog.findChildren<QTableWidget *>())
            if (t->accessibleName() == u"Sleeving catalog"_s)
                table = t;
        QVERIFY(table);
        int column = -1;
        for (int c = 0; c < table->columnCount(); ++c)
            if (table->horizontalHeaderItem(c)->text() == u"Adhesive-lined"_s)
                column = c;
        QVERIFY(column >= 0);
        const int row = table->rowCount() - 1; // hs-3
        QCOMPARE(table->item(row, column)->checkState(), Qt::Unchecked);
        table->item(row, column)->setCheckState(Qt::Checked);
        dialog.accept();
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        QVERIFY(dialog.library().sleeving(u"hs-3"_s)->adhesiveLined);
        QVERIFY(!dialog.library().sleeving(u"hs-3"_s)->approximate); // edited
        QVERIFY(!dialog.library().sleeving(u"pet-3"_s)->adhesiveLined);
        QVERIFY(dialog.library().sleeving(u"pet-3"_s)->approximate); // untouched

        // An adhesive-lined entry opens ticked.
        LibraryDialog again(dialog.library());
        for (QTableWidget *t : again.findChildren<QTableWidget *>())
            if (t->accessibleName() == u"Sleeving catalog"_s)
                QCOMPARE(t->item(t->rowCount() - 1, column)->checkState(), Qt::Checked);
    }

    // #8: the housing editor's Accessories field reads and writes the housing's accessories;
    // text it cannot read keeps the dialog open.
    void libraryDialogHousingAccessories()
    {
        Library lib = testLibrary();
        ConnectorPart housing;
        housing.partNumber = u"DT06-2S"_s;
        housing.cavityLabels = {u"1"_s, u"2"_s};
        housing.accessories = {HousingAccessory{u"Wedgelock"_s, u"W2S"_s, 1}};
        lib.connectorParts = {housing};
        auto field = [](QWidget *dialog) {
            for (QLineEdit *edit : dialog->findChildren<QLineEdit *>()) {
                if (edit->accessibleName() == u"Housing accessories"_s)
                    return edit;
            }
            return static_cast<QLineEdit *>(nullptr);
        };
        auto selectHousing = [](QWidget *dialog) {
            for (QListWidget *list : dialog->findChildren<QListWidget *>()) {
                if (list->accessibleName() == u"Connector housings"_s)
                    list->setCurrentRow(0);
            }
        };
        LibraryDialog dialog(lib);
        selectHousing(&dialog);
        QLineEdit *accessories = field(&dialog);
        QVERIFY(accessories);
        QCOMPARE(accessories->text(), u"Wedgelock: W2S"_s);
        accessories->setText(u"Wedgelock: W2S; TPA: T1 x2"_s);
        dialog.accept();
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        QCOMPARE(dialog.library().connectorPart(u"DT06-2S"_s)->accessories,
                 (std::vector<HousingAccessory>{HousingAccessory{u"Wedgelock"_s, u"W2S"_s, 1},
                                                HousingAccessory{u"TPA"_s, u"T1"_s, 2}}));

        LibraryDialog bad(lib);
        selectHousing(&bad);
        field(&bad)->setText(u"just a part number"_s);
        QTimer::singleShot(0, [] {
            for (QWidget *w : QApplication::topLevelWidgets()) {
                if (auto *box = qobject_cast<QMessageBox *>(w))
                    box->accept();
            }
        });
        bad.accept();
        QCOMPARE(bad.result(), int(QDialog::Rejected));
    }

    // Hands-on request: fixed-size braid (nylon multifilament) is a choice in the sleeving
    // kind list, next to expandable braid.
    void libraryDialogNonExpandingBraid()
    {
        LibraryDialog dialog(testLibrary());
        QTableWidget *sleevings = nullptr;
        for (QTableWidget *table : dialog.findChildren<QTableWidget *>()) {
            if (table->accessibleName() == u"Sleeving catalog"_s)
                sleevings = table;
        }
        QVERIFY(sleevings);
        QCOMPARE(sleevings->item(1, 2)->text(), u"1/4 in"_s); // pet-6
        auto *kind = qobject_cast<QComboBox *>(sleevings->cellWidget(1, 1));
        QVERIFY(kind);
        QStringList kinds;
        for (int i = 0; i < kind->count(); ++i)
            kinds << kind->itemText(i);
        QCOMPARE(kinds, (QStringList{u"Braided, expanding"_s, u"Braided, non-expanding"_s, u"Split loom"_s,
                                     u"Heat shrink"_s, u"Other"_s}));
        QCOMPARE(kind->currentText(), u"Braided, expanding"_s);
        kind->setCurrentIndex(kind->findData(int(SleevingKind::NonExpandingBraid)));
        if (const QString out = qEnvironmentVariable("TBH_SCREENSHOT_DIR"); !out.isEmpty()) {
            for (QTabWidget *tabs : dialog.findChildren<QTabWidget *>())
                tabs->setCurrentWidget(sleevings->parentWidget());
            dialog.resize(900, 450);
            dialog.show();
            QTest::qWait(20);
            dialog.grab().save(out + u"/library-nonexpanding.png"_s);
        }
        dialog.accept();
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        QCOMPARE(dialog.library().sleeving(u"pet-6"_s)->kind, SleevingKind::NonExpandingBraid);
        QCOMPARE(dialog.library().sleeving(u"pet-3"_s)->kind, SleevingKind::Braided);
        // And it shows as such when the library is opened again.
        LibraryDialog again(dialog.library());
        for (QTableWidget *table : again.findChildren<QTableWidget *>()) {
            if (table->accessibleName() == u"Sleeving catalog"_s)
                QCOMPARE(qobject_cast<QComboBox *>(table->cellWidget(1, 1))->currentText(),
                         u"Braided, non-expanding"_s);
        }
    }

    void screenshots()
    {
        const QString out = qEnvironmentVariable("TBH_SCREENSHOT_DIR");
        if (out.isEmpty())
            QSKIP("TBH_SCREENSHOT_DIR not set");
        QVERIFY(libraryStore::saveUserLibrary(libraryStore::defaultLibrary(), nullptr));
        Harness h = typedSample();
        for (Wire &w : h.wires)
            if (w.wireTypeId == u"gxl"_s)
                w.wireTypeId = u"seed-gxl"_s;
        h.schematic.placements[u"ecu"_s] = SchematicPlacement{QPointF(0, 0), false, 0, {}};
        h.schematic.placements[u"sensor"_s] = SchematicPlacement{QPointF(600, 0), false, 0, {}};
        h.schematic.placements[u"lamp"_s] = SchematicPlacement{QPointF(600, 200), false, 0, {}};
        h.schematic.placements[u"sp"_s] = SchematicPlacement{QPointF(400, 300), false, 0, {}};
        h.layoutNodes[1].position = QPointF(300, 0);
        h.layoutNodes[2].position = QPointF(600, 0);
        h.layoutNodes[3].position = QPointF(300, 200);
        h.layoutNodes[4].position = QPointF(550, 200);
        const QString file = out + u"/m4.tbh"_s;
        QVERIFY(io::writeTbhFile(file, h, nullptr));
        Theme theme;
        MainWindow window(&theme);
        window.resize(1500, 900);
        window.show();
        QVERIFY(window.openFile(file));
        auto *selection = window.findChild<SelectionModel *>();
        Selection s;
        s.connectors.insert(u"sensor"_s);
        selection->setSelection(s);
        QTest::qWait(20);
        auto *schematic = window.findChild<SchematicView *>();
        schematic->resetTransform();
        schematic->centerOn(450, 150);
        window.grab().save(out + u"/m4-highlight-schematic.png"_s);
        window.findChild<QTabWidget *>()->setCurrentIndex(1);
        QTest::qWait(20);
        window.findChild<LayoutView *>()->zoomToFit();
        window.grab().save(out + u"/m4-highlight-layout.png"_s);
        Selection seg;
        seg.layoutSegments.insert(u"seg1"_s);
        selection->setSelection(seg);
        QTest::qWait(20);
        window.grab().save(out + u"/m4-segment.png"_s);

        // Twisted cables: a pair and a shielded five-wire cable, on both views.
        {
            Harness tw;
            tw.connectors = {testing::connector(u"j1"_s, 8), testing::connector(u"j2"_s, 8)};
            const QString colors[] = {u"RED"_s, u"BLK"_s, u"GRN"_s, u"WHT"_s, u"BLU"_s, u"YEL"_s, u"ORN"_s, u"BRN"_s};
            for (int i = 1; i <= 8; ++i) {
                Wire w = testing::wire(u"t%1"_s.arg(i), PinRef{u"j1"_s, u"j1%1"_s.arg(i)}, PinRef{u"j2"_s, u"j2%1"_s.arg(i)});
                w.baseColor = colors[i - 1];
                tw.wires.push_back(w);
            }
            tw.wires[1].stripeColor = u"WHT"_s;
            tw.cables = {testing::cable(u"c1"_s, u"TP1"_s, {u"t1"_s, u"t2"_s}),
                         testing::cable(u"c2"_s, u"CAN"_s, {u"t3"_s, u"t4"_s, u"t5"_s, u"t6"_s, u"t7"_s})};
            tw.cables[1].shieldWireId = u"t8"_s;
            tw.schematic.placements[u"j1"_s] = SchematicPlacement{QPointF(0, 0), false, 0, {}};
            tw.schematic.placements[u"j2"_s] = SchematicPlacement{QPointF(500, 0), false, 0, {}};
            tw.layoutNodes = {testing::node(u"n1"_s, LayoutNodeType::Connector, u"j1"_s),
                              testing::node(u"n2"_s, LayoutNodeType::Connector, u"j2"_s)};
            tw.layoutNodes[1].position = QPointF(400, 0);
            tw.layoutSegments = {testing::segment(u"s1"_s, u"n1"_s, u"n2"_s, 1000)};
            const QString twFile = out + u"/twist.tbh"_s;
            QVERIFY(io::writeTbhFile(twFile, tw, nullptr));
            QVERIFY(window.openFile(twFile));
            window.findChild<QTabWidget *>()->setCurrentIndex(0);
            QTest::qWait(20);
            schematic->resetTransform();
            schematic->scale(1.5, 1.5);
            schematic->centerOn(560, 130);
            window.grab().save(out + u"/twist-schematic.png"_s);
            window.findChild<QTabWidget *>()->setCurrentIndex(1);
            QTest::qWait(20);
            auto *layout = window.findChild<LayoutView *>();
            layout->resetTransform();
            layout->scale(4, 4);
            layout->centerOn(200, 0);
            window.grab().save(out + u"/twist-layout.png"_s);
        }
        QFile::remove(libraryStore::userLibraryPath());
    }

    void connectorPartsPages()
    {
        auto named = [](QWidget *parent, const QString &name) -> QWidget * {
            for (QWidget *w : parent->findChildren<QWidget *>()) {
                if (w->accessibleName() == name)
                    return w;
            }
            return nullptr;
        };
        ConnectorPart dt;
        dt.partNumber = u"DT04-2P"_s;
        dt.cavityLabels = {u"1"_s, u"2"_s};
        dt.approximate = true;
        ConnectorPart other;
        other.partNumber = u"X-1"_s;
        other.cavityLabels = {u"1"_s};
        ConnectorPartsPage housings;
        housings.load({dt, other});
        auto *cavities = qobject_cast<QLineEdit *>(named(&housings, u"Cavity labels"_s));
        auto *terminals = qobject_cast<QLineEdit *>(named(&housings, u"Compatible terminals"_s));
        auto *partNumber = qobject_cast<QLineEdit *>(named(&housings, u"Housing part number"_s));
        QVERIFY(cavities && terminals && partNumber);
        QCOMPARE(cavities->text(), u"1, 2"_s); // first housing shown; two labels stay a list
        cavities->setText(u"A1-A3, B1"_s);
        terminals->setText(u"T1, , T2 "_s);
        std::vector<ConnectorPart> stored;
        QString error;
        QVERIFY2(housings.store(&stored, &error), qPrintable(error));
        QCOMPARE(stored[0].cavityLabels, (QStringList{u"A1"_s, u"A2"_s, u"A3"_s, u"B1"_s}));
        QCOMPARE(stored[0].terminals, (QStringList{u"T1"_s, u"T2"_s}));
        QVERIFY(stored[0].approximate); // the dialog decides about the flag
        cavities->setText(u"A1-B3"_s); // a range with two prefixes
        QVERIFY(!housings.store(&stored, &error));
        QVERIFY(!error.isEmpty());
        cavities->setText(u"1-2"_s);
        partNumber->setText(u"X-1"_s); // same as the other housing
        QVERIFY(!housings.store(&stored, &error));
        QVERIFY(error.contains(u"X-1"_s));

        PinPart terminal;
        terminal.partNumber = u"T1"_s;
        terminal.wireMin = Gauge{20, GaugeSystem::Awg};
        terminal.approximate = true;
        PinPartsPage pins;
        pins.load({terminal});
        auto *table = pins.findChild<QTableWidget *>();
        QCOMPARE(table->item(0, PinPartsPage::WireMin)->text(), u"20 AWG"_s);
        table->item(0, PinPartsPage::WireMax)->setText(u"0.5 mm2"_s);
        table->item(0, PinPartsPage::InsulationMax)->setText(u"3.05"_s);
        std::vector<PinPart> storedPins;
        QVERIFY2(pins.store(&storedPins, &error), qPrintable(error));
        QCOMPARE(storedPins[0].wireMax, std::optional<Gauge>(Gauge{0.5, GaugeSystem::Mm2}));
        QCOMPARE(storedPins[0].insulationMaxMm, std::optional<double>(3.05));
        QVERIFY(!storedPins[0].insulationMinMm);
        table->item(0, PinPartsPage::WireMin)->setText(u"thick"_s);
        QVERIFY(!pins.store(&storedPins, &error));
        // A dual rating in one cell: "AWG / mm²", shown the same way when loaded.
        table->item(0, PinPartsPage::WireMin)->setText(u"20 AWG / 0.5 mm2"_s);
        table->item(0, PinPartsPage::WireMax)->setText(u"16 / 1.5 mm²"_s);
        QVERIFY2(pins.store(&storedPins, &error), qPrintable(error));
        QCOMPARE(storedPins[0].wireMin, std::optional<Gauge>(Gauge{20, GaugeSystem::Awg}));
        QCOMPARE(storedPins[0].wireMinMm2, std::optional<double>(0.5));
        QCOMPARE(storedPins[0].wireMax, std::optional<Gauge>(Gauge{16, GaugeSystem::Awg}));
        QCOMPARE(storedPins[0].wireMaxMm2, std::optional<double>(1.5));
        PinPartsPage reloaded;
        reloaded.load(storedPins);
        QCOMPARE(reloaded.findChild<QTableWidget *>()->item(0, PinPartsPage::WireMax)->text(), u"16 AWG / 1.5 mm²"_s);
        table->item(0, PinPartsPage::WireMax)->setText(u"16 AWG / 14 AWG"_s);
        QVERIFY(!pins.store(&storedPins, &error));
        QVERIFY2(error.contains(u"16 AWG / 1.5 mm²"_s), qPrintable(error));
        table->item(0, PinPartsPage::WireMax)->setText(u"0.5 mm2"_s);
        table->item(0, PinPartsPage::WireMin)->setText(u"18"_s); // no unit: AWG
        table->item(0, PinPartsPage::InsulationMin)->setText(u"-1"_s);
        QVERIFY(!pins.store(&storedPins, &error));

        // In the dialog, edited parts lose "approximate"; untouched ones keep it.
        Library lib;
        lib.connectorParts = {dt};
        lib.pinParts = {terminal};
        LibraryDialog dialog(lib);
        auto *dialogPins = qobject_cast<QTableWidget *>(named(&dialog, u"Terminals, seals and plugs"_s));
        QVERIFY(dialogPins);
        dialogPins->item(0, PinPartsPage::Description)->setText(u"checked against drawing"_s);
        dialog.accept();
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        QVERIFY(!dialog.library().pinPart(PinPartKind::Terminal, u"T1"_s)->approximate);
        QVERIFY(dialog.library().connectorPart(u"DT04-2P"_s)->approximate);

        // CSV import adds to the dialog's parts (replacing T1) and reports skipped lines.
        LibraryDialog importing(lib);
        QString summary;
        QVERIFY(importing.importPartsCsv("Type,Part number,Wire from\nterminal,T1,18 AWG\n"
                                         "terminal,T2,20\nrelay,R1,\n",
                                         &summary));
        QVERIFY(summary.contains(u"Line 4"_s));
        auto *importedPins = qobject_cast<QTableWidget *>(named(&importing, u"Terminals, seals and plugs"_s));
        QCOMPARE(importedPins->rowCount(), 2);
        importing.accept();
        QCOMPARE(importing.library().pinPart(PinPartKind::Terminal, u"T1"_s)->wireMin,
                 std::optional<Gauge>(Gauge{18, GaugeSystem::Awg}));
        QVERIFY(!importing.library().pinPart(PinPartKind::Terminal, u"T1"_s)->approximate);
        QVERIFY(importing.library().pinPart(PinPartKind::Terminal, u"T2"_s));
        QVERIFY(!importing.importPartsCsv("nothing here", &summary));

        // Optional look at both tabs with the shipped seed parts.
        const QString out = qEnvironmentVariable("TBH_SCREENSHOT_DIR");
        if (!out.isEmpty()) {
            LibraryDialog seeded(libraryStore::defaultLibrary());
            seeded.resize(1000, 620);
            seeded.show();
            auto *tabs = seeded.findChild<QTabWidget *>();
            tabs->setCurrentIndex(2);
            QTest::qWait(50);
            seeded.grab().save(out + u"/library-connectors.png"_s);
            tabs->setCurrentIndex(3);
            QTest::qWait(50);
            seeded.grab().save(out + u"/library-pin-parts.png"_s);
        }
    }

    void bootPartsPage()
    {
        auto named = [](QWidget *parent, const QString &name) -> QWidget * {
            for (QWidget *w : parent->findChildren<QWidget *>()) {
                if (w->accessibleName() == name)
                    return w;
            }
            return nullptr;
        };
        BootPart boot;
        boot.partNumber = u"B1"_s;
        boot.openings = {BootOpening{u"A"_s, 25.0, 10.0}, BootOpening{u"B"_s, 12.0, 6.0}};
        boot.approximate = true;
        BootPartsPage page;
        page.load({boot});
        auto *openings = qobject_cast<QTableWidget *>(named(&page, u"Boot openings"_s));
        auto *shape = qobject_cast<QComboBox *>(named(&page, u"Boot shape"_s));
        auto *connectors = qobject_cast<QLineEdit *>(named(&page, u"Connectors the boot fits"_s));
        QVERIFY(openings && shape && connectors);
        QCOMPARE(openings->rowCount(), 2);
        QCOMPARE(openings->item(1, 1)->text(), u"12"_s);
        openings->item(1, 2)->setText(u"5.5"_s);
        connectors->setText(u"DT06-4S, , DT06-6S"_s);
        std::vector<BootPart> stored;
        QString error;
        QVERIFY2(page.store(&stored, &error), qPrintable(error));
        QCOMPARE(stored[0].openings[1].recoveredMm, std::optional(5.5));
        QCOMPARE(stored[0].connectors, (QStringList{u"DT06-4S"_s, u"DT06-6S"_s}));
        QVERIFY(stored[0].approximate); // the dialog decides about the flag

        // Picking a Y breakout adds the third opening; back to straight removes it.
        shape->setCurrentIndex(shape->findData(int(BootKind::YBreakout)));
        emit shape->activated(shape->currentIndex());
        QCOMPARE(openings->rowCount(), 3);
        QCOMPARE(openings->item(2, 0)->text(), u"C"_s);
        QVERIFY2(page.store(&stored, &error), qPrintable(error));
        QCOMPARE(stored[0].kind, BootKind::YBreakout);
        shape->setCurrentIndex(shape->findData(int(BootKind::Straight)));
        emit shape->activated(shape->currentIndex());
        QCOMPARE(openings->rowCount(), 2);

        // Invalid entries are refused with the reason.
        openings->item(1, 2)->setText(u"20"_s); // above its expanded 12
        QVERIFY(!page.store(&stored, &error));
        QVERIFY(error.contains(u"recovered"_s));
        openings->item(1, 2)->setText(u"wide"_s);
        QVERIFY(!page.store(&stored, &error));
        openings->item(1, 2)->setText(QString());
        QVERIFY2(page.store(&stored, &error), qPrintable(error));
        QVERIFY(!stored[0].openings[1].recoveredMm);

        // In the dialog an edited boot loses "approximate"; a CSV can add boots.
        Library lib;
        lib.bootParts = {boot};
        LibraryDialog dialog(lib);
        QString summary;
        QVERIFY(dialog.importPartsCsv("Type,Part number,Boot kind,Openings\nboot,B2,90,A 30/12; B 14/5\n",
                                      &summary));
        auto *dialogConnectors = qobject_cast<QLineEdit *>(named(&dialog, u"Connectors the boot fits"_s));
        dialogConnectors->setText(u"DT06-4S"_s); // B1 is shown
        dialog.accept();
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        QVERIFY(!dialog.library().bootPart(u"B1"_s)->approximate);
        QCOMPARE(dialog.library().bootPart(u"B2"_s)->kind, BootKind::Angle90);

        // The connector panel's Boot field sets the connector's boot, undoably.
        Document document;
        document.model()->reset(testing::sample());
        document.model()->setUserLibrary(dialog.library());
        ConnectorPanel panel(&document);
        const QString id = document.model()->harness().connectors.front().id;
        panel.setConnector(id);
        auto *field = qobject_cast<QLineEdit *>(named(&panel, u"Boot part number"_s));
        QVERIFY(field);
        auto *completions = qobject_cast<QStandardItemModel *>(field->completer()->model());
        QCOMPARE(completions->rowCount(), 2);
        field->setText(u" B2 "_s);
        emit field->editingFinished();
        QCOMPARE(document.model()->find<Connector>(id)->bootPartNumber, u"B2"_s);
        document.undoStack()->undo();
        QVERIFY(document.model()->find<Connector>(id)->bootPartNumber.isEmpty());
        QVERIFY(field->text().isEmpty());

        const QString out = qEnvironmentVariable("TBH_SCREENSHOT_DIR");
        if (!out.isEmpty()) {
            dialog.resize(1000, 620);
            dialog.show();
            dialog.findChild<QTabWidget *>()->setCurrentIndex(4);
            QTest::qWait(50);
            dialog.grab().save(out + u"/library-boots.png"_s);
        }
    }

    void libraryStore()
    {
        const Library seed = libraryStore::defaultLibrary();
        QVERIFY(seed.wireTypes.size() >= 4);
        QVERIFY(seed.sleevings.size() >= 10);
        for (const WireType &t : seed.wireTypes)
            QVERIFY(t.approximate); // shipped values must be marked approximate
        for (const Sleeving &s : seed.sleevings)
            QVERIFY(s.approximate);
        // Non-expanding braid (v0.1.2): a type of its own in the seed, 1/8 to 1 in, braid that
        // does not expand, so it shows in the sleeving Type list of segments.
        std::vector<const Sleeving *> fixed;
        for (const Sleeving &s : seed.sleevings) {
            if (s.family == u"Non-expanding braid"_s)
                fixed.push_back(&s);
        }
        QCOMPARE(fixed.size(), size_t(8));
        for (const Sleeving *s : fixed)
            QCOMPARE(s->kind, SleevingKind::NonExpandingBraid);
        QCOMPARE(fixed.front()->sizeLabel, u"1/8 in"_s);
        QCOMPARE(fixed.front()->innerDiameterMm, 3.2);
        QCOMPARE(fixed.back()->sizeLabel, u"1 in"_s);
        QCOMPARE(fixed.back()->innerDiameterMm, 25.4);
        QVERIFY(seed.sleevingFamilies().contains(u"Non-expanding braid"_s));
        // It is a choice in the Type list of the several-segments sleeving panel.
        {
            Document document;
            document.model()->setUserLibrary(seed);
            document.model()->reset(typedSample());
            SegmentsSleevingPanel panel(&document);
            panel.setSegments({u"seg1"_s, u"seg2"_s});
            auto *family = panel.findChild<QComboBox *>(u"segmentsSleevingFamily"_s);
            QVERIFY(family->findText(u"Non-expanding braid"_s) >= 0);
            family->setCurrentIndex(family->findText(u"Non-expanding braid"_s));
            emit family->activated(family->currentIndex());
            auto *size = panel.findChild<QComboBox *>(u"segmentsSleevingSize"_s);
            QCOMPARE(size->count(), 9); // "Choose a size" + 8
            if (const QString out = qEnvironmentVariable("TBH_SCREENSHOT_DIR"); !out.isEmpty()) {
                panel.resize(380, 360);
                panel.show();
                family->showPopup();
                QTest::qWait(30);
                panel.grab().save(out + u"/segments-nonexpanding.png"_s);
                family->hidePopup();
            }
        }
        // An existing library (all the older seed entries offered) gets exactly these 8.
        {
            Library older = seed;
            std::erase_if(older.sleevings, [](const Sleeving &s) { return s.family == u"Non-expanding braid"_s; });
            QSettings settings;
            const QVariant offeredBefore = settings.value(u"library/seedEntriesOffered"_s);
            settings.setValue(u"library/seedEntriesOffered"_s, libraryStore::seedEntryKeys(older));
            const Library got = libraryStore::withNewSeedEntries(older, seed);
            QCOMPARE(got.sleevings.size(), older.sleevings.size() + 8);
            QVERIFY(got.sleeving(u"seed-nonexp-1-4"_s));
            if (offeredBefore.isValid())
                settings.setValue(u"library/seedEntriesOffered"_s, offeredBefore);
            else
                settings.remove(u"library/seedEntriesOffered"_s);
            QFile::remove(libraryStore::userLibraryPath());
        }
        // Connector parts: Deutsch DT / DTM / DTP and AMPSEAL housings, Molex CMC terminals.
        QVERIFY(seed.connectorParts.size() >= 30);
        QVERIFY(seed.pinParts.size() >= 19);
        for (const ConnectorPart &p : seed.connectorParts) {
            QVERIFY2(p.approximate, qPrintable(p.partNumber));
            QVERIFY(!p.cavityLabels.isEmpty());
            // Every compatible part a housing lists is in the seed itself.
            for (PinPartKind kind : {PinPartKind::Terminal, PinPartKind::Seal, PinPartKind::Plug}) {
                for (const QString &number : p.parts(kind))
                    QVERIFY2(seed.pinPart(kind, number), qPrintable(p.partNumber + u" -> "_s + number));
            }
        }
        for (const PinPart &p : seed.pinParts)
            QVERIFY2(p.approximate, qPrintable(p.partNumber));
        const ConnectorPart *dt = seed.connectorPart(u"DT06-4S"_s);
        QVERIFY(dt);
        QCOMPARE(dt->gender, Gender::Female);
        QCOMPARE(dt->cavityLabels.size(), 4);
        // v0.1.2 additions: Weather Pack, Metri-Pack 150 / 280, Superseal 1.5, MX150, Tefzel.
        QVERIFY(seed.connectorParts.size() >= 69);
        QVERIFY(seed.pinParts.size() >= 63);
        for (const char *number : {"12015792", "12162000", "12040977", "282080-1", "282104-1", "33471-0201"})
            QVERIFY2(seed.connectorPart(QString::fromLatin1(number)), number);
        // The tester's case: a Superseal 1.5 yellow seal (1.7 to 2.4 mm) does not seal on thin
        // TXL. 18 AWG TXL is 1.57 mm < 1.7 * 0.98 = 1.666 mm: too small. 18 AWG GXL is 2.06 mm:
        // fits. Thin wall Tefzel M22759/32 at 18 AWG is 0.060 in = 1.52 mm: too small too.
        const PinPart *yellow = seed.pinPart(PinPartKind::Seal, u"281934-2"_s);
        QVERIFY(yellow);
        const Gauge awg18{18, GaugeSystem::Awg};
        QCOMPARE(calc::insulationFit(*yellow, *seed.wireType(u"seed-txl"_s)->outerDiameterMm(awg18)),
                 calc::Fit::TooSmall);
        QCOMPARE(calc::insulationFit(*yellow, *seed.wireType(u"seed-gxl"_s)->outerDiameterMm(awg18)),
                 calc::Fit::Fits);
        QCOMPARE(*seed.wireType(u"seed-m22759-32"_s)->outerDiameterMm(awg18), 1.52);
        QCOMPARE(calc::insulationFit(*yellow, 1.52), calc::Fit::TooSmall);
        // From the intuitivetuningllc fork's catalog: M22759/18 (18 AWG 0.061 in = 1.55 mm), shrink
        // boot adapter housings with their base housing's cavities, and boots for them. Boots
        // list no opening diameters (none of the sources gives a cable range), so they are not
        // fit checked, but each names housings that are in the seed.
        QCOMPARE(*seed.wireType(u"seed-m22759-18"_s)->outerDiameterMm(awg18), 1.55);
        QCOMPARE(seed.connectorPart(u"DTM06-4S-E007"_s)->cavityLabels, seed.connectorPart(u"DTM06-4S"_s)->cavityLabels);
        QVERIFY(seed.bootParts.size() >= 22);
        for (const BootPart &b : seed.bootParts) {
            QVERIFY2(b.approximate, qPrintable(b.partNumber));
            QVERIFY2(bootPartProblem(b).isEmpty(), qPrintable(bootPartProblem(b)));
            QVERIFY(!b.connectors.isEmpty());
            for (const QString &housing : b.connectors)
                QVERIFY2(seed.connectorPart(housing), qPrintable(b.partNumber + u" -> "_s + housing));
            for (const BootOpening &o : b.openings)
                QVERIFY(!o.expandedMm && !o.recoveredMm);
        }
        QCOMPARE(seed.bootPart(u"RBT-DTM4"_s)->connectors, QStringList{u"DTM06-4S-E007"_s});
        // A Weather Pack 20-18 AWG terminal does not take 14 AWG: 2.08091 mm2 > 0.82280 * 1.02.
        const PinPart *wp = seed.pinPart(PinPartKind::Terminal, u"12089188"_s);
        QVERIFY(wp);
        QCOMPARE(calc::wireSizeFit(*wp, Gauge{14, GaugeSystem::Awg}), calc::Fit::TooLarge);
        QCOMPARE(calc::wireSizeFit(*wp, awg18), calc::Fit::Fits);

        QFile::remove(libraryStore::userLibraryPath());
        QString warning;
        QVERIFY(libraryStore::loadUserLibrary(&warning) == seed); // first run
        QVERIFY(warning.isEmpty());

        QString error;
        QVERIFY2(libraryStore::saveUserLibrary(testLibrary(), &error), qPrintable(error));
        QVERIFY(libraryStore::loadUserLibrary(&warning) == testLibrary());

        QFile file(libraryStore::userLibraryPath());
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write("{ not json");
        file.close();
        QVERIFY(libraryStore::loadUserLibrary(&warning) == seed);
        QVERIFY(!warning.isEmpty());

        // A v0.1.0 library (no connector parts) gets the seed parts once, saved to the file;
        // after the user deletes them they stay deleted. Of the seed wire types it gets only
        // those added after v0.1.0 (the three Tefzel types): it had the others.
        QSettings().remove(u"library/connectorPartsSeeded"_s);
        QSettings().remove(u"library/seedEntriesOffered"_s);
        QVERIFY(libraryStore::saveUserLibrary(testLibrary(), &error));
        warning.clear();
        Library upgraded = libraryStore::loadUserLibrary(&warning);
        QVERIFY(warning.isEmpty());
        QCOMPARE(upgraded.wireTypes.size(), testLibrary().wireTypes.size() + 3);
        QCOMPARE(upgraded.bootParts.size(), seed.bootParts.size());
        QVERIFY(upgraded.wireType(u"seed-m22759-32"_s));
        QVERIFY(!upgraded.wireType(u"seed-txl"_s));
        QCOMPARE(upgraded.connectorParts.size(), seed.connectorParts.size());
        QVERIFY(libraryStore::loadUserLibrary(&warning) == upgraded); // saved, not added again
        upgraded.connectorParts.clear();
        upgraded.pinParts.clear();
        upgraded.bootParts.clear();
        QVERIFY(libraryStore::saveUserLibrary(upgraded, &error));
        QVERIFY(libraryStore::loadUserLibrary(&warning).connectorParts.empty());
        QFile::remove(libraryStore::userLibraryPath());
    }
};

QTEST_MAIN(TestHighlight)
#include "tst_highlight.moc"
