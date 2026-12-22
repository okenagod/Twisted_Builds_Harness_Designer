// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Lanes for new schematic wires (#14): a wire created with no stored route takes its
// vertical run halfway between its ends, on top of any other wire between the same
// connectors. newWireLanes() moves each new one beside the others, once, when it is created
// (drawn on the canvas, typed in a pin table's Wired to or a Connections table, pasted);
// wires already drawn and files being opened are never touched.

#include <QString>
#include <QStringList>

#include <memory>

class QUndoCommand;

namespace tbh {
class HarnessModel;
}

namespace tbh::app {

// For the wires `wireIds` just added to `model` (in this order: each sees the lanes of those
// before it, so a group such as several wires drawn at once is laid out in one go), on the
// sheet each is drawn on, open or not: the wires with no stored route whose usual run lies
// on another wire's get a free lane (SchematicScene::freeRunX()). Returns one command storing
// those runs, for the caller's undo step, or null when none moves. Spacing:
// preferences::newWireSpacing() grid steps; 0 = off.
std::unique_ptr<QUndoCommand> newWireLanes(HarnessModel *model, const QStringList &wireIds, const QString &text);

} // namespace tbh::app
