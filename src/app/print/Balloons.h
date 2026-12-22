// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "bom/Bom.h"

#include <QPointF>
#include <QRectF>
#include <QTransform>

#include <vector>

class QPainter;

namespace tbh::app {

class LayoutScene;

// BOM balloons on the printed layout sheet (Phase 10 item 2, step 3). Page units are those of
// the sheets (1/1200 inch).
namespace balloons {

// Balloon size: about 7 mm across (D10-2-3).
constexpr qreal kRadius = 3.5 / 25.4 * 1200;

// One thing to point at: its item number and its box on the page (a point for a spot on a
// segment). `anchor` is where the leader line ends.
struct Target {
    int number = 0;
    QRectF box;
};

struct Balloon {
    int number = 0;
    QPointF center; // of the circle
    QPointF anchor; // the leader's end, on the item
};

// D10-2-5 (recommended answer): automatic placement. Each balloon goes next to its target,
// trying 8 directions and then further out, clear of `obstacles`, of the other balloons and
// of the targets, inside `bounds`; if nothing is clear, the spot tried that touches fewest.
// Balloons are placed in the order given.
std::vector<Balloon> placeBalloons(const std::vector<Target> &targets, const std::vector<QRectF> &obstacles,
                                   const QRectF &bounds, qreal radius = kRadius);

// D10-2-3 (recommended answer): a circle with the number in 8 pt bold, and a thin leader line
// from the circle to a small dot on the item.
void paintBalloon(QPainter &painter, const Balloon &balloon, qreal radius = kRadius);

// Where each of `bom`'s places sits on `scene` (only those shown), through `toPage` (scene ->
// page), with the item boxes of the drawing as obstacles. LAMP-style connectors that are not
// placed in the layout have no balloon.
struct Layout {
    std::vector<Target> targets;
    std::vector<QRectF> obstacles;
};
Layout layoutTargets(const LayoutScene &scene, const bom::Bom &bom, const QTransform &toPage);

// What scene.render(painter, target, source, Qt::KeepAspectRatio) does: scale to fit, the
// source's top-left corner on the target's.
QTransform renderTransform(const QRectF &source, const QRectF &target);

} // namespace balloons
} // namespace tbh::app
