// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Drawing several wires at once (#15): with two or more pins selected, a drag from one of
// them draws a wire from every selected pin. These functions only plan the group (which end
// each wire gets); SchematicView adds the wires. The choices (Phase 11 item 7 design note,
// D11-7-x, answered (a)) each live in one function here.

#include "model/Harness.h"

#include <QPointF>
#include <QString>
#include <QStringList>

#include <vector>

namespace tbh::app {

// A selected pin and where its row is drawn (scene coordinates).
struct MultiWireSource
{
    PinRef pin;
    QPointF position;
};

// D11-7-1 (a): the selected pins top to bottom as drawn (then left to right, for pins at the
// same height on connectors side by side). The drawn position already follows Reverse Rows.
std::vector<PinRef> sourcesInDrawnOrder(std::vector<MultiWireSource> sources);

// The other ends of a group dropped on a connector's pin.
struct MultiWirePlan
{
    std::vector<WireEnd> ends; // one per wire, in the sources' order; empty = refused
    int available = 0;         // shown pins from the dropped one down (the dropped one included)
    bool fits() const { return !ends.empty(); }
};

// Wires from `sources` (in drawn order) dropped on a connector: `pinsFromDrop` are its pins
// shown on the sheet from the dropped one downward, as drawn (ConnectorItem::shownRowAfter()).
// Wire k goes to the k-th of them (D11-7-1 a). Refused (no ends) when there are fewer of them
// than wires (D11-7-2 a: nothing is half-drawn) or when a wire would end on its own pin.
// Pins that already have a wire are used like any other (D11-7-4 a).
MultiWirePlan planToConnector(const std::vector<PinRef> &sources, const QString &connectorId,
                              const QStringList &pinsFromDrop);

// D11-7-3 (a): dropped on empty space, one flying lead per wire, the first at `drop`, each
// next one `pitch` lower (the connector's row pitch), so they line up with the pins.
std::vector<QPointF> flyingLeadPositions(const QPointF &drop, int wires, qreal pitch);

} // namespace tbh::app
