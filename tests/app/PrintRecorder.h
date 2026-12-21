// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// A printer that prints nothing: it records the text drawn on each page, and where, so tests
// can check what a printed sheet says (a PDF's text is compressed and font-subset, so it
// cannot be searched). Pages are Letter landscape inside 10 mm margins, at 1200 dpi.

#include <QHash>
#include <QPaintEngine>
#include <QPrintEngine>
#include <QPrinter>
#include <QTextItem>

#include <climits>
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
    // The defaults turn shapes into polygons and the two polygon overloads call each other.
    void drawPolygon(const QPointF *, int, PolygonDrawMode) override {}
    void drawPolygon(const QPoint *, int, PolygonDrawMode) override {}
    void drawPath(const QPainterPath &) override {}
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

private:
    QPrinter::PrinterState m_state = QPrinter::Idle;
    QHash<int, QVariant> m_properties;
};

class RecordingPrinter : public QPrinter
{
public:
    RecordingPrinter() { setEngines(&m_engine, &m_engine); }

    const std::vector<std::vector<PrintedText>> &pages() const { return m_engine.pages; }
    const std::vector<std::vector<QRectF>> &images() const { return m_engine.images; }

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
