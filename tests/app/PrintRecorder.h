// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// A printer that prints nothing: it records the text drawn on each page, and where, so tests
// can check what a printed sheet says, and which colour is on top where (inkAt()) (a PDF's text is compressed and font-subset, so it
// cannot be searched). Pages are Letter landscape inside 10 mm margins, at 1200 dpi.

#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QPaintEngine>
#include <QPrintEngine>
#include <QPrinter>
#include <QTextItem>

#include <climits>
#include <cmath>
#include <vector>

namespace tbh::testing {

struct PrintedText
{
    QString text;
    QPointF position; // device units (1/1200 in), where the text's baseline starts
};

class RecordingPrintEngine : public QPaintEngine, public QPrintEngine
{
public:
    RecordingPrintEngine() : QPaintEngine(QPaintEngine::AllFeatures) {}

    std::vector<std::vector<PrintedText>> pages;
    std::vector<std::vector<QRectF>> images; // where images were drawn, per page (device units)

    // QPaintEngine
    bool begin(QPaintDevice *) override
    {
        pages.assign(1, {});
        images.assign(1, {});
        shapes.assign(1, {});
        m_state = QPrinter::Active;
        return true;
    }
    bool end() override
    {
        m_state = QPrinter::Idle;
        return true;
    }
    void updateState(const QPaintEngineState &) override {}
    void drawPixmap(const QRectF &, const QPixmap &, const QRectF &) override {}
    void drawImage(const QRectF &r, const QImage &, const QRectF &, Qt::ImageConversionFlags) override
    {
        images.back().push_back(state->transform().mapRect(r));
    }
    // The defaults turn shapes into polygons or paths (rectangles, lines, ellipses), and the
    // two polygon overloads call each other.
    void drawPolygon(const QPointF *points, int count, PolygonDrawMode mode) override
    {
        QPainterPath path;
        path.addPolygon(QPolygonF(QList<QPointF>(points, points + count)));
        if (mode != PolylineMode)
            path.closeSubpath();
        record(path, mode != PolylineMode);
    }
    void drawPolygon(const QPoint *points, int count, PolygonDrawMode mode) override
    {
        std::vector<QPointF> f(points, points + count);
        drawPolygon(f.data(), count, mode);
    }
    void drawPath(const QPainterPath &path) override { record(path, true); }
    void drawTextItem(const QPointF &p, const QTextItem &item) override
    {
        pages.back().push_back({item.text(), state->transform().map(p)});
    }
    Type type() const override { return QPaintEngine::User; }

    // QPrintEngine
    void setProperty(PrintEnginePropertyKey key, const QVariant &value) override { m_properties[int(key)] = value; }
    QVariant property(PrintEnginePropertyKey key) const override { return m_properties.value(int(key)); }
    bool newPage() override
    {
        pages.emplace_back();
        images.emplace_back();
        shapes.emplace_back();
        return true;
    }
    bool abort() override { return false; }
    int metric(QPaintDevice::PaintDeviceMetric metric) const override
    {
        // Letter landscape, 279.4 x 215.9 mm, less 10 mm margins: 259.4 x 195.9 mm.
        constexpr int dpi = 1200;
        switch (metric) {
        case QPaintDevice::PdmWidth:
            return int(259.4 / 25.4 * dpi);
        case QPaintDevice::PdmHeight:
            return int(195.9 / 25.4 * dpi);
        case QPaintDevice::PdmWidthMM:
            return 259;
        case QPaintDevice::PdmHeightMM:
            return 196;
        case QPaintDevice::PdmDpiX:
        case QPaintDevice::PdmDpiY:
        case QPaintDevice::PdmPhysicalDpiX:
        case QPaintDevice::PdmPhysicalDpiY:
            return dpi;
        case QPaintDevice::PdmNumColors:
            return INT_MAX;
        case QPaintDevice::PdmDepth:
            return 32;
        case QPaintDevice::PdmDevicePixelRatio:
            return 1;
        case QPaintDevice::PdmDevicePixelRatioScaled:
            return int(QPaintDevice::devicePixelRatioFScale());
        default:
            return 0;
        }
    }
    QPrinter::PrinterState printerState() const override { return m_state; }

    // The colour on top at `point` (device units) of page `page`, from the shapes drawn there
    // (text and images ignored); invalid where nothing was drawn.
    QColor inkAt(size_t page, const QPointF &point) const
    {
        QColor top;
        for (const PrintedShape &s : shapes.at(page)) {
            if (s.clipped && !s.clip.contains(point))
                continue;
            if (s.fill.style() != Qt::NoBrush && s.path.contains(point))
                top = s.fill.color();
            if (s.pen.style() != Qt::NoPen) {
                QPainterPathStroker stroker;
                stroker.setWidth(std::max<qreal>(s.penWidth, 1));
                stroker.setCapStyle(s.pen.capStyle());
                stroker.setJoinStyle(s.pen.joinStyle());
                if (stroker.createStroke(s.path).contains(point))
                    top = s.pen.color();
            }
        }
        return top;
    }

    struct PrintedShape
    {
        QPainterPath path; // device units
        QBrush fill;       // NoBrush: an outline only
        QPen pen;
        qreal penWidth = 0; // device units
        bool clipped = false;
        QPainterPath clip; // device units
    };
    std::vector<std::vector<PrintedShape>> shapes;

private:
    void record(const QPainterPath &path, bool filled)
    {
        const QTransform t = state->transform();
        PrintedShape s;
        s.path = t.map(path);
        s.fill = filled ? state->brush() : QBrush();
        s.pen = state->pen();
        s.penWidth = s.pen.widthF() * std::sqrt(std::abs(t.determinant()));
        if (painter() && painter()->hasClipping()) {
            s.clipped = true;
            s.clip = t.map(painter()->clipPath());
        }
        shapes.back().push_back(s);
    }

    QPrinter::PrinterState m_state = QPrinter::Idle;
    QHash<int, QVariant> m_properties;
};

class RecordingPrinter : public QPrinter
{
public:
    RecordingPrinter() { setEngines(&m_engine, &m_engine); }

    const std::vector<std::vector<PrintedText>> &pages() const { return m_engine.pages; }
    const std::vector<std::vector<QRectF>> &images() const { return m_engine.images; }
    QColor inkAt(size_t page, const QPointF &point) const { return m_engine.inkAt(page, point); }
    // Every shape drawn, per page, in drawing order.
    const std::vector<std::vector<RecordingPrintEngine::PrintedShape>> &shapes() const { return m_engine.shapes; }

    // Every text drawn on page `page`, in drawing order, joined by `separator`.
    QString pageText(size_t page, const QString &separator = QStringLiteral("\n")) const
    {
        QStringList texts;
        for (const PrintedText &t : m_engine.pages.at(page))
            texts << t.text;
        return texts.join(separator);
    }

private:
    RecordingPrintEngine m_engine;
};

} // namespace tbh::testing
