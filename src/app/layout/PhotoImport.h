// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Harness.h"

#include <QImage>

#include <optional>

namespace tbh::app {

// Longer side of a photo as drawn, in layout units: symbols and texts stay readable on it.
constexpr double kPhotoSize = 900.0;
// What it can be resized to.
constexpr double kMinPhotoSize = 100.0;
constexpr double kMaxPhotoSize = 8000.0;

// Reads an image file for LayoutPhoto::jpeg: turned upright (EXIF rotation), at most 4000
// pixels on its longer side, saved again as JPEG. Nothing but the picture is kept: no
// location, camera or other metadata. nullopt with `error` when it cannot be read.
std::optional<QByteArray> importPhoto(const QString &path, QString *error);

// Decodes LayoutPhoto::jpeg; null when it is not a JPEG or larger than importPhoto() writes.
QImage decodePhoto(const QByteArray &jpeg);

// A layout photo showing `jpeg` around layout point `center`, `longerSide` long.
std::optional<LayoutPhoto> makeLayoutPhoto(const QByteArray &jpeg, const QPointF &center,
                                           double longerSide = kPhotoSize);

} // namespace tbh::app
