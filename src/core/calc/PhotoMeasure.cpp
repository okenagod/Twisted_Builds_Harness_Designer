// SPDX-License-Identifier: GPL-3.0-or-later
#include "calc/PhotoMeasure.h"

#include <QLineF>

#include <algorithm>
#include <cmath>
#include <limits>

namespace tbh::calc {

namespace {

std::vector<QPointF> polyline(const QPointF &a, const QPointF &b, const std::vector<QPointF> &via)
{
    std::vector<QPointF> points{a};
    points.insert(points.end(), via.begin(), via.end());
    points.push_back(b);
    return points;
}

double polylineLength(const std::vector<QPointF> &points)
{
    double length = 0;
    for (size_t i = 1; i < points.size(); ++i)
        length += QLineF(points[i - 1], points[i]).length();
    return length;
}

const LayoutNode *findNode(const Harness &harness, const QString &id)
{
    const auto it = std::find_if(harness.layoutNodes.begin(), harness.layoutNodes.end(),
                                 [&](const LayoutNode &n) { return n.id == id; });
    return it == harness.layoutNodes.end() ? nullptr : &*it;
}

} // namespace

double drawnLength(const QPointF &a, const QPointF &b, const LayoutSegment &segment)
{
    if (!segment.via.empty() || !segment.bend)
        return polylineLength(polyline(a, b, segment.via));
    // Quadratic Bezier (LayoutSegment::bend), as a polyline fine enough for a millimeter.
    const QPointF d = b - a;
    const QPointF c = a + segment.bend->x() * d + segment.bend->y() * QPointF(-d.y(), d.x());
    constexpr int kSteps = 200;
    std::vector<QPointF> points;
    for (int i = 0; i <= kSteps; ++i) {
        const double u = double(i) / kSteps;
        points.push_back((1 - u) * (1 - u) * a + 2 * (1 - u) * u * c + u * u * b);
    }
    return polylineLength(points);
}

RouteSplit splitRoute(const QPointF &a, const QPointF &b, const std::vector<QPointF> &via, double fraction)
{
    const std::vector<QPointF> points = polyline(a, b, via);
    double left = std::clamp(fraction, 0.0, 1.0) * polylineLength(points);
    RouteSplit split{b, via, {}};
    for (size_t i = 1; i < points.size(); ++i) {
        const double length = QLineF(points[i - 1], points[i]).length();
        if (left > length) {
            left -= length;
            continue;
        }
        split.point = length > 0 ? points[i - 1] + (points[i] - points[i - 1]) * (left / length) : points[i];
        split.before.assign(points.begin() + 1, points.begin() + qsizetype(i));
        split.after.assign(points.begin() + qsizetype(i), points.end() - 1);
        // A route point right at the split is the split.
        constexpr double kSame = 1e-6;
        if (!split.before.empty() && QLineF(split.before.back(), split.point).length() < kSame)
            split.before.pop_back();
        if (!split.after.empty() && QLineF(split.after.front(), split.point).length() < kSame)
            split.after.erase(split.after.begin());
        break;
    }
    return split;
}

double fractionNear(const QPointF &a, const QPointF &b, const std::vector<QPointF> &via, const QPointF &position)
{
    const std::vector<QPointF> points = polyline(a, b, via);
    const double total = polylineLength(points);
    double best = 0, bestDistance = std::numeric_limits<double>::max(), before = 0;
    for (size_t i = 1; i < points.size(); ++i) {
        const QPointF d = points[i] - points[i - 1];
        const double length = std::hypot(d.x(), d.y());
        const double t = length > 0
                             ? std::clamp(QPointF::dotProduct(position - points[i - 1], d) / (length * length), 0.0, 1.0)
                             : 0.0;
        const double distance = QLineF(points[i - 1] + t * d, position).length();
        if (distance < bestDistance) {
            bestDistance = distance;
            best = before + t * length;
        }
        before += length;
    }
    return total > 0 ? best / total : 0.0;
}

const PhotoReference *photoReference(const Harness &harness, const QString &id)
{
    if (!harness.photo || id.isEmpty())
        return nullptr;
    const auto &list = harness.photo->references;
    const auto it = std::find_if(list.begin(), list.end(), [&](const PhotoReference &r) { return r.id == id; });
    return it == list.end() ? nullptr : &*it;
}

std::optional<double> mmPerUnit(const PhotoReference &reference)
{
    const double drawn = QLineF(reference.a, reference.b).length();
    if (reference.lengthMm <= 0 || drawn < 1e-6)
        return std::nullopt;
    return reference.lengthMm / drawn;
}

const PhotoReference *nearestReference(const Harness &harness, const QPointF &position)
{
    const PhotoReference *best = nullptr;
    double bestDistance = 0;
    if (!harness.photo)
        return nullptr;
    for (const PhotoReference &r : harness.photo->references) {
        const double distance = QLineF((r.a + r.b) / 2, position).length();
        if (mmPerUnit(r) && (!best || distance < bestDistance)) {
            best = &r;
            bestDistance = distance;
        }
    }
    return best;
}

std::optional<double> measuredLengthMm(const Harness &harness, const LayoutSegment &segment)
{
    const PhotoReference *reference = photoReference(harness, segment.photoReferenceId);
    const auto scale = reference ? mmPerUnit(*reference) : std::nullopt;
    const LayoutNode *a = findNode(harness, segment.nodeA);
    const LayoutNode *b = findNode(harness, segment.nodeB);
    if (!scale || !a || !b)
        return std::nullopt;
    return std::round(drawnLength(a->position, b->position, segment) * *scale + segment.photoExtraMm);
}

bool followsPhoto(const Harness &harness, const LayoutSegment &segment)
{
    // A split shares out the whole millimeters, so each piece may be off by one.
    constexpr double kTolerance = 1.0;
    const auto measured = measuredLengthMm(harness, segment);
    return measured && std::abs(*measured - segment.lengthMm) <= kTolerance;
}

QPointF movedWithPhoto(const LayoutPhoto &photo, const QRectF &rect, const QPointF &point)
{
    if (photo.size.isEmpty())
        return point;
    const QPointF offset = point - photo.position;
    return rect.topLeft() + QPointF(offset.x() * rect.width() / photo.size.width(),
                                    offset.y() * rect.height() / photo.size.height());
}

LayoutPhoto photoAt(const LayoutPhoto &photo, const QRectF &rect)
{
    LayoutPhoto placed = photo;
    placed.position = rect.topLeft();
    placed.size = rect.size();
    for (PhotoReference &r : placed.references) {
        r.a = movedWithPhoto(photo, rect, r.a);
        r.b = movedWithPhoto(photo, rect, r.b);
    }
    return placed;
}

} // namespace tbh::calc
