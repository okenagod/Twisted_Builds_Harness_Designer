// SPDX-License-Identifier: GPL-3.0-or-later
#include "layout/PhotoImport.h"

#include <QBuffer>
#include <QColorSpace>
#include <QCoreApplication>
#include <QImageReader>
#include <QImageWriter>
#include <QPainter>

#include <algorithm>

namespace tbh::app {

namespace {

class Tr
{
    Q_DECLARE_TR_FUNCTIONS(tbh::app::PhotoImport)
};

constexpr int kMaxPixels = 4000;       // longer side
constexpr qreal kLayoutSize = 900.0;   // longer side as drawn: symbols and texts stay readable

} // namespace

std::optional<QByteArray> importPhoto(const QString &path, QString *error)
{
    auto failed = [&](const QString &reason) {
        if (error)
            *error = Tr::tr("Could not read the photo \"%1\": %2").arg(path, reason);
        return std::nullopt;
    };
    QImageReader reader(path);
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);
    // Decoded at the size it is kept at: a phone photo at full size takes hundreds of MB.
    if (const QSize size = reader.size(); std::max(size.width(), size.height()) > kMaxPixels)
        reader.setScaledSize(size.scaled(kMaxPixels, kMaxPixels, Qt::KeepAspectRatio));
    QImage image = reader.read();
    if (image.isNull())
        return failed(reader.errorString());
    if (std::max(image.width(), image.height()) > kMaxPixels)
        image = image.scaled(kMaxPixels, kMaxPixels, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (image.colorSpace().isValid())
        image.convertToColorSpace(QColorSpace(QColorSpace::SRgb));
    // Painted onto a new image, which leaves texts and other metadata behind.
    QImage clean(image.size(), QImage::Format_RGB32);
    clean.fill(Qt::white);
    QPainter painter(&clean);
    painter.drawImage(QRect(QPoint(0, 0), clean.size()), image);
    painter.end();

    QByteArray jpeg;
    QBuffer buffer(&jpeg);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter writer(&buffer, "jpeg");
    writer.setQuality(90);
    if (!writer.write(clean))
        return failed(writer.errorString());
    return jpeg;
}

QImage decodePhoto(const QByteArray &jpeg)
{
    QByteArray bytes = jpeg;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, "jpeg");
    reader.setDecideFormatFromContent(false);
    // The bytes may come from someone else's file: only what importPhoto() could have written.
    const QSize size = reader.size();
    if (size.isEmpty() || std::max(size.width(), size.height()) > kMaxPixels)
        return {};
    return reader.read();
}

std::optional<LayoutPhoto> makeLayoutPhoto(const QByteArray &jpeg, const QPointF &center)
{
    const QImage image = decodePhoto(jpeg);
    if (image.isNull())
        return std::nullopt;
    LayoutPhoto photo;
    photo.jpeg = jpeg;
    photo.size = QSizeF(image.size()).scaled(kLayoutSize, kLayoutSize, Qt::KeepAspectRatio);
    photo.position = center - QPointF(photo.size.width(), photo.size.height()) / 2;
    return photo;
}

} // namespace tbh::app
