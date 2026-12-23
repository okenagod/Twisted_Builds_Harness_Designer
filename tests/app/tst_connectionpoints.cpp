// SPDX-License-Identifier: GPL-3.0-or-later
// #11: numbered connection points on splices and free ends (Properties "Connections").
#include "Document.h"
#include "PrintRecorder.h"
#include "print/PdfExport.h"
#include "commands/EntityCommands.h"
#include "SelectionModel.h"
#include "model/Queries.h"
#include "schematic/SchematicScene.h"
#include "schematic/SchematicItems.h"
#include "ui/properties/ConnectionPointsBox.h"
#include "Preferences.h"
#include "ui/PreferencesDialog.h"
#include "ui/properties/WirePanel.h"

#include <QApplication>
#include <QComboBox>
#include <QPainter>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QTabWidget>
#include <QStandardPaths>
#include <QTableView>
#include <QTimer>
#include <QTest>
#include <QUndoStack>

using namespace tbh;
using namespace tbh::app;
using namespace Qt::StringLiterals;

namespace {

// ECU (3 pins) on sheet "Engine"; splice S1 and eyelet GND on the first sheet; wire w1
// ECU : 1 - S1 named IGN, drawn with an off-sheet tag (its ends share no sheet).
Harness twoSheets()
{
    Harness h;
    Connector ecu;
    ecu.id = u"ecu"_s;
    ecu.label = u"ECU"_s;
    for (int i = 1; i <= 3; ++i)
        ecu.pins.push_back(Pin{u"e%1"_s.arg(i), QString::number(i), {}, {}, {}, false, {}, {}, {}});
    h.connectors = {ecu};
    Splice s1;
    s1.id = u"s1"_s;
    s1.label = u"S1"_s;
    h.splices = {s1};
    FreeEnd gnd;
    gnd.id = u"g1"_s;
    gnd.kind = FreeEndKind::Eyelet;
    gnd.label = u"GND"_s;
    h.freeEnds = {gnd};
    Wire w1;
    w1.id = u"w1"_s;
    w1.name = u"IGN"_s;
    w1.circuitId = u"C001"_s;
    w1.endA = PinRef{u"ecu"_s, u"e1"_s};
    w1.endB = SpliceRef{u"s1"_s};
    h.wires = {w1};
    h.schematic.sheets.push_back(SchematicSheet{u"engine"_s, u"Engine"_s, {}});
    SchematicPlacement onEngine;
    onEngine.position = QPointF(400, 0);
    onEngine.sheetId = u"engine"_s;
    h.schematic.placements[u"ecu"_s] = onEngine;
    SchematicPlacement s1Place;
    s1Place.position = QPointF(0, 0);
    h.schematic.placements[u"s1"_s] = s1Place;
    SchematicPlacement gndPlace;
    gndPlace.position = QPointF(200, 100);
    h.schematic.placements[u"g1"_s] = gndPlace;
    return h;
}

// Clicks Delete in the next wire removal question.
void acceptNextQuestion()
{
    auto *timer = new QTimer(qApp);
    QObject::connect(timer, &QTimer::timeout, timer, [timer] {
        if (auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            box->button(QMessageBox::Ok)->click();
            timer->deleteLater();
        }
    });
    timer->start(10);
}

} // namespace

class TestConnectionPoints : public QObject
{
    Q_OBJECT

private slots:
    // A splice's circuit list goes where it covers no box, symbol or other list when there is
    // such a spot (on S10, S6's list hid S5's name when lists always went directly below).
    void splicesListsKeepClear()
    {
        Harness h;
        for (int i = 0; i < 2; ++i) {
            Splice s;
            s.id = u"s%1"_s.arg(i + 1);
            s.label = u"S%1"_s.arg(i + 1);
            h.splices.push_back(s);
            FreeEnd a, b;
            a.id = u"a%1"_s.arg(i);
            b.id = u"b%1"_s.arg(i);
            h.freeEnds.push_back(a);
            h.freeEnds.push_back(b);
            Wire w1, w2;
            w1.id = u"w1%1"_s.arg(i);
            w1.name = w2.name = u"LONG CIRCUIT NAME"_s;
            w1.endA = w2.endA = SpliceRef{s.id};
            w1.endB = FreeEndRef{a.id};
            w2.id = u"w2%1"_s.arg(i);
            w2.endB = FreeEndRef{b.id};
            h.wires.push_back(w1);
            h.wires.push_back(w2);
            // Free ends out of the way; S2 right below S1.
            h.schematic.placements[a.id].position = QPointF(900, 1000 * i);
            h.schematic.placements[b.id].position = QPointF(900, 1000 * i + 200);
        }
        h.schematic.placements[u"s1"_s].position = QPointF(0, 0);
        h.schematic.placements[u"s2"_s].position = QPointF(20, 50);
        HarnessModel model;
        model.reset(h);
        SelectionModel selection(&model);
        SchematicScene scene(&model, &selection);
        scene.setConnectionListsShown(true);
        std::vector<QRectF> lists;
        for (const QString &id : {u"s1"_s, u"s2"_s}) {
            for (QGraphicsItem *child : scene.spliceItem(id)->childItems()) {
                if (child->type() == ConnectionListItemType)
                    lists.push_back(child->sceneBoundingRect());
            }
        }
        QCOMPARE(lists.size(), size_t(2));
        QVERIFY(!lists[0].intersects(lists[1]));
        for (const QRectF &list : lists) {
            for (const QString &id : {u"s1"_s, u"s2"_s}) {
                const SpliceItem *s = scene.spliceItem(id);
                QVERIFY2(!list.intersects(s->mapToScene(s->shape()).boundingRect()), qPrintable(id));
            }
        }
    }

    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(u"tbh-tests"_s);
        QCoreApplication::setApplicationName(u"tst_connectionpoints"_s);
        QSettings().clear();
    }
    void cleanupTestCase() { QSettings().clear(); }

    // Splice covering (Phase 12, Dale), Properties: a splice's covering type, part (heat
    // shrink: Auto first, then only heat shrink; tape / other: every sleeving entry), text,
    // length in the harness's units and Auto's pick; each change is one undo step, and Auto
    // says what it picked. Hand-worked: s1 has only w1, no wire type, 18 AWG: estimated OD
    // 0.127 * 92^(18/39) * 1.15 + 1 = 2.18 mm; packing 1: D 2.18, 10 % margin: 2.39 needed.
    // hs-3 3.2 / 1.6 fits (1.6 <= 2.18); hs-6 6.4 / 3.2 is too loose when shrunk.
    void spliceCoveringInProperties()
    {
        Document doc;
        Harness h = twoSheets();
        h.wires[0].gauge = Gauge{18, GaugeSystem::Awg};
        h.settings.packingFactor = 1.0;
        h.settings.sleevingDiameterMarginPercent = 10;
        doc.model()->reset(h);
        Library lib;
        lib.sleevings = {Sleeving{u"hs-3"_s, u"Shrink"_s, SleevingKind::HeatShrink, u"1/8 in"_s, 3.2, 1.6, false, {}},
                         Sleeving{u"hs-6"_s, u"Shrink"_s, SleevingKind::HeatShrink, u"1/4 in"_s, 6.4, 3.2, false, {}},
                         Sleeving{u"tape"_s, u"Vinyl tape"_s, SleevingKind::Other, u"3/4 in"_s, 19, std::nullopt, false, {}}};
        doc.model()->setUserLibrary(lib);
        SplicePanel panel(&doc);
        panel.setSplice(u"s1"_s);
        auto combo = [&](const QString &name) {
            for (QComboBox *c : panel.findChildren<QComboBox *>())
                if (c->accessibleName() == name)
                    return c;
            return static_cast<QComboBox *>(nullptr);
        };
        auto edit = [&](const QString &name) {
            for (QLineEdit *e : panel.findChildren<QLineEdit *>())
                if (e->accessibleName() == name)
                    return e;
            return static_cast<QLineEdit *>(nullptr);
        };
        QComboBox *kind = combo(u"Covering"_s), *part = combo(u"Covering part"_s), *pick = combo(u"Auto picks"_s);
        QLineEdit *length = edit(u"Covering length"_s), *text = edit(u"Covering text"_s);
        QVERIFY(kind && part && pick && length && text);
        auto covering = [&] { return doc.model()->find<Splice>(u"s1"_s)->covering; };
        QUndoStack *undo = doc.undoStack();
        QCOMPARE(kind->currentData().toInt(), int(SpliceCoveringKind::None)); // old file: none
        QVERIFY(!part->isEnabled() && !length->isEnabled());

        kind->setCurrentIndex(kind->findData(int(SpliceCoveringKind::HeatShrink)));
        emit kind->activated(kind->currentIndex());
        QCOMPARE(covering().kind, SpliceCoveringKind::HeatShrink);
        QCOMPARE(covering().sleevingId, QString()); // Auto
        QCOMPARE(undo->count(), 1);
        QCOMPARE(part->count(), 3); // Auto, hs-3, hs-6: no tape
        QCOMPARE(part->itemData(0).toString(), QString());
        QVERIFY(pick->isEnabled());
        QLabel *autoLabel = nullptr;
        for (QLabel *l : panel.findChildren<QLabel *>())
            if (l->accessibleName() == u"Covering fit"_s)
                autoLabel = l;
        QVERIFY(autoLabel);
        QVERIFY2(autoLabel->text().contains(u"1/8 in"_s), qPrintable(autoLabel->text()));
        if (const QString out = qEnvironmentVariable("TBH_SCREENSHOT_DIR"); !out.isEmpty()) {
            panel.resize(360, panel.sizeHint().height());
            panel.grab().save(out + u"/splice-covering-panel.png"_s);
        }

        // The splice's own size (optional, inches): 0.25 in = 6.35 mm across is over hs-3
        // (3.2), so Auto moves to hs-6 (6.4; its 3.2 grips the 6.35 splice); 1.25 in long is
        // over the 1 in covering. Typed, one undo step each; cleared again they are gone.
        QLineEdit *across = edit(u"Splice diameter"_s), *along = edit(u"Splice length"_s);
        QVERIFY(across && along);
        auto type = [](QLineEdit *field, const QString &value) {
            field->selectAll();
            QTest::keyClick(field, Qt::Key_Delete);
            QTest::keyClicks(field, value);
            QTest::keyClick(field, Qt::Key_Return);
        };
        type(across, u"0.25"_s);
        QCOMPARE(doc.model()->find<Splice>(u"s1"_s)->bodyDiameterMm, 6.35);
        QCOMPARE(undo->count(), 2);
        QVERIFY2(autoLabel->text().contains(u"1/4 in"_s), qPrintable(autoLabel->text()));
        type(along, u"1.25"_s);
        QCOMPARE(doc.model()->find<Splice>(u"s1"_s)->bodyLengthMm, 31.75);
        QVERIFY2(autoLabel->text().contains(u"shorter than the splice"_s), qPrintable(autoLabel->text()));
        type(across, {});
        type(along, {});
        QVERIFY(!doc.model()->find<Splice>(u"s1"_s)->bodyDiameterMm);
        QVERIFY(!doc.model()->find<Splice>(u"s1"_s)->bodyLengthMm);
        QCOMPARE(undo->count(), 5);
        for (int i = 0; i < 4; ++i)
            undo->undo();

        // Length typed in inches (the harness's units): 2 in = 50.8 mm.
        length->setText(u"2"_s); // (drops the undone steps)
        emit length->editingFinished();
        QCOMPARE(covering().lengthMm, 50.8);
        QCOMPARE(undo->count(), 2);

        // A chosen part: hs-6 is too loose when shrunk: said so; Auto's pick is then off.
        part->setCurrentIndex(part->findData(u"hs-6"_s));
        emit part->activated(part->currentIndex());
        QCOMPARE(covering().sleevingId, u"hs-6"_s);
        QVERIFY(!pick->isEnabled());
        QVERIFY2(autoLabel->text().contains(u"loose"_s), qPrintable(autoLabel->text()));

        // Tape: every sleeving entry, plus none (text only); its text as typed.
        kind->setCurrentIndex(kind->findData(int(SpliceCoveringKind::Tape)));
        emit kind->activated(kind->currentIndex());
        QCOMPARE(covering().kind, SpliceCoveringKind::Tape);
        QCOMPARE(covering().sleevingId, QString()); // a heat shrink part does not carry over
        QCOMPARE(part->count(), 4);
        part->setCurrentIndex(part->findData(u"tape"_s));
        emit part->activated(part->currentIndex());
        text->setText(u"half-lapped, 2 layers"_s);
        emit text->editingFinished();
        QCOMPARE(covering().sleevingId, u"tape"_s);
        QCOMPARE(covering().text, u"half-lapped, 2 layers"_s);
        QCOMPARE(covering().lengthMm, 50.8); // the length stays

        // None again, and every step undoes on its own.
        kind->setCurrentIndex(kind->findData(int(SpliceCoveringKind::None)));
        emit kind->activated(kind->currentIndex());
        QCOMPARE(covering().kind, SpliceCoveringKind::None);
        while (undo->canUndo())
            undo->undo();
        QCOMPARE(covering(), SpliceCovering{});
        QCOMPARE(kind->currentData().toInt(), int(SpliceCoveringKind::None)); // panel follows
    }

    // Preferences > Pre-made Parts (Dale: the slack warning configurable): on, 20 %, 6 in to
    // start with; saved on OK as the Problems panel's options; the dialog under 600 px.
    void preferencesSetTheSlackWarning()
    {
        QSettings().clear();
        QCOMPARE(preferences::problemOptions().slackWarning, true);
        QCOMPARE(preferences::problemOptions().slackPercent, 20.0);
        QCOMPARE(preferences::problemOptions().slackMinMm, 152.4);
        PreferencesDialog dialog;
        QVERIFY(dialog.sizeHint().height() < 600);
        QCheckBox *warn = nullptr;
        QSpinBox *percent = nullptr;
        QDoubleSpinBox *minimum = nullptr;
        for (QCheckBox *b : dialog.findChildren<QCheckBox *>())
            if (b->accessibleName() == u"Warn about extra slack"_s)
                warn = b;
        for (QSpinBox *b : dialog.findChildren<QSpinBox *>())
            if (b->accessibleName() == u"Slack percent"_s)
                percent = b;
        for (QDoubleSpinBox *b : dialog.findChildren<QDoubleSpinBox *>())
            if (b->accessibleName() == u"Slack minimum length"_s)
                minimum = b;
        QVERIFY(warn && percent && minimum);
        QVERIFY(warn->isChecked());
        QCOMPARE(percent->value(), 20);
        QCOMPARE(minimum->value(), 6.0); // the default units: inches
        QCOMPARE(minimum->suffix().trimmed(), u"in"_s);
        warn->setChecked(false);
        QVERIFY(!percent->isEnabled() && !minimum->isEnabled());
        warn->setChecked(true);
        percent->setValue(50);
        minimum->setValue(12.0);
        dialog.accept();
        QCOMPARE(preferences::problemOptions().slackPercent, 50.0);
        QCOMPARE(preferences::problemOptions().slackMinMm, 304.8);
        PreferencesDialog again;
        for (QCheckBox *b : again.findChildren<QCheckBox *>())
            if (b->accessibleName() == u"Warn about extra slack"_s)
                b->setChecked(false);
        again.accept();
        QVERIFY(!preferences::problemOptions().slackWarning);
        QSettings().clear();
    }

    // Preferences > Splices: the covering new splices get. Default Heat shrink, Auto, 1 in,
    // either kind; saved on OK; the dialog stays under 600 px.
    void preferencesSetTheNewSpliceCovering()
    {
        QSettings().clear();
        QCOMPARE(preferences::newSpliceCovering(),
                 (SpliceCovering{SpliceCoveringKind::HeatShrink, {}, {}, 25.4, ShrinkPick::Either}));
        Library lib;
        lib.sleevings = {Sleeving{u"hs-3"_s, u"Shrink"_s, SleevingKind::HeatShrink, u"1/8 in"_s, 3.2, 1.6, false, {}},
                         Sleeving{u"tape"_s, u"Vinyl tape"_s, SleevingKind::Other, u"3/4 in"_s, 19, std::nullopt, false, {}}};
        PreferencesDialog dialog(nullptr, &lib);
        QVERIFY(dialog.sizeHint().height() < 600);
        if (const QString out = qEnvironmentVariable("TBH_SCREENSHOT_DIR"); !out.isEmpty()) {
            auto *tabs = dialog.findChild<QTabWidget *>();
            tabs->setCurrentIndex(tabs->count() - 2); // Splices (before Parts Libraries)
            dialog.resize(dialog.sizeHint());
            dialog.grab().save(out + u"/preferences-splices.png"_s);
        }
        auto combo = [&](const QString &name) {
            for (QComboBox *c : dialog.findChildren<QComboBox *>())
                if (c->accessibleName() == name)
                    return c;
            return static_cast<QComboBox *>(nullptr);
        };
        QLineEdit *length = nullptr, *text = nullptr;
        for (QLineEdit *e : dialog.findChildren<QLineEdit *>()) {
            if (e->accessibleName() == u"New splice covering length"_s)
                length = e;
            if (e->accessibleName() == u"New splice covering text"_s)
                text = e;
        }
        QComboBox *kind = combo(u"New splice covering"_s), *part = combo(u"New splice covering part"_s),
                  *pick = combo(u"New splice Auto picks"_s);
        QVERIFY(kind && part && pick && length && text);
        QCOMPARE(length->text(), QLocale().toString(1.0, 'f', 2)); // the default units: inches
        pick->setCurrentIndex(pick->findData(int(ShrinkPick::AdhesiveLined)));
        dialog.accept();
        QCOMPARE(preferences::newSpliceCovering().autoPick, ShrinkPick::AdhesiveLined);

        PreferencesDialog again(nullptr, &lib);
        for (QComboBox *c : again.findChildren<QComboBox *>()) {
            if (c->accessibleName() == u"New splice covering"_s)
                c->setCurrentIndex(c->findData(int(SpliceCoveringKind::Tape)));
        }
        for (QComboBox *c : again.findChildren<QComboBox *>())
            if (c->accessibleName() == u"New splice covering part"_s) {
                QCOMPARE(c->count(), 3); // none, hs-3, tape
                c->setCurrentIndex(c->findData(u"tape"_s));
            }
        for (QLineEdit *e : again.findChildren<QLineEdit *>()) {
            if (e->accessibleName() == u"New splice covering length"_s)
                e->setText(u"2"_s);
            if (e->accessibleName() == u"New splice covering text"_s)
                e->setText(u"vinyl"_s);
        }
        again.accept();
        QCOMPARE(preferences::newSpliceCovering(),
                 (SpliceCovering{SpliceCoveringKind::Tape, u"tape"_s, u"vinyl"_s, 50.8, ShrinkPick::AdhesiveLined}));
        QSettings().clear();
    }

    // The splice's table lists its wire, wires spare points to things on any sheet, moves,
    // renames and removes wires, and each change is one undo step.
    void spliceTableWiresAcrossSheets()
    {
        Document doc;
        doc.model()->reset(twoSheets());
        const Harness original = doc.model()->harness();
        SplicePanel panel(&doc);
        panel.setSplice(u"s1"_s);
        ConnectionPointsBox *box = panel.connections();
        ConnectionPointsModel *points = box->model();
        QSpinBox *count = box->countBox();
        auto cell = [&](int row, int column) { return points->index(row, column).data().toString(); };
        auto splice = [&] { return *doc.model()->find<Splice>(u"s1"_s); };
        auto wireCount = [&] { return doc.model()->harness().wires.size(); };
        QUndoStack *undo = doc.undoStack();

        // An existing file: one point per wire. w1 goes to ECU on the Engine sheet.
        QCOMPARE(points->rowCount(), 1);
        QCOMPARE(cell(0, ConnectionPointsModel::Number), u"1"_s);
        QCOMPARE(cell(0, ConnectionPointsModel::CircuitId), u"C001"_s);
        QCOMPARE(cell(0, ConnectionPointsModel::Circuit), u"IGN"_s);
        QCOMPARE(cell(0, ConnectionPointsModel::Wired), u"ECU : 1"_s);
        QCOMPARE(cell(0, ConnectionPointsModel::OtherSheet), u"Engine"_s);
        QCOMPARE(count->value(), 1);
        QCOMPARE(count->minimum(), 1);
        QVERIFY(splice().points.empty()); // nothing written until the table is edited

        // Count 3: two spare points, one undo step.
        count->setValue(3);
        QCOMPARE(points->rowCount(), 3);
        QVERIFY(splice().points
                == (std::vector<ConnectionPoint>{ConnectionPoint{u"w1"_s, {}}, ConnectionPoint{}, ConnectionPoint{}}));
        QCOMPARE(undo->count(), 1);

        // Plan point 2's circuit, then wire it to the eyelet: the new wire takes the name.
        QVERIFY(points->setData(points->index(1, ConnectionPointsModel::Circuit), u"GROUND"_s, Qt::EditRole));
        QCOMPARE(splice().points[1].circuitText, u"GROUND"_s);
        QVERIFY(points->setData(points->index(1, ConnectionPointsModel::Wired), u"eyelet gnd"_s, Qt::EditRole));
        QCOMPARE(wireCount(), size_t(2));
        const Wire toGround = doc.model()->harness().wires.back();
        QCOMPARE(toGround.name, u"GROUND"_s);
        QVERIFY(toGround.endA == WireEnd(SpliceRef{u"s1"_s}));
        QVERIFY(toGround.endB == WireEnd(FreeEndRef{u"g1"_s}));
        QCOMPARE(splice().points[1], (ConnectionPoint{toGround.id, {}}));
        QCOMPARE(cell(1, ConnectionPointsModel::OtherSheet), QString()); // same sheet: drawn whole
        QCOMPARE(undo->count(), 3);

        // Point 3 to a pin on the Engine sheet, from here: drawn with an off-sheet tag.
        QVERIFY(points->setData(points->index(2, ConnectionPointsModel::Wired), u"ecu:2"_s, Qt::EditRole));
        QCOMPARE(wireCount(), size_t(3));
        const Wire toEcu = doc.model()->harness().wires.back();
        QVERIFY(toEcu.endB == WireEnd(PinRef{u"ecu"_s, u"e2"_s}));
        QCOMPARE(splice().points[2].wireId, toEcu.id);
        QCOMPARE(cell(2, ConnectionPointsModel::Wired), u"ECU : 2"_s);
        QCOMPARE(cell(2, ConnectionPointsModel::OtherSheet), u"Engine"_s);
        QVERIFY(wireSheets(doc.model()->harness(), toEcu).sheets.empty()); // the ends share no sheet
        QCOMPARE(undo->count(), 4);

        // The schematic: the new wire is an off-sheet tag on S1's sheet, and S1's tooltip
        // lists its points.
        SelectionModel selection(doc.model());
        SchematicScene scene(doc.model(), &selection);
        bool tagged = false;
        for (QGraphicsItem *item : scene.items()) {
            if (item->type() == WireItemType && item->isVisible())
                tagged = tagged || static_cast<WireItem *>(item)->isOffSheet();
        }
        QVERIFY(tagged);
        const QString tip = scene.connectionsToolTipAt(QPointF(0, 0));
        QVERIFY2(tip.startsWith(u"S1\n1: C001 IGN \u2192 ECU : 1 (Engine)\n2: "_s), qPrintable(tip));
        QVERIFY2(tip.contains(u"GROUND \u2192 Eyelet GND"_s), qPrintable(tip));
        QVERIFY2(tip.contains(u"\u2192 ECU : 2 (Engine)"_s), qPrintable(tip));

        // View > Show Splice Circuits: the same lines under S1, off by default, following edits;
        // under a free end only when it holds several wires (the eyelet has one).
        auto listed = [&scene](QGraphicsItem *item) {
            for (QGraphicsItem *child : item->childItems())
                if (child->type() == ConnectionListItemType)
                    return static_cast<ConnectionListItem *>(child)->lines();
            return QStringList();
        };
        const auto lines = [&] { return connectionPointLines(doc.model()->harness(), SpliceRef{u"s1"_s}); };
        QCOMPARE(listed(scene.spliceItem(u"s1"_s)), QStringList());
        scene.setConnectionListsShown(true);
        QCOMPARE(listed(scene.spliceItem(u"s1"_s)), lines());
        QCOMPARE(listed(scene.spliceItem(u"s1"_s)).size(), 3);
        QCOMPARE(listed(scene.freeEndItem(u"g1"_s)), QStringList());
        Wire renamed = toGround;
        renamed.name = u"CHASSIS"_s;
        doc.model()->update(renamed);
        QTRY_VERIFY(listed(scene.spliceItem(u"s1"_s)).join(u'\n').contains(u"CHASSIS"_s));
        doc.model()->update(toGround);
        QTRY_COMPARE(listed(scene.spliceItem(u"s1"_s)), lines());
        if (const QString out = qEnvironmentVariable("TBH_SCREENSHOT_DIR"); !out.isEmpty()) {
            const QRectF area = scene.spliceItem(u"s1"_s)->sceneBoundingRect().adjusted(-120, -20, 120, 60);
            QImage image((area.size() * 2).toSize(), QImage::Format_RGB32);
            QPainter painter(&image);
            painter.setRenderHint(QPainter::Antialiasing);
            scene.render(&painter, {}, area);
            painter.end();
            image.save(out + u"/splice-circuits.png"_s);
        }
        // Printed when on: S1's first line is on the schematic sheet.
        for (bool on : {false, true}) {
            PdfExportOptions o;
            o.connectionLists = on;
            tbh::testing::RecordingPrinter printer;
            paintSheets(*doc.model(), printer, PrintContent::BuildPackage, o, nullptr);
            QString all;
            for (size_t p = 0; p < printer.pages().size(); ++p)
                all += printer.pageText(p);
            QVERIFY2(all.contains(u"1: C001 IGN "_s) == on, qPrintable(all)); // the arrow is recorded apart
        }
        scene.setConnectionListsShown(false);
        QCOMPARE(listed(scene.spliceItem(u"s1"_s)), QStringList());

        // A name that matches nothing changes nothing and says so.
        QSignalSpy notFound(points, &ConnectionPointsModel::connectionsNotFound);
        QVERIFY(!points->setData(points->index(0, ConnectionPointsModel::Wired), u"J9 : 1"_s, Qt::EditRole));
        QCOMPARE(notFound.count(), 1);
        QCOMPARE(notFound.first().first().toStringList(), QStringList{u"J9 : 1"_s});
        QVERIFY(!points->setData(points->index(0, ConnectionPointsModel::Wired), u"S1"_s, Qt::EditRole)); // itself
        QCOMPARE(undo->count(), 4);

        // Point 1 to ECU : 3: the same wire moves (keeps its id, name and point).
        QVERIFY(points->setData(points->index(0, ConnectionPointsModel::Wired), u"ECU : 3"_s, Qt::EditRole));
        const Wire *w1 = doc.model()->find<Wire>(u"w1"_s);
        QVERIFY(w1);
        QVERIFY(w1->endA == WireEnd(PinRef{u"ecu"_s, u"e3"_s}));
        QCOMPARE(cell(0, ConnectionPointsModel::Wired), u"ECU : 3"_s);
        QCOMPARE(splice().points[0].wireId, u"w1"_s);

        // Renaming a wired point renames its wire.
        QVERIFY(points->setData(points->index(0, ConnectionPointsModel::Circuit), u"IGN SW"_s, Qt::EditRole));
        QCOMPARE(doc.model()->find<Wire>(u"w1"_s)->name, u"IGN SW"_s);

        // The count cannot drop below the wired points.
        QCOMPARE(count->minimum(), 3);
        QVERIFY(!points->setCount(2));

        // Clearing point 2 removes its wire (after the question); the point stays, spare.
        const int beforeClear = undo->count();
        acceptNextQuestion();
        QVERIFY(points->setData(points->index(1, ConnectionPointsModel::Wired), QString(), Qt::EditRole));
        QVERIFY(!doc.model()->find<Wire>(toGround.id));
        QCOMPARE(points->rowCount(), 3);
        QCOMPARE(cell(1, ConnectionPointsModel::Wired), QString());
        QCOMPARE(splice().points[2].wireId, toEcu.id); // point 3 keeps its number
        QCOMPARE(undo->count(), beforeClear + 1);
        QCOMPARE(count->minimum(), 2);

        // Now 2 removes the spare point 2; point 3 becomes 2.
        count->setValue(2);
        QCOMPARE(splice().points, (std::vector<ConnectionPoint>{ConnectionPoint{u"w1"_s, {}}, ConnectionPoint{toEcu.id, {}}}));

        if (const QString out = qEnvironmentVariable("TBH_SCREENSHOT_DIR"); !out.isEmpty()) {
            QVERIFY(points->setData(points->index(1, ConnectionPointsModel::Wired), u"Eyelet GND"_s, Qt::EditRole));
            count->setValue(3);
            panel.resize(560, 420);
            panel.show();
            QTest::qWait(50);
            panel.grab().save(out + u"/connections-splice.png"_s);
            panel.hide(); // a focused field must not commit while the panel is destroyed
        }

        // Undo everything: back to the file as it was.
        while (undo->canUndo())
            undo->undo();
        QVERIFY(doc.model()->harness().wires == original.wires);
        QVERIFY(doc.model()->harness().splices == original.splices);
        QCOMPARE(points->rowCount(), 1);
    }

    // A free end selected on its own shows the same table; a wire drawn to it on the
    // schematic (no point names it) takes a spare point.
    void freeEndPanelHasConnections()
    {
        Document doc;
        doc.model()->reset(twoSheets());
        FreeEndPanel panel(&doc);
        panel.setFreeEnd(u"g1"_s);
        ConnectionPointsModel *points = panel.connections()->model();
        QCOMPARE(points->rowCount(), 0);
        QVERIFY(points->setCount(2));
        QCOMPARE(points->rowCount(), 2);
        QCOMPARE(doc.model()->find<FreeEnd>(u"g1"_s)->points.size(), size_t(2));

        QVERIFY(points->setData(points->index(1, ConnectionPointsModel::Wired), u"ECU : 1"_s, Qt::EditRole));
        const Wire made = doc.model()->harness().wires.back();
        QVERIFY(made.endA == WireEnd(FreeEndRef{u"g1"_s}));
        QCOMPARE(points->index(1, ConnectionPointsModel::OtherSheet).data().toString(), u"Engine"_s);
        QCOMPARE(points->index(0, ConnectionPointsModel::Wired).data().toString(), QString());
        QCOMPARE(panel.connections()->countBox()->minimum(), 1);
    }
};

QTEST_MAIN(TestConnectionPoints)
#include "tst_connectionpoints.moc"
