// SPDX-License-Identifier: GPL-3.0-or-later
#include "SampleHarness.h"
#include "calc/WireLength.h"

#include <QLocale>
#include <QTest>

using namespace tbh;
using namespace tbh::calc;
using namespace Qt::StringLiterals;

using namespace tbh::testing;


class TestWireLength : public QObject
{
    Q_OBJECT

private slots:
    void rounding()
    {
        QCOMPARE(roundUpToIncrement(808.5, 5), 810.0);
        QCOMPARE(roundUpToIncrement(810.0, 5), 810.0);
        QCOMPARE(roundUpToIncrement(100.0000000001, 1), 100.0); // float noise is not a step
        QCOMPARE(roundUpToIncrement(100.01, 1), 101.0);
        QCOMPARE(roundUpToIncrement(12.34, 0), 12.34); // no rounding
        // Inches: 1/16 in = 25.4 / 16 = 1.5875 mm. 6 in = 152.4 = 96 sixteenths: stays (1 mm
        // steps made it 153 = 6.02 in). 6.01 in = 152.654: up to 97 sixteenths = 153.9875.
        QCOMPARE(standardRoundingMm(Units::Inches), 1.5875);
        QCOMPARE(standardRoundingMm(Units::Millimeters), 1.0);
        QCOMPARE(standardRoundingMm(Units::Centimeters), 1.0);
        QCOMPARE(roundUpToIncrement(152.4, 1.5875), 152.4);
        QCOMPARE(roundUpToIncrement(152.654, 1.5875), 153.9875);
    }

    void pinToPin()
    {
        const Harness h = sample();
        const LayoutGraph g(h);
        const WireLength l = wireLength(h, g, wireById(h, u"w1"_s));
        // base 300 + 450 = 750; ends 10 + 10 = 20; loop 770 * 5 % = 38.5;
        // total 808.5; cut rounds up to 810.
        QCOMPARE(l.status, RouteStatus::Ok);
        QCOMPARE(l.segmentIds, (std::vector<QString>{u"seg1"_s, u"seg2"_s}));
        QCOMPARE(l.baseMm, 750.0);
        QCOMPARE(l.endAllowanceAMm, 10.0);
        QCOMPARE(l.endAllowanceBMm, 10.0);
        QCOMPARE(l.serviceLoopMm, 38.5);
        QCOMPARE(l.totalMm, 808.5);
        QCOMPARE(l.cutMm, 810.0);
        QVERIFY(!l.overridden);
    }

    void pinToSplice()
    {
        const Harness h = sample();
        const WireLength l = wireLength(h, LayoutGraph(h), wireById(h, u"w2"_s));
        // base 300 + 120 = 420; ends 10 + 5 = 15; 435 * 1.05 = 456.75; cut 460.
        QCOMPARE(l.baseMm, 420.0);
        QCOMPARE(l.totalMm, 456.75);
        QCOMPARE(l.cutMm, 460.0);
    }

    void spliceToFlyingLead()
    {
        const Harness h = sample();
        const WireLength l = wireLength(h, LayoutGraph(h), wireById(h, u"w3"_s));
        // The lead segment counts: base 80; ends 5 + 0 = 5; 85 * 1.05 = 89.25; cut 90.
        QCOMPARE(l.baseMm, 80.0);
        QCOMPARE(l.totalMm, 89.25);
        QCOMPARE(l.cutMm, 90.0);
    }

    void freeEndKindPicksAllowance()
    {
        Harness h = sample();
        h.freeEnds[0].kind = FreeEndKind::RingTerminal;
        const WireLength l = wireLength(h, LayoutGraph(h), h.wires[2]);
        // base 80; ends 5 + 15 = 20; 100 * 1.05 = 105; cut 105.
        QCOMPARE(l.totalMm, 105.0);
        QCOMPARE(l.cutMm, 105.0);
    }

    void overrideWins()
    {
        const Harness h = sample();
        const WireLength l = wireLength(h, LayoutGraph(h), wireById(h, u"w4"_s));
        // Routed like w1 (808.5 before override) but the manual 1000 mm is the cut length.
        QVERIFY(l.overridden);
        QCOMPARE(l.totalMm, 808.5);
        QCOMPARE(l.cutMm, 1000.0);
        QVERIFY(l.isKnown());
    }

    void unplacedEnd()
    {
        const Harness h = sample();
        const WireLength l = wireLength(h, LayoutGraph(h), wireById(h, u"w5"_s));
        QCOMPARE(l.status, RouteStatus::EndBNotInLayout);
        QVERIFY(!l.isKnown());
    }

    void noPath()
    {
        Harness h = sample();
        h.layoutSegments.erase(h.layoutSegments.begin() + 1); // drop seg2
        QCOMPARE(LayoutGraph(h).route(wireById(h, u"w1"_s)).status, RouteStatus::NoPath);
    }

    void cycleUsesShortestPathAndOverride()
    {
        Harness h = sample();
        h.layoutSegments.push_back(segment(u"direct"_s, u"n1"_s, u"n3"_s, 500));
        const LayoutGraph g(h);
        // 500 direct beats 300 + 450.
        QCOMPARE(wireLength(h, g, h.wires[0]).baseMm, 500.0);

        Wire forced = h.wires[0];
        forced.routeSegmentIds = {u"seg1"_s, u"seg2"_s};
        QCOMPARE(wireLength(h, g, forced).baseMm, 750.0);

        forced.routeSegmentIds = {u"seg1"_s, u"seg3"_s}; // ends at the splice, not the sensor
        QCOMPARE(g.route(forced).status, RouteStatus::InvalidOverride);
    }

    // A branch without a length: no cut length, not the short sum of the others. The route
    // itself stands (highlighting and bundles use it).
    void segmentWithoutLength()
    {
        Harness h = sample();
        h.layoutSegments[1].lengthMm = 0; // seg2, on w1 and w4: only seg1's 300 is known
        const LayoutGraph g(h);
        const WireLength l = wireLength(h, g, wireById(h, u"w1"_s));
        QCOMPARE(l.status, RouteStatus::SegmentWithoutLength);
        QVERIFY(!l.isKnown());
        QCOMPARE(l.segmentIds, (std::vector<QString>{u"seg1"_s, u"seg2"_s}));
        QVERIFY(!routeStatusReason(h, wireById(h, u"w1"_s), l.status).isEmpty());
        QCOMPARE(g.route(wireById(h, u"w1"_s)).status, RouteStatus::Ok);
        // w2 does not use it: (300 + 120 + 10 + 5) * 1.05 = 456.75, up to 460.
        QCOMPARE(wireLength(h, g, wireById(h, u"w2"_s)).cutMm, 460.0);
        // A typed length still counts.
        const WireLength typed = wireLength(h, g, wireById(h, u"w4"_s));
        QVERIFY(typed.isKnown());
        QCOMPARE(typed.cutMm, 1000.0);
        // Cables: w1 + w4 share seg2 (unknown); w1 + w2 share only seg1 (300).
        QVERIFY(!cableRunLengthMm(g, h, cable(u"a"_s, {}, {u"w1"_s, u"w4"_s})));
        QCOMPARE(cableRunLengthMm(g, h, cable(u"b"_s, {}, {u"w1"_s, u"w2"_s})), std::optional(300.0));
        // One problem for it, on the segment; its wires are not called unrouted.
        for (const Problem &p : findProblems(h, h.library))
            QVERIFY(p.kind != Problem::Kind::UnroutedWire || p.itemId == u"w5"_s);
    }

    void sameNodeBothEnds()
    {
        Harness h = sample();
        h.wires.push_back(wire(u"loop"_s, PinRef{u"ecu"_s, u"ecu1"_s}, PinRef{u"ecu"_s, u"ecu2"_s}));
        const WireLength l = wireLength(h, LayoutGraph(h), h.wires.back());
        // base 0; ends 10 + 10 = 20; 20 * 1.05 = 21; cut 25.
        QCOMPARE(l.status, RouteStatus::Ok);
        QCOMPARE(l.baseMm, 0.0);
        QCOMPARE(l.cutMm, 25.0);
    }

    void segmentUsage()
    {
        const Harness h = sample();
        const auto usage = wiresBySegment(h, LayoutGraph(h));
        // seg1 carries w1, w2, w4 (w3 starts at the splice; w5 is unrouted).
        QCOMPARE(usage.value(u"seg1"_s), (std::vector<QString>{u"w1"_s, u"w2"_s, u"w4"_s}));
        QCOMPARE(usage.value(u"seg2"_s), (std::vector<QString>{u"w1"_s, u"w4"_s}));
        QCOMPARE(usage.value(u"seg3"_s), (std::vector<QString>{u"w2"_s}));
        QCOMPARE(usage.value(u"seg4"_s), (std::vector<QString>{u"w3"_s}));
    }

    void pointAlongRoute()
    {
        const Harness h = sample();
        const LayoutGraph g(h);
        const Wire &w1 = wireById(h, u"w1"_s); // n1 --seg1 300-- n2 --seg2 450-- n3
        // 100 from end A: inside seg1, 100 from n1 (its node A).
        auto p = calc::pointAlongRoute(g, w1, false, 100);
        QVERIFY(p);
        QCOMPARE(p->segmentId, u"seg1"_s);
        QVERIFY(p->fromNodeA);
        QCOMPARE(p->offsetMm, 100.0);
        // 300 from end A is exactly the branch point n2.
        p = calc::pointAlongRoute(g, w1, false, 300);
        QVERIFY(p);
        QCOMPARE(p->atNodeId, u"n2"_s);
        QVERIFY(p->segmentId.isEmpty());
        // 500 from end A: 500 - 300 = 200 into seg2 from n2 (its node A).
        p = calc::pointAlongRoute(g, w1, false, 500);
        QVERIFY(p);
        QCOMPARE(p->segmentId, u"seg2"_s);
        QVERIFY(p->fromNodeA);
        QCOMPARE(p->offsetMm, 200.0);
        // 100 from end B (n3): inside seg2, 100 from n3, which is seg2's node B.
        p = calc::pointAlongRoute(g, w1, true, 100);
        QVERIFY(p);
        QCOMPARE(p->segmentId, u"seg2"_s);
        QVERIFY(!p->fromNodeA);
        QCOMPARE(p->offsetMm, 100.0);
        // Not strictly between the ends: 0, the full 750, beyond it; unrouted w5.
        QVERIFY(!calc::pointAlongRoute(g, w1, false, 0));
        QVERIFY(!calc::pointAlongRoute(g, w1, false, 750));
        QVERIFY(!calc::pointAlongRoute(g, w1, false, 800));
        QVERIFY(!calc::pointAlongRoute(g, wireById(h, u"w5"_s), false, 10));
    }

    void factoryParts()
    {
        Harness h = sample();
        h.wires[0].factory = true; // w1
        h.wires[3].factory = true; // w4
        h.connectors[2].factory = true; // lamp, placed below with no segments
        h.layoutNodes.push_back(node(u"n6"_s, LayoutNodeType::Connector, u"lamp"_s));
        const LayoutGraph g(h);
        const FactoryParts parts = factoryOnlyParts(h, wiresBySegment(h, g));
        // seg1 also carries w2 (not factory); seg2 carries only w1 and w4.
        QCOMPARE(parts.segmentIds, QSet<QString>{u"seg2"_s});
        // n3 has only seg2; n2 and n1 also have seg1; n6 is a factory connector on its own.
        QCOMPARE(parts.nodeIds, (QSet<QString>{u"n3"_s, u"n6"_s}));

        // An empty segment (no routed wires) counts only between two factory connectors:
        // n3 (sensor) - n6 (lamp) once the sensor is factory; n1 (ecu, not factory) - n6 never.
        // Both are long (5000 mm) so no wire takes them as a shortcut.
        h.layoutSegments.push_back(LayoutSegment{u"seg5"_s, u"n3"_s, u"n6"_s, 5000, {}, {}, SleevingCoverage::Full,
                                                 std::nullopt, {}});
        h.layoutSegments.push_back(LayoutSegment{u"seg6"_s, u"n1"_s, u"n6"_s, 5000, {}, {}, SleevingCoverage::Full,
                                                 std::nullopt, {}});
        h.connectors[1].factory = true; // sensor
        const LayoutGraph g2(h);
        const FactoryParts empty = factoryOnlyParts(h, wiresBySegment(h, g2));
        QCOMPARE(empty.segmentIds, (QSet<QString>{u"seg2"_s, u"seg5"_s}));
        // n6 now also has seg6 (not factory), so it is no longer faded; n3 has seg2 and seg5.
        QCOMPARE(empty.nodeIds, QSet<QString>{u"n3"_s});
    }

    void nearestFactoryConnector()
    {
        Harness h = sample();
        QVERIFY(!calc::nearestFactoryConnector(h, LayoutGraph(h), u"n4"_s)); // none is factory
        h.connectors[0].factory = true; // ecu (n1)
        h.connectors[1].factory = true; // sensor (n3)
        // From the splice n4: ecu 120 + 300 = 420, sensor 120 + 450 = 570.
        auto nearest = calc::nearestFactoryConnector(h, LayoutGraph(h), u"n4"_s);
        QVERIFY(nearest);
        QCOMPARE(nearest->connectorId, u"ecu"_s);
        QCOMPARE(nearest->distanceMm, 420.0);
        h.connectors[0].factory = false;
        nearest = calc::nearestFactoryConnector(h, LayoutGraph(h), u"n4"_s);
        QVERIFY(nearest);
        QCOMPARE(nearest->connectorId, u"sensor"_s);
        QCOMPARE(nearest->distanceMm, 570.0);
    }

    void spliceRunLength()
    {
        Harness h = sample();
        // n4 sits between branch n2 and flying lead n5: seg3 120 + seg4 80 = 200.
        QCOMPARE(spliceRunLengthMm(h, u"n4"_s), std::optional<double>(200.0));
        // Not a pass-through splice: a branch node, and an unknown node.
        QCOMPARE(spliceRunLengthMm(h, u"n2"_s), std::nullopt);
        QCOMPARE(spliceRunLengthMm(h, u"nope"_s), std::nullopt);

        // A second splice n6 in the run (n4 --50-- n6 --30-- n5) extends it:
        // 120 + 50 + 30 = 200 from either splice.
        h.splices.push_back(Splice{u"sp2"_s, u"S2"_s, {}, {}});
        h.layoutNodes.push_back(node(u"n6"_s, LayoutNodeType::Splice, u"sp2"_s));
        h.layoutSegments[3] = segment(u"seg4"_s, u"n4"_s, u"n6"_s, 50);
        h.layoutSegments.push_back(segment(u"seg5"_s, u"n6"_s, u"n5"_s, 30));
        QCOMPARE(spliceRunLengthMm(h, u"n4"_s), std::optional<double>(200.0));
        QCOMPARE(spliceRunLengthMm(h, u"n6"_s), std::optional<double>(200.0));

        // A segment without a length leaves the total unknown.
        h.layoutSegments[4].lengthMm = 0;
        QCOMPARE(spliceRunLengthMm(h, u"n4"_s), std::nullopt);

        // A splice at the end of a stub (one segment) is not in a run.
        h.layoutSegments.pop_back();
        QCOMPARE(spliceRunLengthMm(h, u"n6"_s), std::nullopt);
    }

    void splicePosition()
    {
        Harness h = sample();
        // n4 sits between branch n2 (seg3 120) and flying lead n5 (seg4 80); neither end is a
        // connector, so the nearer: n5 at 80.
        auto at = splicePositionInRun(h, u"n4"_s);
        QVERIFY(at);
        QCOMPARE(at->fromNodeId, u"n5"_s);
        QCOMPARE(at->distanceMm, 80.0);
        QVERIFY(!splicePositionInRun(h, u"n2"_s)); // not a splice
        QVERIFY(!splicePositionInRun(h, u"nope"_s));

        // The CAN bus layout from the hands-on test, in inches: J1 --2-- S1 --1-- S2 --7--
        // branch, then 20 to J2 and 40 to J3.
        const double in = 25.4;
        Harness can;
        can.connectors = {connector(u"j1"_s, 2), connector(u"j2"_s, 2), connector(u"j3"_s, 2)};
        can.splices = {Splice{u"s1"_s, u"S1"_s, {}, {}}, Splice{u"s2"_s, u"S2"_s, {}, {}}};
        can.layoutNodes = {node(u"nj1"_s, LayoutNodeType::Connector, u"j1"_s),
                           node(u"ns1"_s, LayoutNodeType::Splice, u"s1"_s),
                           node(u"ns2"_s, LayoutNodeType::Splice, u"s2"_s), node(u"nb"_s, LayoutNodeType::Branch, {}),
                           node(u"nj2"_s, LayoutNodeType::Connector, u"j2"_s),
                           node(u"nj3"_s, LayoutNodeType::Connector, u"j3"_s)};
        can.layoutSegments = {segment(u"a"_s, u"nj1"_s, u"ns1"_s, 2 * in), segment(u"b"_s, u"ns1"_s, u"ns2"_s, 1 * in),
                              segment(u"c"_s, u"ns2"_s, u"nb"_s, 7 * in), segment(u"d"_s, u"nb"_s, u"nj2"_s, 20 * in),
                              segment(u"e"_s, u"nb"_s, u"nj3"_s, 40 * in)};
        // S1: 2 from J1. S2: 2 + 1 = 3 from J1 (the branch, 7 away, is not a connector).
        at = splicePositionInRun(can, u"ns1"_s);
        QCOMPARE(at->fromNodeId, u"nj1"_s);
        QCOMPARE(at->distanceMm, 2 * in);
        at = splicePositionInRun(can, u"ns2"_s);
        QCOMPARE(at->fromNodeId, u"nj1"_s);
        QCOMPARE(at->distanceMm, 3 * in);
        // S2 near the branch (J1 --2-- S1 --7-- S2 --1-- branch): still from J1, 2 + 7 = 9,
        // although the branch is nearer.
        can.layoutSegments[1].lengthMm = 7 * in;
        can.layoutSegments[2].lengthMm = 1 * in;
        at = splicePositionInRun(can, u"ns2"_s);
        QCOMPARE(at->fromNodeId, u"nj1"_s);
        QCOMPARE(at->distanceMm, 9 * in);

        // Connectors at both ends: the nearer. J1 --2-- S1 --7-- S2 --1-- J2 (branch gone).
        can.layoutSegments[2].nodeB = u"nj2"_s;
        can.layoutSegments.resize(3);
        at = splicePositionInRun(can, u"ns1"_s);
        QCOMPARE(at->fromNodeId, u"nj1"_s);
        QCOMPARE(at->distanceMm, 2 * in);
        at = splicePositionInRun(can, u"ns2"_s);
        QCOMPARE(at->fromNodeId, u"nj2"_s);
        QCOMPARE(at->distanceMm, 1 * in);

        // A segment without a length: unknown.
        can.layoutSegments[1].lengthMm = 0;
        QVERIFY(!splicePositionInRun(can, u"ns1"_s));
        // A loop of splices has no ends.
        Harness loop;
        loop.splices = {Splice{u"s1"_s, u"S1"_s, {}, {}}, Splice{u"s2"_s, u"S2"_s, {}, {}}};
        loop.layoutNodes = {node(u"ns1"_s, LayoutNodeType::Splice, u"s1"_s), node(u"ns2"_s, LayoutNodeType::Splice, u"s2"_s)};
        loop.layoutSegments = {segment(u"a"_s, u"ns1"_s, u"ns2"_s, 10), segment(u"b"_s, u"ns2"_s, u"ns1"_s, 10)};
        QVERIFY(!splicePositionInRun(loop, u"ns1"_s));
    }

    // #16 length check (D12-6 a, D12-7 a, Dale: slack configurable). For a supplied wire,
    // once routed: needed = routed base + end allowances (no service loop, no rounding).
    // Hand-worked on sample(): w1 ECU 1 - SENSOR 1, base 750, ends 10 + 10: needed 770 mm.
    // Errors: supplied shorter than needed; a typed Trim to longer than the supplied length,
    // or shorter than needed. Warning (slack): only both ends crimped, supplied > needed +
    // max(20 % = 154, 6 in = 152.4) = 924 mm.
    void suppliedLengthProblems()
    {
        Harness base = sample();
        base.info.units = Units::Millimeters;
        auto lead = [&](double supplied, std::optional<double> trim, bool bothCrimped) {
            Harness h = base;
            Wire &w = h.wires[0];
            w.premade = PremadeTag{u"PT-1"_s, u"i1"_s};
            w.crimpA = u""_s;
            if (bothCrimped)
                w.crimpB = u""_s;
            w.lengthOverrideMm = supplied;
            w.trimToMm = trim;
            return h;
        };
        auto ofKind = [](const std::vector<Problem> &all, Problem::Kind kind) {
            std::vector<Problem> found;
            for (const Problem &p : all)
                if (p.kind == kind)
                    found.push_back(p);
            return found;
        };
        auto lengthProblems = [&](const Harness &h, const ProblemOptions &options = {}) {
            const auto all = findProblems(h, h.library, options);
            auto found = ofKind(all, Problem::Kind::SuppliedTooShort);
            for (const Problem &p : ofKind(all, Problem::Kind::SuppliedSlack))
                found.push_back(p);
            return found;
        };

        // Too short: 700 < 770.
        auto found = lengthProblems(lead(700, std::nullopt, false));
        QCOMPARE(found.size(), size_t(1));
        QCOMPARE(found[0].kind, Problem::Kind::SuppliedTooShort);
        QCOMPARE(found[0].itemId, u"w1"_s);
        QVERIFY(found[0].error);
        QVERIFY2(found[0].message.contains(u"700 mm"_s) && found[0].message.contains(u"770 mm"_s)
                     && found[0].message.contains(u"PT-1"_s),
                 qPrintable(found[0].message));
        // Exactly enough is fine; long with a bare end is fine (it is trimmed).
        QVERIFY(lengthProblems(lead(770, std::nullopt, false)).empty());
        QVERIFY(lengthProblems(lead(3000, std::nullopt, false)).empty());
        // Trim to: longer than supplied, or shorter than needed: errors; in between: fine.
        // Lengths as the app writes them (the locale's digit grouping, e.g. "1,300 mm").
        auto mmText = [](int mm) { return QLocale().toString(mm) + u" mm"_s; };
        found = lengthProblems(lead(1200, 1300.0, false));
        QCOMPARE(found.size(), size_t(1));
        QVERIFY(found[0].error);
        QVERIFY2(found[0].message.contains(mmText(1300)) && found[0].message.contains(mmText(1200)),
                 qPrintable(found[0].message));
        found = lengthProblems(lead(1200, 750.0, false));
        QCOMPARE(found.size(), size_t(1));
        QVERIFY2(found[0].message.contains(u"750 mm"_s) && found[0].message.contains(u"770 mm"_s),
                 qPrintable(found[0].message));
        QVERIFY(lengthProblems(lead(1200, 800.0, false)).empty());

        // Slack, both ends crimped: 1000 > 924 warns (not an error); 900 does not.
        found = lengthProblems(lead(1000, std::nullopt, true));
        QCOMPARE(found.size(), size_t(1));
        QCOMPARE(found[0].kind, Problem::Kind::SuppliedSlack);
        QVERIFY(!found[0].error);
        QVERIFY2(found[0].message.contains(u"230 mm"_s), qPrintable(found[0].message)); // 1000 - 770 extra
        QVERIFY(lengthProblems(lead(900, std::nullopt, true)).empty());
        // A typed Trim to means nothing on a fixed-length cord.
        QVERIFY(ofKind(findProblems(lead(900, 100.0, true), base.library), Problem::Kind::SuppliedTooShort).empty());
        // Too short wins over slack thinking on a cord too.
        QCOMPARE(lengthProblems(lead(700, std::nullopt, true)).front().kind, Problem::Kind::SuppliedTooShort);
        // Preferences: off; 50 % (770 + 385 = 1155); 300 mm minimum (770 + 300 = 1070).
        QVERIFY(lengthProblems(lead(1000, std::nullopt, true), ProblemOptions{false, 20, 152.4}).empty());
        QVERIFY(lengthProblems(lead(1000, std::nullopt, true), ProblemOptions{true, 50, 152.4}).empty());
        QVERIFY(lengthProblems(lead(1000, std::nullopt, true), ProblemOptions{true, 20, 300}).empty());
        QCOMPARE(lengthProblems(lead(1200, std::nullopt, true), ProblemOptions{true, 50, 152.4}).size(), size_t(1));

        // Not checked: an untagged wire (its length override is what it is cut to), a
        // supplied wire without a supplied length, and one not routed (already a problem).
        Harness plain = base;
        plain.wires[0].lengthOverrideMm = 100.0;
        QVERIFY(lengthProblems(plain).empty());
        Harness noLength = lead(700, std::nullopt, false);
        noLength.wires[0].lengthOverrideMm.reset();
        QVERIFY(lengthProblems(noLength).empty());
        Harness unrouted = base;
        for (Wire &w : unrouted.wires)
            if (w.id == u"w5"_s) { // LAMP is not in the layout
                w.premade = PremadeTag{u"PC-1"_s, u"i2"_s};
                w.lengthOverrideMm = 10.0;
            }
        QVERIFY(lengthProblems(unrouted).empty());
        // Every other problem stays a warning (as the panel showed them so far).
        for (const Problem &p : findProblems(base, base.library))
            QVERIFY(!p.error);
    }

    // 4b (PM: (a), a warning): a placed copy with fewer tagged pieces than its tags record is
    // incomplete; one warning per copy, on a piece that is left. Copies without a count
    // (files from before) are not checked.
    void incompletePremadeCopies()
    {
        Harness h = sample(); // J1, J2 (+ LAMP etc.), w1 J1:1-J2:1, w2 J1:2-S1, w3 S1-F1, ...
        const PremadeTag tag{u"PT-1"_s, u"i1"_s, {}, 3};
        h.connectors[0].premade = tag; // J1
        h.wires[0].premade = tag;      // w1
        h.wires[1].premade = tag;      // w2
        auto incomplete = [](const Harness &harness) {
            std::vector<Problem> found;
            for (const Problem &p : findProblems(harness, harness.library))
                if (p.kind == Problem::Kind::IncompletePremade)
                    found.push_back(p);
            return found;
        };
        QVERIFY(incomplete(h).empty()); // whole: 3 of 3
        Harness missing = h;
        missing.wires.erase(missing.wires.begin() + 1); // w2 deleted
        auto found = incomplete(missing);
        QCOMPARE(found.size(), size_t(1));
        QVERIFY(!found[0].error); // a warning: an unused lead may go on purpose
        QCOMPARE(found[0].itemId, missing.connectors[0].id); // a piece that is left
        QVERIFY2(found[0].message.contains(u"PT-1"_s) && found[0].message.contains(u"2 of its 3"_s),
                 qPrintable(found[0].message));
        // Two copies: only the broken one; a copy with only wires left points at a wire.
        Harness two = missing;
        Wire other = h.wires[2];
        other.premade = PremadeTag{u"PT-1"_s, u"i2"_s, {}, 2};
        two.wires.push_back(other);
        two.connectors[0].premade = {};
        found = incomplete(two);
        QCOMPARE(found.size(), size_t(2)); // i1: 1 of 3, i2: 1 of 2
        QCOMPARE(found[0].itemId, two.wires[0].id);
        // No count (a file from before): not checked. More than counted (pasted twice): fine.
        Harness uncounted = missing;
        for (Connector &c : uncounted.connectors)
            c.premade.pieces = 0;
        for (Wire &w : uncounted.wires)
            w.premade.pieces = 0;
        QVERIFY(incomplete(uncounted).empty());
        Harness extra = h;
        extra.wires[2].premade = tag;
        QVERIFY(incomplete(extra).empty());
    }

    void problems()
    {
        Harness h = sample();
        h.layoutSegments[3].lengthMm = 0;
        const auto problems = findProblems(h, h.library);
        QCOMPARE(problems.size(), size_t(3));
        QCOMPARE(problems[0].kind, Problem::Kind::UnroutedWire);
        QCOMPARE(problems[0].itemId, u"w5"_s);
        QVERIFY(problems[0].message.contains(u"LAMP"_s));
        // LAMP (wired by w5) has no layout node.
        QCOMPARE(problems[1].kind, Problem::Kind::ConnectorNotInLayout);
        QCOMPARE(problems[1].itemId, u"lamp"_s);
        QCOMPARE(problems[1].message, u"Connector LAMP is not placed in the layout, so its wires have no length."_s);
        QCOMPARE(problems[2].kind, Problem::Kind::SegmentWithoutLength);
        QCOMPARE(problems[2].itemId, u"seg4"_s);

        // An unwired connector gets the short message; a placed one none.
        h.wires.erase(std::remove_if(h.wires.begin(), h.wires.end(), [](const Wire &w) { return w.id == u"w5"_s; }),
                      h.wires.end());
        auto found = findProblems(h, h.library);
        QCOMPARE(found[0].message, u"Connector LAMP is not placed in the layout."_s);
        LayoutNode lamp;
        lamp.id = u"nl"_s;
        lamp.type = LayoutNodeType::Connector;
        lamp.refId = u"lamp"_s;
        h.layoutNodes.push_back(lamp);
        found = findProblems(h, h.library);
        QVERIFY(std::none_of(found.begin(), found.end(), [](const Problem &p) {
            return p.kind == Problem::Kind::ConnectorNotInLayout;
        }));
    }

    // A built twisted cable's conductors get the twist take-up (default 5 % of the run);
    // bought or untwisted cables do not.
    void twistTakeUp()
    {
        Harness h = sample();
        h.cables = {cable(u"tp"_s, u"TP"_s, {u"w1"_s, u"w4"_s})}; // twisted, built
        const LayoutGraph g(h);
        WireLength l = wireLength(h, g, wireById(h, u"w1"_s));
        // base 750; ends 20; twist 750 * 5 % = 37.5; loop (750 + 20 + 37.5) * 5 % = 40.375;
        // total 847.875; cut rounds up to 850.
        QCOMPARE(l.twistTakeUpMm, 37.5);
        QCOMPARE(l.serviceLoopMm, 40.375);
        QCOMPARE(l.totalMm, 847.875);
        QCOMPARE(l.cutMm, 850.0);
        QVERIFY(isTwistedByBuilder(h, u"w4"_s));
        QVERIFY(!isTwistedByBuilder(h, u"w2"_s));

        // Take-up 10 %: twist 75; loop (750 + 20 + 75) * 5 % = 42.25; total 887.25; cut 890.
        h.settings.twistTakeUpPercent = 10;
        QCOMPARE(wireLength(h, g, wireById(h, u"w1"_s)).cutMm, 890.0);

        // Bought (twisted at the factory) or not twisted: no take-up, 810 as in pinToPin.
        h.cables[0].source = CableSource::Bought;
        QCOMPARE(wireLength(h, g, wireById(h, u"w1"_s)).cutMm, 810.0);
        h.cables[0].source = CableSource::Built;
        h.cables[0].twisted = false;
        QCOMPARE(wireLength(h, g, wireById(h, u"w1"_s)).cutMm, 810.0);
        // A shield is no conductor: no take-up.
        h.cables[0].twisted = true;
        h.cables[0].shieldWireId = u"w2"_s;
        QCOMPARE(wireLength(h, g, wireById(h, u"w2"_s)).twistTakeUpMm, 0.0);
    }

    // The run a cable's conductors share: segments every conductor is routed through.
    void cableRunLength()
    {
        Harness h = sample();
        const LayoutGraph g(h);
        // w1 and w4 both run seg1 + seg2: 300 + 450 = 750.
        QCOMPARE(cableRunLengthMm(g, h, cable(u"a"_s, {}, {u"w1"_s, u"w4"_s})), std::optional(750.0));
        // w1 (seg1, seg2) and w2 (seg1, seg3) share seg1: 300.
        QCOMPARE(cableRunLengthMm(g, h, cable(u"b"_s, {}, {u"w1"_s, u"w2"_s})), std::optional(300.0));
        // w5 is not routed: unknown.
        QVERIFY(!cableRunLengthMm(g, h, cable(u"c"_s, {}, {u"w1"_s, u"w5"_s})));
    }

    void cableProblems()
    {
        Harness h = sample();
        Cable split = cable(u"split"_s, u"TP1"_s, {u"w1"_s, u"w2"_s}); // w2 leaves at the branch
        Cable pair = cable(u"pair"_s, u"TP2"_s, {u"w1"_s, u"w4"_s});   // same route: fine
        Cable bought = cable(u"bought"_s, u"CAN"_s, {u"w1"_s, u"w2"_s});
        bought.twisted = false; // not twisted: a split is fine
        bought.source = CableSource::Bought;
        Cable withOd = bought;
        withOd.id = u"od"_s;
        withOd.jacketOdMm = 4.5;
        h.cables = {split, pair, bought, withOd};
        std::vector<Problem> found;
        for (const Problem &p : findProblems(h, h.library)) {
            if (p.kind == Problem::Kind::CableSplit || p.kind == Problem::Kind::CableWithoutDiameter)
                found.push_back(p);
        }
        QCOMPARE(found.size(), size_t(2));
        QCOMPARE(found[0].kind, Problem::Kind::CableSplit);
        QCOMPARE(found[0].itemId, u"split"_s);
        QVERIFY(found[0].message.contains(u"TP1"_s));
        QCOMPARE(found[1].kind, Problem::Kind::CableWithoutDiameter);
        QCOMPARE(found[1].itemId, u"bought"_s);
    }

    void duplicateCircuitIds()
    {
        Harness h = sample();
        h.wires[0].circuitId = u"C001"_s;
        h.wires[1].circuitId = u"c001"_s; // same id, other case
        h.wires[2].circuitId = u"C001"_s; // third use: still one problem for the id
        h.wires[3].circuitId = u"C002"_s;
        std::vector<Problem> found;
        for (const Problem &p : findProblems(h, h.library)) {
            if (p.kind == Problem::Kind::DuplicateCircuitId)
                found.push_back(p);
        }
        QCOMPARE(found.size(), size_t(1));
        QCOMPARE(found[0].itemId, h.wires[1].id); // reported on its second wire
        QVERIFY(found[0].message.contains(u"c001"_s));
    }

    void duplicateLabels()
    {
        Harness h = sample(); // connectors ECU, SENSOR, LAMP; splice S1
        auto found = [&] {
            QStringList ids;
            for (const Problem &p : findProblems(h, h.library))
                if (p.kind == Problem::Kind::DuplicateLabel)
                    ids << p.itemId;
            return ids;
        };
        QCOMPARE(found(), QStringList());
        h.connectors[1].label = u"ecu "_s; // same name, other case and a space
        h.connectors[2].label = u"ECU"_s;  // third use: still one problem for the name
        QCOMPARE(found(), QStringList{h.connectors[1].id});
        h.splices.push_back(Splice{u"sp2"_s, u"S1"_s, {}, {}});
        QCOMPARE(found(), (QStringList{h.connectors[1].id, u"sp2"_s}));
        h.connectors[1].label.clear(); // no name is no clash
        h.connectors[2].label = u"S1"_s; // a connector and a splice may share one
        h.splices[1].label = u"S2"_s;
        QCOMPARE(found(), QStringList());
    }
};

QTEST_GUILESS_MAIN(TestWireLength)
#include "tst_wirelength.moc"
