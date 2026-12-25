// SPDX-License-Identifier: GPL-3.0-or-later
#include "calc/PhotoMeasure.h"
#include "calc/WireLength.h"
#include "io/HarnessJson.h"
#include "io/TbhFile.h"

#include <QLineF>
#include <QTemporaryDir>
#include <QTest>

using namespace tbh;
using namespace Qt::StringLiterals;

namespace {

/* Branch points A (0, 0) and B (300, 400). Drawn on a photo:
     r1: 100 units for 140 mm   -> 1.4 mm per unit, middle (50, -20)
     r2: 50 units for 100 mm    -> 2 mm per unit,   middle (900, 25)
   Segment s runs A - (300, 0) - B: 300 + 400 = 700 units.                          */
Harness sample()
{
    Harness h;
    h.layoutNodes = {LayoutNode{u"A"_s, LayoutNodeType::Branch, {}, QPointF(0, 0), {}, {}},
                     LayoutNode{u"B"_s, LayoutNodeType::Branch, {}, QPointF(300, 400), {}, {}}};
    LayoutSegment s;
    s.id = u"s"_s;
    s.nodeA = u"A"_s;
    s.nodeB = u"B"_s;
    s.via = {QPointF(300, 0)};
    s.photoReferenceId = u"r1"_s;
    s.lengthMm = 980;
    h.layoutSegments = {s};
    LayoutPhoto photo;
    photo.jpeg = QByteArray("not a real picture\0\xff", 20);
    photo.position = QPointF(-50, -60);
    photo.size = QSizeF(1600, 900);
    photo.references = {PhotoReference{u"r1"_s, u"Reference 1"_s, QPointF(0, -20), QPointF(100, -20), 140, {}},
                        PhotoReference{u"r2"_s, u"Reference 2"_s, QPointF(900, 0), QPointF(900, 50), 100, {}}};
    h.photo = photo;
    return h;
}

} // namespace

class TestPhotoMeasure : public QObject
{
    Q_OBJECT

private slots:
    void measuresAlongTheRoute()
    {
        Harness h = sample();
        LayoutSegment &s = h.layoutSegments[0];
        // 700 units * 1.4 = 980 mm.
        QCOMPARE(calc::measuredLengthMm(h, s), std::optional(980.0));
        QVERIFY(calc::followsPhoto(h, s));
        // Plus 25 mm not visible: 1005 mm. The entered 980 no longer is the measured one.
        s.photoExtraMm = 25;
        QCOMPARE(calc::measuredLengthMm(h, s), std::optional(1005.0));
        QVERIFY(!calc::followsPhoto(h, s));
        // Straight: sqrt(300^2 + 400^2) = 500 units * 1.4 = 700 mm.
        s.photoExtraMm = 0;
        s.via.clear();
        QCOMPARE(calc::measuredLengthMm(h, s), std::optional(700.0));
        // The other reference: 500 * 2 = 1000 mm.
        s.photoReferenceId = u"r2"_s;
        QCOMPARE(calc::measuredLengthMm(h, s), std::optional(1000.0));
        s.photoReferenceId.clear();
        QCOMPARE(calc::measuredLengthMm(h, s), std::optional<double>());
    }

    void measuresAlongABend()
    {
        // Control point at A + 0.5 d + 0.5 n for A (0,0), B (200,0): (100, 100). The curve is
        // the parabola y = x (200 - x) / 200; its length with p = 100:
        // 100 * (sqrt(2) + asinh(1)) = 100 * (1.414214 + 0.881374) = 229.5587.
        LayoutSegment s;
        s.bend = QPointF(0.5, 0.5);
        QVERIFY(qAbs(calc::drawnLength(QPointF(0, 0), QPointF(200, 0), s) - 229.5587) < 0.01);
    }

    void splitsARoute()
    {
        const QPointF a(0, 0), b(300, 400);
        const std::vector<QPointF> via{QPointF(300, 0)};
        // Half of 700 is 350: 300 along x, then 50 down.
        calc::RouteSplit split = calc::splitRoute(a, b, via, 0.5);
        QCOMPARE(split.point, QPointF(300, 50));
        QCOMPARE(split.before, via);
        QVERIFY(split.after.empty());
        // 70 of 700: before the corner.
        split = calc::splitRoute(a, b, via, 0.1);
        QCOMPARE(split.point, QPointF(70, 0));
        QVERIFY(split.before.empty());
        QCOMPARE(split.after, via);
        // Exactly at the corner: it is the split point, in neither half.
        split = calc::splitRoute(a, b, via, 3.0 / 7.0);
        QVERIFY(QLineF(split.point, QPointF(300, 0)).length() < 1e-6);
        QVERIFY(split.before.empty());
        QVERIFY(split.after.empty());
        // Nearest to (310, 100) is (300, 100): 400 of 700 along.
        QCOMPARE(calc::fractionNear(a, b, via, QPointF(310, 100)), 4.0 / 7.0);
    }

    void picksTheNearestUsableReference()
    {
        Harness h = sample();
        QCOMPARE(calc::nearestReference(h, QPointF(0, 0))->id, u"r1"_s);
        QCOMPARE(calc::nearestReference(h, QPointF(800, 0))->id, u"r2"_s);
        h.photo->references[0].lengthMm = 0; // no scale
        QCOMPARE(calc::nearestReference(h, QPointF(0, 0))->id, u"r2"_s);
        h.photo.reset();
        QVERIFY(!calc::nearestReference(h, QPointF(0, 0)));
    }

    void reportsAMissingReference()
    {
        Harness h = sample();
        auto count = [&] {
            const auto problems = calc::findProblems(h, h.library);
            return std::count_if(problems.begin(), problems.end(), [](const calc::Problem &p) {
                return p.kind == calc::Problem::Kind::PhotoReferenceMissing && p.itemId == u"s";
            });
        };
        QCOMPARE(count(), 0);
        h.photo->references.erase(h.photo->references.begin());
        QCOMPARE(count(), 1);
        h.layoutSegments[0].photoReferenceId.clear();
        QCOMPARE(count(), 0);
    }

    void savesAndLoads()
    {
        Harness h = sample();
        h.layoutSegments[0].photoExtraMm = 12.5;
        h.photo->extra[u"later"_s] = true;
        h.photo->references[0].extra[u"later"_s] = 1;
        QTemporaryDir dir;
        const QString path = dir.filePath(u"p.tbh"_s);
        QString error;
        QVERIFY2(io::writeTbhFile(path, h, &error), qPrintable(error));
        const auto loaded = io::readTbhFile(path, &error);
        QVERIFY2(loaded, qPrintable(error));
        QCOMPARE(loaded->photo->jpeg, h.photo->jpeg);
        QVERIFY(loaded->photo == h.photo);
        QVERIFY(loaded->layoutSegments == h.layoutSegments);
        QVERIFY(loaded->otherEntries.empty());
        // Without a photo nothing is written for it.
        h.photo.reset();
        QVERIFY(!io::serializeHarness(h).contains(u"layout-photo.json"_s));
        QVERIFY(!io::serializeHarness(h).contains(u"layout-photo.jpg"_s));
    }

    void movesPointsWithThePhoto()
    {
        // 200 x 100 at (10, 20), drawn twice as large at (0, 0): (60, 70) is 50, 50 into the
        // photo, so 100, 100 into the new one. A reference from 0 to 40 units into it, now 80.
        LayoutPhoto photo;
        photo.position = {10, 20};
        photo.size = {200, 100};
        photo.references = {PhotoReference{u"r"_s, {}, {10, 20}, {50, 20}, 100, {}}};
        const QRectF rect(0, 0, 400, 200);
        QCOMPARE(calc::movedWithPhoto(photo, rect, {60, 70}), QPointF(100, 100));
        const LayoutPhoto placed = calc::photoAt(photo, rect);
        QCOMPARE(placed.position, QPointF(0, 0));
        QCOMPARE(placed.size, QSizeF(400, 200));
        QCOMPARE(placed.references[0].a, QPointF(0, 0));
        QCOMPARE(placed.references[0].b, QPointF(80, 0));
        QCOMPARE(placed.references[0].lengthMm, 100.0);
    }

    void refusesADamagedPhotoEntry_data()
    {
        QTest::addColumn<QByteArray>("json");
        QTest::newRow("not an object") << QByteArray("[]");
        QTest::newRow("no size") << QByteArray(R"({"position":{"x":0,"y":0}})");
        QTest::newRow("empty size") << QByteArray(R"({"position":{"x":0,"y":0},"size":{"width":0,"height":5}})");
        QTest::newRow("same id twice") << QByteArray(
            R"({"position":{"x":0,"y":0},"size":{"width":9,"height":5},"references":[
                {"id":"r","a":{"x":0,"y":0},"b":{"x":1,"y":0}},{"id":"r","a":{"x":0,"y":0},"b":{"x":1,"y":0}}]})");
    }
    void refusesADamagedPhotoEntry()
    {
        QFETCH(QByteArray, json);
        auto entries = io::serializeHarness(sample());
        entries[u"layout-photo.json"_s] = json;
        QString error;
        QVERIFY(!io::deserializeHarness(entries, &error));
        QVERIFY(!error.isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestPhotoMeasure)
#include "tst_photomeasure.moc"
