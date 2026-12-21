// SPDX-License-Identifier: GPL-3.0-or-later
// #11: numbered connection points on splices and free ends (Properties "Connections").
#include "Document.h"
#include "SelectionModel.h"
#include "model/Queries.h"
#include "schematic/SchematicScene.h"
#include "schematic/SchematicItems.h"
#include "ui/properties/ConnectionPointsBox.h"
#include "ui/properties/WirePanel.h"

#include <QApplication>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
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
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(u"tbh-tests"_s);
        QCoreApplication::setApplicationName(u"tst_connectionpoints"_s);
        QSettings().clear();
    }
    void cleanupTestCase() { QSettings().clear(); }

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
