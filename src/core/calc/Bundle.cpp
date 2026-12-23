// SPDX-License-Identifier: GPL-3.0-or-later
#include "calc/Bundle.h"

#include <QHash>
#include <QSet>

#include <algorithm>

#include <cmath>
#include <numbers>

namespace tbh::calc {

double estimatedOuterDiameterMm(const Gauge &gauge)
{
    double solid = 0.0;
    if (gauge.system == GaugeSystem::Awg)
        solid = 0.127 * std::pow(92.0, (36.0 - gauge.value) / 39.0);
    else
        solid = std::sqrt(4.0 * std::max(0.0, gauge.value) / std::numbers::pi);
    return solid * 1.15 + 2 * 0.5;
}

WireDiameter wireOuterDiameter(const Library &library, const Wire &wire)
{
    if (const WireType *type = library.wireType(wire.wireTypeId)) {
        if (const auto od = type->outerDiameterMm(wire.gauge))
            return {*od, false};
    }
    return {estimatedOuterDiameterMm(wire.gauge), true};
}

BundleDiameter bundleDiameter(const Harness &harness, const Library &library, const std::vector<QString> &wireIds)
{
    QHash<QString, const Wire *> wires;
    for (const Wire &w : harness.wires)
        wires.insert(w.id, &w);
    const QSet<QString> here(wireIds.begin(), wireIds.end());
    BundleDiameter result;
    double sumOfSquares = 0.0;
    // A bought cable whose conductors all run here is one jacket; its wires (and its shield)
    // are inside it. A built cable's shield is a braid over its wires: not counted.
    QSet<QString> inside;
    for (const Cable &c : harness.cables) {
        if (c.source == CableSource::Built) {
            if (c.shielded())
                inside.insert(c.shieldWireId);
            continue;
        }
        const bool allHere = std::all_of(c.wireIds.begin(), c.wireIds.end(), [&](const QString &id) {
            return here.contains(id) && !inside.contains(id);
        });
        if (!c.jacketOdMm || !allHere)
            continue;
        for (const QString &id : c.wireIds)
            inside.insert(id);
        if (c.shielded())
            inside.insert(c.shieldWireId);
        sumOfSquares += *c.jacketOdMm * *c.jacketOdMm;
        result.wireCount += int(c.wireIds.size());
    }
    for (const QString &id : wireIds) {
        const Wire *w = wires.value(id);
        if (!w || inside.contains(id))
            continue;
        const WireDiameter d = wireOuterDiameter(library, *w);
        sumOfSquares += d.odMm * d.odMm;
        ++result.wireCount;
        if (d.estimated)
            result.estimatedWireIds.push_back(id);
    }
    const double k = harness.settings.packingFactor > 0 ? harness.settings.packingFactor : 1.0;
    result.diameterMm = std::sqrt(sumOfSquares / k);
    return result;
}

SleevingFit checkSleeving(const Sleeving &sleeving, double bundleMm, double marginPercent)
{
    const double required = bundleMm * (1.0 + marginPercent / 100.0);
    if (sleeving.innerDiameterMm < required)
        return SleevingFit::TooSmall;
    if (sleeving.kind == SleevingKind::HeatShrink && sleeving.recoveredDiameterMm
        && *sleeving.recoveredDiameterMm > bundleMm)
        return SleevingFit::ShrinkTooLoose;
    return SleevingFit::Fits;
}

SleevingRecommendation recommendSleeving(const Library &library, const QString &family, double bundleMm,
                                         double marginPercent)
{
    SleevingRecommendation result;
    result.requiredInnerDiameterMm = bundleMm * (1.0 + marginPercent / 100.0);
    for (const Sleeving &s : library.sleevings) {
        if (s.family != family || s.innerDiameterMm < result.requiredInnerDiameterMm)
            continue;
        if (!result.sleeving || s.innerDiameterMm < result.sleeving->innerDiameterMm)
            result.sleeving = &s;
    }
    if (result.sleeving)
        result.fit = checkSleeving(*result.sleeving, bundleMm, marginPercent);
    else
        result.fit = SleevingFit::TooSmall;
    return result;
}

bool isFactorySplice(const Harness &harness, const QString &spliceId)
{
    const WireEnd end = SpliceRef{spliceId};
    bool factory = false;
    for (const Wire &w : harness.wires) {
        if (w.endA != end && w.endB != end)
            continue;
        if (!w.factory)
            return false;
        factory = true;
    }
    return factory;
}

SpliceCoveringPick spliceCoveringPart(const Harness &harness, const Library &library, const Splice &splice)
{
    SpliceCoveringPick pick;
    const SpliceCovering &covering = splice.covering;
    if (covering.kind == SpliceCoveringKind::None)
        return pick;
    if (covering.kind != SpliceCoveringKind::HeatShrink) {
        pick.sleeving = library.sleeving(covering.sleevingId);
        return pick;
    }
    std::vector<QString> wireIds;
    for (const Wire &w : harness.wires)
        for (const WireEnd *end : {&w.endA, &w.endB})
            if (const auto *s = std::get_if<SpliceRef>(end); s && s->spliceId == splice.id) {
                wireIds.push_back(w.id);
                break;
            }
    const BundleDiameter bundle = bundleDiameter(harness, library, wireIds);
    pick.bundleMm = bundle.diameterMm;
    pick.wireCount = bundle.wireCount;
    constexpr double kTolerance = 0.05; // mm: sizes equal as printed (1 in typed, 25.4 kept)
    pick.tooShort = splice.bodyLengthMm && covering.lengthMm + kTolerance < *splice.bodyLengthMm;
    const double margin = harness.settings.sleevingDiameterMarginPercent;
    const double body = splice.bodyDiameterMm.value_or(0.0);
    auto check = [&](const Sleeving &s) {
        if (s.innerDiameterMm + kTolerance < body)
            return SleevingFit::TooSmall;
        const SleevingFit fit = checkSleeving(s, pick.bundleMm, margin);
        // Too loose on the wires, but it still grips a splice that is thicker than they are.
        if (fit == SleevingFit::ShrinkTooLoose && s.recoveredDiameterMm.value_or(0.0) <= body)
            return SleevingFit::Fits;
        return fit;
    };
    if (!covering.sleevingId.isEmpty()) {
        pick.sleeving = library.sleeving(covering.sleevingId);
        if (pick.sleeving)
            pick.fit = check(*pick.sleeving);
        return pick;
    }
    // Auto: the smallest allowed heat shrink that fits; if none, say why (any goes over but
    // all are too loose: ShrinkTooLoose; none goes over: TooSmall).
    pick.automatic = true;
    pick.fit = SleevingFit::TooSmall;
    for (const Sleeving &s : library.sleevings) {
        if (s.kind != SleevingKind::HeatShrink || (covering.autoPick == ShrinkPick::AdhesiveLined && !s.adhesiveLined)
            || (covering.autoPick == ShrinkPick::Standard && s.adhesiveLined))
            continue;
        const SleevingFit fit = check(s);
        if (fit == SleevingFit::ShrinkTooLoose && !pick.sleeving)
            pick.fit = SleevingFit::ShrinkTooLoose;
        if (fit == SleevingFit::Fits && (!pick.sleeving || s.innerDiameterMm < pick.sleeving->innerDiameterMm)) {
            pick.sleeving = &s;
            pick.fit = SleevingFit::Fits;
        }
    }
    return pick;
}

} // namespace tbh::calc
