// SPDX-License-Identifier: GPL-3.0-or-later
#include "schematic/WireLanes.h"

#include "Preferences.h"
#include "SelectionModel.h"
#include "commands/EntityCommands.h"
#include "model/HarnessModel.h"
#include "model/Queries.h"
#include "schematic/SchematicItems.h"
#include "schematic/SchematicScene.h"
#include "ui/CanvasView.h"

#include <QSet>

#include <map>
#include <optional>

namespace tbh::app {

std::unique_ptr<QUndoCommand> newWireLanes(HarnessModel *model, const QStringList &wireIds, const QString &text)
{
    const int steps = preferences::newWireSpacing();
    if (steps <= 0 || wireIds.isEmpty())
        return nullptr;
    const Harness &h = model->harness();
    // The sheet each new wire is drawn on (where its route is shown in full), in order.
    std::map<QString, QStringList> bySheet;
    QStringList sheetOrder;
    for (const QString &id : wireIds) {
        const Wire *wire = model->find<Wire>(id);
        if (!wire || model->placement(id)) // a stored route is kept as it is
            continue;
        const WireSheets sheets = wireSheets(h, *wire);
        QString sheet = h.schematic.sheetOf(Schematic::wireSheetKey(id));
        if (!sheets.drawnOn(sheet))
            sheet = sheets.sheets.empty() ? QString() : sheets.sheets.front();
        if (sheet.isEmpty())
            continue; // ends on different sheets: no run to place
        if (!bySheet.count(sheet))
            sheetOrder << sheet;
        bySheet[sheet] << id;
    }
    std::map<QString, std::optional<SchematicPlacement>> runs;
    for (const QString &sheet : std::as_const(sheetOrder)) {
        // That sheet as drawn, whether or not it is open: the routes there, as on screen.
        SelectionModel selection(model);
        SchematicScene scene(model, &selection);
        scene.setCurrentSheet(sheet);
        const QStringList &ids = bySheet[sheet];
        QSet<QString> later(ids.begin(), ids.end());
        for (const QString &id : ids) {
            later.remove(id);
            const std::optional<qreal> x = scene.freeRunX(id, steps * kCanvasGrid, later);
            if (!x)
                continue;
            scene.wireItem(id)->setRunX(*x); // the next wires see it there
            // As a dragged run is stored (SchematicView::placementAt()).
            SchematicPlacement placement;
            placement.sheetId = sheet;
            placement.setPositionOn(h.schematic.resolvedSheetId(sheet), sheet, QPointF(*x, 0));
            runs[id] = placement;
        }
    }
    if (runs.empty())
        return nullptr;
    return std::make_unique<SetPlacementsCommand>(model, runs, text);
}

} // namespace tbh::app
