// SPDX-License-Identifier: GPL-3.0-or-later
#include "MultiWire.h"

#include <algorithm>

namespace tbh::app {

std::vector<PinRef> sourcesInDrawnOrder(std::vector<MultiWireSource> sources)
{
    std::stable_sort(sources.begin(), sources.end(), [](const MultiWireSource &a, const MultiWireSource &b) {
        if (!qFuzzyCompare(a.position.y() + 1, b.position.y() + 1))
            return a.position.y() < b.position.y();
        return a.position.x() < b.position.x();
    });
    std::vector<PinRef> pins;
    pins.reserve(sources.size());
    for (const MultiWireSource &s : sources)
        pins.push_back(s.pin);
    return pins;
}

MultiWirePlan planToConnector(const std::vector<PinRef> &sources, const QString &connectorId,
                              const QStringList &pinsFromDrop)
{
    MultiWirePlan plan;
    plan.available = int(pinsFromDrop.size());
    if (sources.empty() || pinsFromDrop.size() < qsizetype(sources.size()))
        return plan; // D11-7-2 (a): not enough pins, nothing is drawn
    std::vector<WireEnd> ends;
    for (size_t k = 0; k < sources.size(); ++k) {
        const PinRef end{connectorId, pinsFromDrop[qsizetype(k)]};
        if (end == sources[k])
            return plan; // it would end on its own pin
        ends.push_back(end);
    }
    plan.ends = std::move(ends);
    return plan;
}

std::vector<QPointF> flyingLeadPositions(const QPointF &drop, int wires, qreal pitch)
{
    std::vector<QPointF> positions;
    for (int k = 0; k < wires; ++k)
        positions.push_back(drop + QPointF(0, k * pitch));
    return positions;
}

} // namespace tbh::app
