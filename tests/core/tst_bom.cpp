// SPDX-License-Identifier: GPL-3.0-or-later
#include "SampleHarness.h"
#include "bom/Bom.h"
#include "bom/BomCsv.h"

#include <QTest>

using namespace tbh;
using namespace tbh::bom;
using namespace tbh::testing;

namespace {

const PartLine *findPart(const Bom &bom, PartCategory category, const QString &pn)
{
    for (const PartLine &p : bom.parts) {
        if (p.category == category && p.partNumber == pn)
            return &p;
    }
    return nullptr;
}

} // namespace

class TestBom : public QObject
{
    Q_OBJECT

private slots:
    void wireTotals()
    {
        const Bom bom = buildBom(bomSample(), bomLibrary());
        QCOMPARE(bom.wires.size(), size_t(2));
        const WireLine &red = bom.wires[0];
        QCOMPARE(red.baseColor, u"RED"_s);
        QCOMPARE(red.pieces, 2);
        QCOMPARE(red.lengthMm, 1270.0);          // 810 + 460
        QCOMPARE(red.lengthWithWasteMm, 1333.5); // 1270 * 1.05
        QCOMPARE(red.piecesWithoutLength, 0);
        const WireLine &black = bom.wires[1];
        QCOMPARE(black.pieces, 3);
        QCOMPARE(black.lengthMm, 1105.0);           // 105 + 1000; w5 unrouted
        QCOMPARE(black.lengthWithWasteMm, 1160.25); // 1105 * 1.05
        QCOMPARE(black.piecesWithoutLength, 1);
    }

    // #8: every connector of a housing gets its accessories (wedgelock, TPA...), quantity
    // times; factory connectors (already built) and housings not in the library get none.
    void housingAccessories()
    {
        Harness h = bomSample();
        QVERIFY(h.connectors.size() >= 3);
        h.connectors[0].partNumber = u"DT06-2S"_s;
        h.connectors[1].partNumber = u"DT06-2S"_s;
        h.connectors[2].partNumber = u"NOT-IN-LIBRARY"_s;
        Library library = bomLibrary();
        ConnectorPart housing;
        housing.partNumber = u"DT06-2S"_s;
        housing.cavityLabels = {u"1"_s, u"2"_s};
        housing.accessories = {HousingAccessory{u"Wedgelock"_s, u"W2S"_s, 1}, HousingAccessory{u"TPA"_s, u"T1"_s, 2}};
        library.connectorParts.push_back(housing);
        Bom bom = buildBom(h, library);
        const PartLine *wedgelock = findPart(bom, PartCategory::Accessory, u"W2S"_s);
        QVERIFY(wedgelock);
        QCOMPARE(wedgelock->quantity, 2); // 1 x 2 connectors
        QCOMPARE(wedgelock->description, u"Wedgelock"_s);
        QCOMPARE(wedgelock->references, (QStringList{h.connectors[0].label, h.connectors[1].label}));
        const PartLine *tpa = findPart(bom, PartCategory::Accessory, u"T1"_s);
        QVERIFY(tpa);
        QCOMPARE(tpa->quantity, 4); // 2 x 2 connectors
        QCOMPARE(tpa->references, (QStringList{h.connectors[0].label, h.connectors[1].label}));
        const auto accessoryLines = std::count_if(bom.parts.begin(), bom.parts.end(),
                                                  [](const PartLine &p) { return p.category == PartCategory::Accessory; });
        QCOMPARE(accessoryLines, 2);
        // Listed right after boots, before terminals.
        QVERIFY(PartCategory::Boot < PartCategory::Accessory && PartCategory::Accessory < PartCategory::Terminal);

        h.connectors[1].factory = true;
        bom = buildBom(h, library);
        QCOMPARE(findPart(bom, PartCategory::Accessory, u"W2S"_s)->quantity, 1);
        QCOMPARE(findPart(bom, PartCategory::Accessory, u"T1"_s)->quantity, 2);
    }

    void boots()
    {
        // Two connectors with boot B1 (described in the library), one factory connector with
        // a boot (already fitted: not counted).
        Harness h = bomSample();
        QVERIFY(h.connectors.size() >= 2);
        h.connectors[0].bootPartNumber = u"B1"_s;
        h.connectors[1].bootPartNumber = u" B1 "_s;
        Library library = bomLibrary();
        BootPart boot;
        boot.partNumber = u"B1"_s;
        boot.description = u"Straight boot"_s;
        library.bootParts = {boot};
        Bom bom = buildBom(h, library);
        const PartLine *line = findPart(bom, PartCategory::Boot, u"B1"_s);
        QVERIFY(line);
        QCOMPARE(line->quantity, 2);
        QCOMPARE(line->description, u"Straight boot"_s);
        QCOMPARE(line->references, (QStringList{h.connectors[0].label, h.connectors[1].label}));
        h.connectors[1].factory = true;
        bom = buildBom(h, library);
        QCOMPARE(findPart(bom, PartCategory::Boot, u"B1"_s)->quantity, 1);
    }

    void wasteFactorFromSettings()
    {
        Harness h = bomSample();
        h.settings.wasteFactorWirePercent = 10;
        h.settings.wasteFactorSleevingPercent = 0;
        const Bom bom = buildBom(h, bomLibrary());
        QCOMPARE(bom.wires[0].lengthWithWasteMm, 1397.0); // 1270 * 1.10
        QCOMPARE(bom.sleeving[0].lengthWithWasteMm, 750.0);
    }

    void cutList()
    {
        const Bom bom = buildBom(bomSample(), bomLibrary());
        QCOMPARE(bom.cutList.size(), size_t(5));
        QCOMPARE(bom.cutList[0].cutMm, std::optional<double>(810.0));
        QCOMPARE(bom.cutList[0].endA, u"ECU : 1"_s);
        QCOMPARE(bom.cutList[0].endB, u"SENSOR : 1"_s);
        QVERIFY(bom.cutList[3].overridden);
        QCOMPARE(bom.cutList[3].cutMm, std::optional<double>(1000.0));
        QVERIFY(!bom.cutList[4].cutMm); // w5 not routed
    }

    void sleevingTotals()
    {
        const Bom bom = buildBom(bomSample(), bomLibrary());
        QCOMPARE(bom.sleeving.size(), size_t(3));
        QCOMPARE(bom.sleeving[0].sizeLabel, u"1/4 in"_s);
        QCOMPARE(bom.sleeving[0].pieces, 2);
        QCOMPARE(bom.sleeving[0].lengthMm, 750.0);          // 300 + 450
        QCOMPARE(bom.sleeving[0].lengthWithWasteMm, 787.5); // 750 * 1.05
        QCOMPARE(bom.sleeving[1].lengthWithWasteMm, 126.0); // 120 * 1.05
        QVERIFY(!bom.sleeving[2].known);                    // id not in the library
        QCOMPARE(bom.sleeving[2].lengthMm, 80.0);
    }

    // One sleeve runs on through a splice or a bend (a point with only those two segments):
    // one piece. Branch points with three or more segments and connectors end a piece.
    void sleevingRunsThroughSplicesAndBends()
    {
        Harness h = bomSample();
        auto sleevingOf = [](const Bom &bom, const QString &id) {
            for (const SleevingLine &line : bom.sleeving)
                if (line.sleevingId == id)
                    return line;
            return SleevingLine{};
        };
        // seg3 (n2 - splice n4, 120) and seg4 (n4 - flying lead n5, 80), both PET 1/4: the
        // splice has only those two segments, one piece of 200. seg1 and seg2 (PET 1/4 too)
        // meet at branch n2 with seg3, three segments: pieces of their own. 4 segments, 3 pieces.
        h.layoutSegments[2].sleevingId = u"pet-6"_s;
        h.layoutSegments[3].sleevingId = u"pet-6"_s;
        Bom bom = buildBom(h, bomLibrary());
        QCOMPARE(bom.sleeving.size(), size_t(1));
        QCOMPARE(sleevingOf(bom, u"pet-6"_s).pieces, 3);
        QCOMPARE(sleevingOf(bom, u"pet-6"_s).lengthMm, 950.0); // 300 + 450 + 120 + 80

        // seg4 in other sleeving: two pieces of 1/4 at the splice.
        h.layoutSegments[3].sleevingId = u"hs"_s;
        bom = buildBom(h, bomLibrary());
        QCOMPARE(sleevingOf(bom, u"pet-6"_s).pieces, 3);
        QCOMPARE(sleevingOf(bom, u"hs"_s).pieces, 1);

        // A bend: branch n6 with two segments splits seg2 (n2 --200-- n6 --250-- n3), same
        // sleeving: still one piece from n2 to the sensor.
        h.layoutSegments[3].sleevingId = u"pet-6"_s;
        h.layoutNodes.push_back(node(u"n6"_s, LayoutNodeType::Branch, {}));
        h.layoutSegments[1] = segment(u"seg2"_s, u"n2"_s, u"n6"_s, 200);
        h.layoutSegments[1].sleevingId = u"pet-6"_s;
        h.layoutSegments.push_back(segment(u"seg5"_s, u"n6"_s, u"n3"_s, 250));
        h.layoutSegments.back().sleevingId = u"pet-6"_s;
        bom = buildBom(h, bomLibrary());
        QCOMPARE(sleevingOf(bom, u"pet-6"_s).pieces, 3); // seg1; seg2 + seg5; seg3 + seg4
        QCOMPARE(sleevingOf(bom, u"pet-6"_s).lengthMm, 950.0);

        // An inline connector (two segments at a connector node) ends a piece: the sensor
        // gets a segment on to the lamp, same sleeving.
        h.layoutNodes.push_back(node(u"n7"_s, LayoutNodeType::Connector, u"lamp"_s));
        h.layoutSegments.push_back(segment(u"seg6"_s, u"n3"_s, u"n7"_s, 50));
        h.layoutSegments.back().sleevingId = u"pet-6"_s;
        bom = buildBom(h, bomLibrary());
        QCOMPARE(sleevingOf(bom, u"pet-6"_s).pieces, 4);
        QCOMPARE(sleevingOf(bom, u"pet-6"_s).lengthMm, 1000.0);

        // A segment without sleeving between two with it: separate pieces.
        h.layoutSegments[1].sleevingId.clear(); // seg2
        bom = buildBom(h, bomLibrary());
        QCOMPARE(sleevingOf(bom, u"pet-6"_s).pieces, 4); // seg1; seg5; seg3 + seg4; seg6
        QCOMPARE(sleevingOf(bom, u"pet-6"_s).lengthMm, 800.0);
    }

    void protectionLayers()
    {
        // seg1 (300 mm, PET 1/4) gets two layers: shrink over the last 100 mm from its B end,
        // and PET 1/4 cut to 320 mm by hand. A layer without sleeving adds nothing.
        Harness h = bomSample();
        LayoutSegment &seg = h.layoutSegments[0];
        ProtectionLayer shrink;
        shrink.id = u"l1"_s;
        shrink.sleevingId = u"hs"_s;
        shrink.fromNodeB = true;
        shrink.lengthMm = 100;
        ProtectionLayer braid;
        braid.id = u"l2"_s;
        braid.sleevingId = u"pet-6"_s;
        braid.cutLengthMm = 320;
        braid.cutLengthReason = u"overlap"_s;
        ProtectionLayer unchosen;
        unchosen.id = u"l3"_s;
        seg.protectionLayers = {shrink, braid, unchosen};
        const Bom bom = buildBom(h, bomLibrary());
        QCOMPARE(bom.sleeving.size(), size_t(3));
        QCOMPARE(bom.sleeving[0].pieces, 3);
        QCOMPARE(bom.sleeving[0].lengthMm, 1070.0); // 300 + 450 + 320
        QCOMPARE(bom.sleeving[0].manualCuts.size(), size_t(1));
        QCOMPARE(bom.sleeving[0].manualCuts[0].lengthMm, 320.0);
        QCOMPARE(bom.sleeving[0].manualCuts[0].reason, u"overlap"_s);
        QCOMPARE(bom.sleeving[0].manualCuts[0].segmentLabel, seg.label);
        QCOMPARE(bom.sleeving[1].pieces, 2);
        QCOMPARE(bom.sleeving[1].lengthMm, 220.0); // 120 + 100
        QVERIFY(bom.sleeving[1].manualCuts.empty());
    }

    void parts()
    {
        const Bom bom = buildBom(bomSample(), bomLibrary());
        QCOMPARE(findPart(bom, PartCategory::Connector, u"ECU-PN"_s)->quantity, 1);
        QCOMPARE(findPart(bom, PartCategory::Connector, u"ECU-PN"_s)->description, u"ECU header"_s);
        const PartLine *noPn = findPart(bom, PartCategory::Connector, {});
        QCOMPARE(noPn->quantity, 2);
        QCOMPARE(noPn->references, (QStringList{u"SENSOR"_s, u"LAMP"_s}));
        // Terminals: T-1 on ecu1-3, T-2 on sensor1-2, ring RING-6 on w3; missing on ecu4, lamp1.
        QCOMPARE(findPart(bom, PartCategory::Terminal, u"T-1"_s)->quantity, 3);
        QCOMPARE(findPart(bom, PartCategory::Terminal, u"T-2"_s)->quantity, 2);
        QCOMPARE(findPart(bom, PartCategory::Terminal, u"RING-6"_s)->quantity, 1);
        QCOMPARE(findPart(bom, PartCategory::Terminal, {})->quantity, 2);
        QCOMPARE(findPart(bom, PartCategory::Terminal, {})->references, (QStringList{u"ECU : 4"_s, u"LAMP : 1"_s}));
        QCOMPARE(findPart(bom, PartCategory::Seal, u"S-1"_s)->quantity, 2);
        // ecu5 is a cavity plug (no seal): counted from its plug part number.
        QCOMPARE(findPart(bom, PartCategory::CavityPlug, u"PLUG-1"_s)->quantity, 1);
        QCOMPARE(findPart(bom, PartCategory::Splice, u"SPL-1"_s)->quantity, 1);
        // Order: category, then part number, "(no part number)" last.
        QCOMPARE(bom.parts.front().category, PartCategory::Connector);
        QCOMPARE(bom.parts.front().partNumber, u"ECU-PN"_s);
        QVERIFY(bom.parts[1].partNumber.isEmpty());
    }

    void factoryItemsAreNotCounted()
    {
        // An add-on to a factory harness: SENSOR is a factory connector; w1, w2 and w3 are
        // factory wires, so splice S1 and the ring terminal (only factory wires) exist too.
        // w4 (ECU 3 to SENSOR 2, override 1000 mm) and w5 (ECU 4 to LAMP, unrouted) are built.
        Harness h = bomSample();
        h.connectors[1].factory = true;
        for (Wire &w : h.wires)
            w.factory = w.id == u"w1"_s || w.id == u"w2"_s || w.id == u"w3"_s;
        h.freeEnds.push_back(FreeEnd{u"cut"_s, FreeEndKind::Cut, {}, u"X-1"_s, {}});
        const Bom bom = buildBom(h, bomLibrary());

        QCOMPARE(bom.cutList.size(), size_t(2));
        QCOMPARE(bom.cutList[0].wireId, u"w4"_s);
        QCOMPARE(bom.cutList[1].wireId, u"w5"_s);
        QCOMPARE(bom.wires.size(), size_t(1)); // the red group (w1, w2) is all factory
        QCOMPARE(bom.wires[0].pieces, 2);
        QCOMPARE(bom.wires[0].lengthMm, 1000.0); // w4's override; w5 unrouted
        QCOMPARE(bom.wires[0].piecesWithoutLength, 1);

        QCOMPARE(findPart(bom, PartCategory::Connector, u"ECU-PN"_s)->quantity, 1);
        QCOMPARE(findPart(bom, PartCategory::Connector, {})->references, (QStringList{u"LAMP"_s}));
        // Terminals only where a built wire lands: ecu3 (T-1), SENSOR pin 2 (T-2, in the
        // factory housing), and ecu4, lamp1 without a part number.
        QCOMPARE(findPart(bom, PartCategory::Terminal, u"T-1"_s)->quantity, 1);
        QCOMPARE(findPart(bom, PartCategory::Terminal, u"T-2"_s)->references, (QStringList{u"SENSOR : 2"_s}));
        QCOMPARE(findPart(bom, PartCategory::Terminal, {})->quantity, 2);
        QVERIFY(!findPart(bom, PartCategory::Terminal, u"RING-6"_s)); // only w3, a factory wire
        QVERIFY(!findPart(bom, PartCategory::Terminal, u"X-1"_s));    // cut ends never count
        QVERIFY(!findPart(bom, PartCategory::Seal, u"S-1"_s));        // ecu1, ecu2: factory wires
        QCOMPARE(findPart(bom, PartCategory::CavityPlug, u"PLUG-1"_s)->quantity, 1);
        QVERIFY(!findPart(bom, PartCategory::Splice, u"SPL-1"_s));
    }

    void factorySleevingOnlyWhenAddedByTheBuild()
    {
        // Factory wires w1, w2, w3 as in factoryItemsAreNotCounted. w4 (built) runs seg1 and
        // seg2, so those count. seg3 carries only w2 and w3, seg4 only w3: factory-only, so
        // their sleeving (seg3 "hs" 120, seg4 "missing" 80) is the factory harness's own.
        Harness h = bomSample();
        h.connectors[1].factory = true;
        for (Wire &w : h.wires)
            w.factory = w.id == u"w1"_s || w.id == u"w2"_s || w.id == u"w3"_s;
        LayoutAccessory tie;
        tie.id = u"t1"_s;
        tie.kind = AccessoryKind::Tie;
        tie.segmentId = u"seg3"_s;
        tie.partNumber = u"TIE-1"_s;
        h.accessories.push_back(tie);
        Bom bom = buildBom(h, bomLibrary());
        QCOMPARE(bom.sleeving.size(), size_t(1));
        QCOMPARE(bom.sleeving[0].sleevingId, u"pet-6"_s);
        QCOMPARE(bom.sleeving[0].lengthMm, 750.0); // seg1 300 + seg2 450
        // A tie the user placed on the factory loom always counts.
        QCOMPARE(findPart(bom, PartCategory::Tie, u"TIE-1"_s)->quantity, 1);

        // Sleeving added over the factory loom by this build: seg3's 120 mm shrink counts,
        // 120 * 1.05 = 126 with waste.
        h.layoutSegments[2].addOnSleeving = true;
        bom = buildBom(h, bomLibrary());
        QCOMPARE(bom.sleeving.size(), size_t(2));
        QCOMPARE(bom.sleeving[1].sleevingId, u"hs"_s);
        QCOMPARE(bom.sleeving[1].lengthMm, 120.0);
        QCOMPARE(bom.sleeving[1].lengthWithWasteMm, 126.0);
    }

    void labelsAndTies()
    {
        Harness h = bomSample();
        auto add = [&](const QString &id, AccessoryKind kind, const QString &segment, const QString &text,
                       const QString &partNumber, const QString &cover, double coverMm) {
            LayoutAccessory a;
            a.id = id;
            a.kind = kind;
            a.segmentId = segment;
            a.text = text;
            a.partNumber = partNumber;
            a.coverSleevingId = cover;
            a.coverLengthMm = coverMm;
            h.accessories.push_back(a);
        };
        add(u"a1"_s, AccessoryKind::Label, u"seg1"_s, u"ECU"_s, u"LBL-1"_s, u"hs"_s, 40);
        add(u"a2"_s, AccessoryKind::Label, u"seg2"_s, u"SENSOR"_s, u"LBL-1"_s, u"hs"_s, 40);
        add(u"a3"_s, AccessoryKind::Label, u"seg2"_s, u"LOGO"_s, u"LBL-2"_s, {}, 0); // no cover
        add(u"a4"_s, AccessoryKind::Tie, u"seg3"_s, {}, u"TIE-1"_s, u"pet-6"_s, 99); // ties have no cover
        const Bom bom = buildBom(h, bomLibrary());
        // Shrink "hs": seg3 120 + two covers 40 + 40 = 200 mm in 3 pieces; with waste 210.
        QCOMPARE(bom.sleeving[1].sleevingId, u"hs"_s);
        QCOMPARE(bom.sleeving[1].pieces, 3);
        QCOMPARE(bom.sleeving[1].lengthMm, 200.0);
        QCOMPARE(bom.sleeving[1].lengthWithWasteMm, 210.0);
        // PET is unchanged by the tie: 2 pieces, 750 mm.
        QCOMPARE(bom.sleeving[0].pieces, 2);
        QCOMPARE(bom.sleeving[0].lengthMm, 750.0);
        QCOMPARE(findPart(bom, PartCategory::Label, u"LBL-1"_s)->quantity, 2);
        QCOMPARE(findPart(bom, PartCategory::Label, u"LBL-1"_s)->references, (QStringList{u"ECU"_s, u"SENSOR"_s}));
        QCOMPARE(findPart(bom, PartCategory::Label, u"LBL-2"_s)->quantity, 1);
        QCOMPARE(findPart(bom, PartCategory::Tie, u"TIE-1"_s)->quantity, 1);
        // Labels and ties come after the other parts.
        QCOMPARE(bom.parts.back().category, PartCategory::Tie);

        // A backshell and its strain relief tie on the ECU; the tie joins the layout ties.
        h.connectors[0].backshellPartNumber = u"BS-1"_s;
        h.connectors[0].strainReliefPartNumber = u"TIE-1"_s;
        const Bom withBackshell = buildBom(h, bomLibrary());
        QCOMPARE(findPart(withBackshell, PartCategory::Backshell, u"BS-1"_s)->quantity, 1);
        QCOMPARE(findPart(withBackshell, PartCategory::Backshell, u"BS-1"_s)->references, QStringList{u"ECU"_s});
        QCOMPARE(findPart(withBackshell, PartCategory::Tie, u"TIE-1"_s)->quantity, 2);
        // Backshells right after the connectors.
        QCOMPARE(withBackshell.parts[2].category, PartCategory::Backshell);
    }

    // A bought cable: its conductors leave the wire lines (still in the cut list) and the
    // cable is one piece, the run its conductors share.
    void boughtCable()
    {
        Harness h = bomSample();
        Cable cb = cable(u"cb"_s, u"CAN"_s, {u"w1"_s, u"w2"_s});
        cb.source = CableSource::Bought;
        cb.partNumber = u"CBL-2"_s;
        h.cables = {cb};
        const Bom bom = buildBom(h, bomLibrary());
        // RED/WHT was w1 + w2 only: gone. BLK keeps w3 + w4 + w5.
        QCOMPARE(bom.wires.size(), size_t(1));
        QCOMPARE(bom.wires[0].baseColor, u"BLK"_s);
        QCOMPARE(bom.cutList.size(), size_t(5));
        QCOMPARE(bom.cutList[0].cables, QStringList{u"CAN"_s});
        QVERIFY(!bom.cutList[0].shield);
        // w1 (seg1, seg2) and w2 (seg1, seg3) share seg1: 300 mm (a multiple of 5);
        // with 5 % waste 315.
        QCOMPARE(bom.cables.size(), size_t(1));
        const CableLine &line = bom.cables[0];
        QCOMPARE(line.kind, CableLine::Kind::Cable);
        QCOMPARE(line.partNumber, u"CBL-2"_s);
        QCOMPARE(line.references, QStringList{u"CAN"_s});
        QCOMPARE(line.pieces, 1);
        QCOMPARE(line.lengthMm, 300.0);
        QCOMPARE(line.lengthWithWasteMm, 315.0);
        QCOMPARE(line.piecesWithoutLength, 0);

        // Already in the factory harness: not counted.
        for (Wire &w : h.wires)
            w.factory = w.id == u"w1"_s || w.id == u"w2"_s;
        QVERIFY(buildBom(h, bomLibrary()).cables.empty());
    }

    // A built twisted pair with a shield: conductors are wire (with the twist take-up), the
    // shield wire is braid, measured along the pair's run.
    void builtShieldedPair()
    {
        Harness h = bomSample();
        Cable cb = cable(u"cb"_s, u"TP"_s, {u"w1"_s, u"w4"_s});
        cb.shieldWireId = u"w2"_s;
        h.cables = {cb};
        const Bom bom = buildBom(h, bomLibrary());
        // RED/WHT: w1 only (w2 is the shield). w1 cut 850 with the take-up (tst_wirelength).
        QCOMPARE(bom.wires[0].pieces, 1);
        QCOMPARE(bom.wires[0].lengthMm, 850.0);
        // BLK unchanged: w3 105 + w4 1000 (override, no take-up); w5 unrouted.
        QCOMPARE(bom.wires[1].lengthMm, 1105.0);
        // Braid: run of w1 and w4, 750 mm; with 5 % waste 787.5. No part number: flagged.
        QCOMPARE(bom.cables.size(), size_t(1));
        QCOMPARE(bom.cables[0].kind, CableLine::Kind::ShieldBraid);
        QCOMPARE(bom.cables[0].lengthMm, 750.0);
        QCOMPARE(bom.cables[0].lengthWithWasteMm, 787.5);
        QCOMPARE(bom.flaggedCount(), buildBom(bomSample(), bomLibrary()).flaggedCount() + 1);
        const auto shield = std::find_if(bom.cutList.begin(), bom.cutList.end(),
                                         [](const CutLine &c) { return c.wireId == u"w2"_s; });
        QVERIFY(shield->shield);
        // Without a shield a built cable is only wire.
        h.cables[0].shieldWireId.clear();
        QVERIFY(buildBom(h, bomLibrary()).cables.empty());
    }

    // BOM balloons (Phase 10 item 2): item numbers follow the printed BOM's rows straight
    // through Parts, Wires, Cables, Sleeving, Extras (D10-2-2); places on the layout are the
    // connectors, splices, free-end terminals, accessories, cables and sleeve runs (D10-2-1),
    // one per place (D10-2-4).
    void itemNumbersAndPlaces()
    {
        Bom bom = buildBom(bomSample(), bomLibrary());
        // Parts (category, then part number, "(no part number)" last):
        //  1 ECU-PN  2 connector without part number (SENSOR, LAMP)  3 RING-6  4 T-1  5 T-2
        //  6 terminal without part number  7 S-1  8 PLUG-1  9 SPL-1
        // Wires: 10 RED, 11 BLK. Cables: none. Sleeving: 12 PET, 13 shrink, 14 unknown.
        // Extras: 15 TAPE.
        QCOMPARE(bom.parts.size(), size_t(9));
        ItemNumbers numbers = itemNumbers(bom);
        QCOMPARE(numbers.parts, (std::vector<int>{1, 2, 3, 4, 5, 6, 7, 8, 9}));
        QCOMPARE(numbers.wires, (std::vector<int>{10, 11}));
        QCOMPARE(numbers.cables, std::vector<int>{});
        QCOMPARE(numbers.sleeving, (std::vector<int>{12, 13, 14}));
        QCOMPARE(numbers.extras, std::vector<int>{15});

        auto placesText = [](const Bom &b, const ItemNumbers &n) {
            QStringList out;
            for (const ItemPlace &p : b.places)
                out << u"%1 %2=%3"_s.arg(int(p.kind)).arg(p.kind == ItemPlace::Kind::Sleeving ? p.segmentIds.join(u'+') : p.id)
                           .arg(itemNumber(n, p));
            out.sort();
            return out;
        };
        using K = ItemPlace::Kind;
        auto place = [](K kind, const QString &what, int item) { return u"%1 %2=%3"_s.arg(int(kind)).arg(what).arg(item); };
        // ECU 1; SENSOR and LAMP share line 2 (one balloon each); the ring terminal 3; the
        // splice 9; PET in two pieces (seg1, seg2 meet at a 3-way branch), shrink, unknown.
        // No terminals, seals or the cavity plug: they are inside connectors.
        QStringList expected{place(K::Connector, u"ecu"_s, 1),   place(K::Connector, u"sensor"_s, 2),
                             place(K::Connector, u"lamp"_s, 2),  place(K::FreeEnd, u"fl"_s, 3),
                             place(K::Splice, u"sp"_s, 9),       place(K::Sleeving, u"seg1"_s, 12),
                             place(K::Sleeving, u"seg2"_s, 12),  place(K::Sleeving, u"seg3"_s, 13),
                             place(K::Sleeving, u"seg4"_s, 14)};
        expected.sort();
        QCOMPARE(placesText(bom, numbers), expected);
        // A sleeving place's id is its run's first segment.
        for (const ItemPlace &p : bom.places)
            if (p.kind == K::Sleeving)
                QCOMPARE(p.id, p.segmentIds.front());

        // Shrink on seg3 and seg4 (through the splice, only two segments meet: one piece),
        // two labels of one part, a tie and a bought cable.
        Harness h = bomSample();
        h.layoutSegments[3].sleevingId = u"hs"_s;
        for (const auto &[id, kind, pn] : {std::tuple{u"a1"_s, AccessoryKind::Label, u"LBL-1"_s},
                                           std::tuple{u"a2"_s, AccessoryKind::Label, u"LBL-1"_s},
                                           std::tuple{u"a3"_s, AccessoryKind::Tie, u"TIE-1"_s}}) {
            LayoutAccessory a;
            a.id = id;
            a.kind = kind;
            a.segmentId = u"seg2"_s;
            a.partNumber = pn;
            h.accessories.push_back(a);
        }
        Cable cb = cable(u"cb"_s, u"CAN"_s, {u"w1"_s, u"w2"_s});
        cb.source = CableSource::Bought;
        cb.partNumber = u"CBL-2"_s;
        h.cables = {cb};
        ProtectionLayer layer; // a second layer of shrink on seg1: its own piece and balloon
        layer.sleevingId = u"hs"_s;
        h.layoutSegments[0].protectionLayers = {layer};
        bom = buildBom(h, bomLibrary());
        numbers = itemNumbers(bom);
        // Parts 1-9 as before, 10 LBL-1, 11 TIE-1; wires: 12 BLK (RED is in the cable);
        // cables: 13 CBL-2; sleeving: 14 PET, 15 shrink (one line, now 2 pieces: seg3+seg4 and
        // no other); extras 16.
        QCOMPARE(numbers.parts.back(), 11);
        QCOMPARE(numbers.wires, std::vector<int>{12});
        QCOMPARE(numbers.cables, std::vector<int>{13});
        QCOMPARE(numbers.sleeving, (std::vector<int>{14, 15}));
        QCOMPARE(numbers.extras, std::vector<int>{16});
        const QStringList places = placesText(bom, numbers);
        QVERIFY2(places.contains(place(K::Accessory, u"a1"_s, 10)), qPrintable(places.join(u", "_s)));
        QVERIFY(places.contains(place(K::Accessory, u"a2"_s, 10)));
        QVERIFY(places.contains(place(K::Accessory, u"a3"_s, 11)));
        QVERIFY(places.contains(place(K::Cable, u"cb"_s, 13)));
        QVERIFY(places.contains(place(K::Sleeving, u"seg3+seg4"_s, 15))); // one run, one balloon
        QVERIFY(!places.contains(place(K::Sleeving, u"seg4"_s, 15)));
        QVERIFY(places.contains(place(K::Sleeving, u"seg1"_s, 14))); // the PET
        QVERIFY(places.contains(place(K::Sleeving, u"seg1"_s, 15))); // the extra shrink layer

        // Not counted, no balloon: with every wire a factory wire, the splice, the ring
        // terminal and the cable already exist (connectors still count).
        for (Wire &w : h.wires)
            w.factory = true;
        const Bom factory = buildBom(h, bomLibrary());
        QVERIFY(findPart(factory, PartCategory::Splice, u"SPL-1"_s) == nullptr);
        for (const ItemPlace &p : factory.places)
            QVERIFY2(p.kind != K::Splice && p.kind != K::FreeEnd && p.kind != K::Cable, qPrintable(p.id));
        QVERIFY(std::any_of(factory.places.begin(), factory.places.end(),
                            [](const ItemPlace &p) { return p.kind == ItemPlace::Kind::Connector; }));
    }

    void flagged()
    {
        // BLK group without length, connector and terminal lines without P/N, unknown sleeving.
        QCOMPARE(buildBom(bomSample(), bomLibrary()).flaggedCount(), 4);
    }

    void csvWires()
    {
        const Bom bom = buildBom(bomSample(), bomLibrary());
        QCOMPARE(sectionToCsv(bom, CsvSection::Wires, Units::Millimeters),
                 u"Color,Stripe,Gauge,Wire type,Pieces,Length (mm),Length with waste (mm),Pieces without length\r\n"
                 "RED,WHT,18 AWG,,2,1270,1333.5,0\r\n"
                 "BLK,,20 AWG,,3,1105,1160.3,1\r\n"_s); // mm to 0.1
        // 1270 mm = 50 in; 1333.5 mm = 52.5 in, written to the drawing's 2 decimals (52.50);
        // a whole number drops its zero fraction (50).
        QVERIFY(sectionToCsv(bom, CsvSection::Wires, Units::Inches).contains(u"RED,WHT,18 AWG,,2,50,52.50,0"_s));
    }

    void csvQuotingAndSections()
    {
        const Bom bom = buildBom(bomSample(), bomLibrary());
        const QString cut = sectionToCsv(bom, CsvSection::CutList, Units::Millimeters);
        QVERIFY(cut.contains(u"\"5V, \"\"REF\"\"\",ECU : 1,SENSOR : 1,RED,WHT,18 AWG,,,810,\r\n"_s));
        QVERIFY(cut.contains(u",,not routed\r\n"_s));
        QVERIFY(sectionToCsv(bom, CsvSection::Extras, Units::Millimeters)
                    .contains(u"TAPE,\"Cloth tape, 19 mm\",2,roll,\r\n"_s));
        QVERIFY(sectionToCsv(bom, CsvSection::Parts, Units::Millimeters)
                    .contains(u"Terminal,(no part number),,2,ECU : 4; LAMP : 1\r\n"_s));
        const QString all = bomToCsv(bom, Units::Millimeters);
        QVERIFY(all.startsWith(u"Wire\r\n"_s));
        QVERIFY(all.contains(u"\r\n\r\nCut list\r\n"_s));
        QVERIFY(all.contains(u"\r\n\r\nOther items\r\n"_s));
        QVERIFY(all.contains(u"\r\n\r\nCables\r\n"_s));
    }

    void csvCables()
    {
        Harness h = bomSample();
        Cable cb = cable(u"cb"_s, u"TP"_s, {u"w1"_s, u"w4"_s});
        cb.shieldWireId = u"w2"_s;
        h.cables = {cb};
        const Bom bom = buildBom(h, bomLibrary());
        // Braid 750 mm, 787.5 with waste (builtShieldedPair).
        QCOMPARE(sectionToCsv(bom, CsvSection::Cables, Units::Millimeters),
                 u"Kind,Part number,Pieces,Length (mm),Length with waste (mm),Pieces without length,Used at\r\n"
                 "Shield braid,(no part number),1,750,787.5,0,TP\r\n"_s);
        const QString cut = sectionToCsv(bom, CsvSection::CutList, Units::Millimeters);
        QVERIFY(cut.contains(u",TP,850,"_s));        // w1, with the twist take-up
        QVERIFY(cut.contains(u",TP shield,460,"_s)); // w2
    }

    void emptyHarness()
    {
        const Bom bom = buildBom(Harness{}, Library{});
        QVERIFY(bom.wires.empty() && bom.parts.empty() && bom.sleeving.empty());
        QCOMPARE(bom.flaggedCount(), 0);
    }
};

QTEST_GUILESS_MAIN(TestBom)
#include "tst_bom.moc"
