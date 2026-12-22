// SPDX-License-Identifier: GPL-3.0-or-later
#include "print/Balloons.h"

#include "bom/BomCsv.h"
#include "calc/WireLength.h"
#include "layout/LayoutItems.h"
#include "layout/LayoutScene.h"
#include "model/HarnessModel.h"

#include <QFont>
#include <QLineF>
#include <QPainter>
#include <QSet>

#include <cmath>
#include <limits>

namespace tbh::app::balloons {

namespace {

const QColor kInk(0x1d, 0x20, 0x24);

QRectF circleRect(const QPointF &center, qreal radius)
{
    return QRectF(center.x() - radius, center.y() - radius, 2 * radius, 2 * radius);
}

// The point of `box` nearest to `from` on its edge (or `from` itself inside a point box).
QPointF edgePoint(const QRectF &box, const QPointF &from)
{
    if (box.width() <= 0 && box.height() <= 0)
        return box.center();
    return QPointF(std::clamp(from.x(), box.left(), box.right()), std::clamp(from.y(), box.top(), box.bottom()));
}

} // namespace

std::vector<Balloon> placeBalloons(const std::vector<Target> &targets, const std::vector<QRectF> &obstacles,
                                   const QRectF &bounds, qreal radius)
{
    // Up-right first (the usual drawing habit), then round the compass.
    static const QPointF kDirections[] = {{0.7071, -0.7071}, {0, -1},  {1, 0},   {-0.7071, -0.7071},
                                          {0.7071, 0.7071},  {0, 1},   {-1, 0},  {-0.7071, 0.7071}};
    const qreal gap = radius * 0.6; // between the item and the circle, and between circles
    std::vector<QRectF> taken = obstacles;
    for (const Target &t : targets)
        if (t.box.width() > 0 || t.box.height() > 0)
            taken.push_back(t.box);
    std::vector<Balloon> placed;
    for (const Target &t : targets) {
        // How many things a circle there would touch (outside the bounds: as good as many).
        auto overlaps = [&](const QPointF &center) {
            if (!bounds.contains(circleRect(center, radius)))
                return int(taken.size()) + 1;
            const QRectF circle = circleRect(center, radius + gap / 2);
            return int(std::count_if(taken.begin(), taken.end(), [&](const QRectF &r) { return r.intersects(circle); }));
        };
        std::optional<QPointF> chosen;
        QPointF fewest; // nothing clear: the spot touching the fewest things
        int fewestCount = std::numeric_limits<int>::max();
        for (int ring = 0; ring < 6 && !chosen; ++ring) {
            for (const QPointF &d : kDirections) {
                // Out from the box's edge in direction d, one balloon further per ring.
                const qreal reach = std::abs(d.x()) * t.box.width() / 2 + std::abs(d.y()) * t.box.height() / 2;
                const qreal distance = reach + gap + radius + ring * (2 * radius + gap);
                const QPointF center = t.box.center() + d * distance;
                const int count = overlaps(center);
                if (count == 0) {
                    chosen = center;
                    break;
                }
                if (count < fewestCount) {
                    fewest = center;
                    fewestCount = count;
                }
            }
        }
        Balloon b;
        b.number = t.number;
        b.center = chosen.value_or(fewest);
        b.anchor = edgePoint(t.box, b.center);
        taken.push_back(circleRect(b.center, radius));
        placed.push_back(b);
    }
    return placed;
}

void paintBalloon(QPainter &painter, const Balloon &balloon, qreal radius)
{
    painter.save();
    const qreal line = radius * 0.06; // about 0.5 pt at 7 mm
    painter.setPen(QPen(kInk, line));
    // Leader: from the circle's edge to the item, with a small dot there.
    const QLineF toAnchor(balloon.center, balloon.anchor);
    if (toAnchor.length() > radius) {
        QLineF leader = toAnchor;
        leader.setP1(toAnchor.pointAt(radius / toAnchor.length()));
        painter.drawLine(leader);
        painter.setBrush(kInk);
        painter.drawEllipse(balloon.anchor, radius * 0.12, radius * 0.12);
    }
    painter.setBrush(Qt::white);
    painter.drawEllipse(balloon.center, radius, radius);
    QFont font;
    font.setPixelSize(int(std::lround(8.0 * 1200 / 72))); // 8 pt on the 1/1200 in sheet
    font.setBold(true);
    painter.setFont(font);
    painter.drawText(circleRect(balloon.center, radius), Qt::AlignCenter, QString::number(balloon.number));
    painter.restore();
}

Layout layoutTargets(const LayoutScene &scene, const bom::Bom &bom, const QTransform &toPage)
{
    Layout out;
    const Harness &harness = scene.model()->harness();
    const bom::ItemNumbers numbers = bom::itemNumbers(bom);
    auto pageBox = [&](const QGraphicsItem *item) { return toPage.mapRect(item->sceneBoundingRect()); };
    auto spotOn = [&](const QString &segmentId, qreal at) -> std::optional<QRectF> {
        const LayoutSegmentItem *item = scene.segmentItem(segmentId);
        if (!item || !item->isVisible())
            return std::nullopt;
        const QPointF p = toPage.map(item->mapToScene(item->path().pointAtPercent(at)));
        return QRectF(p, QSizeF(0, 0));
    };
    // Obstacles: what the balloons must not cover (connector boxes, splice and end symbols,
    // labels and ties, segment captions).
    for (const LayoutNode &n : harness.layoutNodes)
        if (const LayoutNodeItem *item = scene.nodeItem(n.id); item && item->isVisible())
            out.obstacles.push_back(pageBox(item));
    for (const LayoutAccessory &a : harness.accessories)
        if (const LayoutAccessoryItem *item = scene.accessoryItem(a.id); item && item->isVisible())
            out.obstacles.push_back(pageBox(item));
    for (const LayoutSegment &s : harness.layoutSegments)
        if (const LayoutSegmentItem *item = scene.segmentItem(s.id); item && item->isVisible())
            out.obstacles.push_back(toPage.mapRect(item->mapRectToScene(item->labelRect())));

    // Node of a connector / splice / free end (also one sharing a splice or end node).
    auto nodeOf = [&](const QString &refId) -> const LayoutNodeItem * {
        for (const LayoutNode &n : harness.layoutNodes) {
            const bool match = n.refId == refId
                               || std::find(n.sharedRefIds.begin(), n.sharedRefIds.end(), refId) != n.sharedRefIds.end();
            if (match)
                return scene.nodeItem(n.id);
        }
        return nullptr;
    };
    // A cable's balloon sits on the segment that carries most of its conductors.
    const calc::LayoutGraph graph(harness);
    const auto bySegment = calc::wiresBySegment(harness, graph);
    auto cableSegment = [&](const QString &cableId) -> QString {
        const Cable *cable = nullptr;
        for (const Cable &c : harness.cables)
            if (c.id == cableId)
                cable = &c;
        if (!cable)
            return {};
        QString best;
        size_t bestCount = 0;
        for (const LayoutSegment &s : harness.layoutSegments) {
            const auto wires = bySegment.value(s.id);
            const size_t count = size_t(std::count_if(cable->wireIds.begin(), cable->wireIds.end(), [&](const QString &w) {
                return std::find(wires.begin(), wires.end(), w) != wires.end();
            }));
            if (count > bestCount) {
                best = s.id;
                bestCount = count;
            }
        }
        return best;
    };

    for (const bom::ItemPlace &place : bom.places) {
        std::optional<QRectF> box;
        switch (place.kind) {
        case bom::ItemPlace::Kind::Connector:
        case bom::ItemPlace::Kind::Splice:
        case bom::ItemPlace::Kind::FreeEnd:
            if (const LayoutNodeItem *item = nodeOf(place.id); item && item->isVisible())
                box = pageBox(item);
            break;
        case bom::ItemPlace::Kind::Accessory:
            if (const LayoutAccessoryItem *item = scene.accessoryItem(place.id); item && item->isVisible())
                box = pageBox(item);
            break;
        case bom::ItemPlace::Kind::Cable:
            box = spotOn(cableSegment(place.id), 0.35); // off the middle, where a sleeve's balloon goes
            break;
        case bom::ItemPlace::Kind::Sleeving:
            // The run's middle segment, at its middle.
            box = spotOn(place.segmentIds.value(place.segmentIds.size() / 2), 0.5);
            break;
        }
        const int number = bom::itemNumber(numbers, place);
        if (box && number > 0)
            out.targets.push_back({number, *box});
    }
    return out;
}

QTransform renderTransform(const QRectF &source, const QRectF &target)
{
    if (source.isEmpty())
        return {};
    // As QGraphicsScene::render(): one scale for both axes, the source's top-left corner on
    // the target's (not centred).
    const qreal scale = std::min(target.width() / source.width(), target.height() / source.height());
    return QTransform::fromTranslate(-source.left(), -source.top()) * QTransform::fromScale(scale, scale)
           * QTransform::fromTranslate(target.left(), target.top());
}

} // namespace tbh::app::balloons
