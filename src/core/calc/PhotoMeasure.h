// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Lengths measured on the photo under the layout (LayoutPhoto): the drawn length of a
// segment times the scale of a reference, a line drawn over something of known size.
// One flat scale: depth and perspective are not corrected, so the result is an estimate.

#include "model/Harness.h"

#include <QRectF>

#include <optional>
#include <vector>

namespace tbh::calc {

// A segment's drawn line from `a` to `b`: through its route points, or along its bend.
double drawnLength(const QPointF &a, const QPointF &b, const LayoutSegment &segment);

// Point at `fraction` (0..1) of the drawn length of the polyline a - via... - b, and the
// route points either side of it.
struct RouteSplit
{
    QPointF point;
    std::vector<QPointF> before;
    std::vector<QPointF> after;
};
RouteSplit splitRoute(const QPointF &a, const QPointF &b, const std::vector<QPointF> &via, double fraction);
// Fraction of the drawn length at the point of the polyline nearest `position`.
double fractionNear(const QPointF &a, const QPointF &b, const std::vector<QPointF> &via, const QPointF &position);

// The photo's reference with this id, or null.
const PhotoReference *photoReference(const Harness &harness, const QString &id);
// Millimeters per layout unit; nullopt for a reference without a length or drawn as a point.
std::optional<double> mmPerUnit(const PhotoReference &reference);
// The usable reference whose middle is nearest `position`, or null: things near each other
// on a photo are most likely about as far from the camera.
const PhotoReference *nearestReference(const Harness &harness, const QPointF &position);

// What the photo says the segment's length is: drawn length times the scale of its
// reference, plus photoExtraMm, to the whole millimeter. nullopt when the segment is not
// measured on the photo or its reference is gone.
std::optional<double> measuredLengthMm(const Harness &harness, const LayoutSegment &segment);
// Whether the entered length is the measured one, not one typed over it. Such a length
// follows when the drawing or the reference changes.
bool followsPhoto(const Harness &harness, const LayoutSegment &segment);

// Where a point on `photo` goes when the photo is drawn at `rect` instead.
QPointF movedWithPhoto(const LayoutPhoto &photo, const QRectF &rect, const QPointF &point);
// `photo` drawn at `rect`, its references still on the same things in the picture.
LayoutPhoto photoAt(const LayoutPhoto &photo, const QRectF &rect);

} // namespace tbh::calc
