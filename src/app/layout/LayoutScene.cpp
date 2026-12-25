// SPDX-License-Identifier: GPL-3.0-or-later
#include "layout/LayoutScene.h"

#include "calc/PhotoMeasure.h"
#include "layout/PhotoImport.h"

#include "Preferences.h"
#include "SelectionModel.h"
#include "calc/Bundle.h"
#include "calc/WireLength.h"
#include "model/Queries.h"
#include "ui/CanvasView.h"
#include "ui/Format.h"
#include "ui/WireColors.h"

#include <QPainter>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <memory>

namespace tbh::app {

LayoutScene::LayoutScene(HarnessModel *model, SelectionModel *selection, QObject *parent)
    : QGraphicsScene(parent)
    , m_model(model)
    , m_selection(selection)
{
    setSceneRect(-5000, -5000, 10000, 10000);
    connect(model, &HarnessModel::harnessReset, this, &LayoutScene::rebuild);
    connect(model, &HarnessModel::entityAdded, this, &LayoutScene::onAdded);
    connect(model, &HarnessModel::entityChanged, this, &LayoutScene::onChanged);
    connect(model, &HarnessModel::entityRemoved, this, &LayoutScene::onRemoved);
    connect(model, &HarnessModel::infoChanged, this, &LayoutScene::scheduleRefresh); // units
    connect(model, &HarnessModel::settingsChanged, this, &LayoutScene::scheduleRefresh); // packing factor
    connect(model, &HarnessModel::libraryChanged, this, &LayoutScene::scheduleRefresh);
    connect(model, &HarnessModel::photoChanged, this, &LayoutScene::loadPhoto);
    connect(this, &QGraphicsScene::selectionChanged, this, &LayoutScene::syncSelectionToModel);
    connect(selection, &SelectionModel::selectionChanged, this, &LayoutScene::syncSelectionFromModel);
    rebuild();
}

LayoutScene::~LayoutScene()
{
    const QSignalBlocker blocker(this);
    clear();
}

void LayoutScene::rebuild()
{
    {
        const QSignalBlocker blocker(this);
        clear();
    }
    m_nodes.clear();
    m_segments.clear();
    m_notes.clear();
    m_accessories.clear();
    const Harness &h = m_model->harness();
    for (const LayoutNode &n : h.layoutNodes)
        addNode(n);
    for (const LayoutSegment &s : h.layoutSegments)
        addSegment(s);
    for (const Note &n : h.notes)
        addNote(n);
    for (const LayoutAccessory &a : h.accessories)
        addAccessory(a);
    refreshCaptions();
    loadPhoto();
}

void LayoutScene::addNode(const LayoutNode &node)
{
    auto *item = new LayoutNodeItem(node);
    addItem(item);
    m_nodes.insert(node.id, item);
}

void LayoutScene::addSegment(const LayoutSegment &segment)
{
    auto *item = new LayoutSegmentItem(segment);
    addItem(item);
    m_segments.insert(segment.id, item);
    updateSegmentEnds(item);
}

void LayoutScene::addNote(const Note &note)
{
    if (note.canvas != NoteCanvas::Layout)
        return;
    auto *item = new NoteItem(note, [this](const QPointF &p) { return snapped(p); });
    item->setFlagTextShown(m_flagNoteText);
    addItem(item);
    m_notes.insert(note.id, item);
    refreshFlagNumbers();
}

void LayoutScene::refreshFlagNumbers()
{
    const QHash<QString, int> numbers = flagNoteNumbers(m_model->harness());
    for (auto it = m_notes.cbegin(); it != m_notes.cend(); ++it) {
        it.value()->setFlagNumber(numbers.value(it.key()));
        it.value()->setVisible(m_flagNotesShown || !it.value()->isFlag());
    }
}

void LayoutScene::setFlagNoteTextShown(bool on)
{
    m_flagNoteText = on;
    for (NoteItem *item : std::as_const(m_notes))
        item->setFlagTextShown(on);
}

void LayoutScene::setFlagNotesShown(bool on)
{
    m_flagNotesShown = on;
    refreshFlagNumbers();
}

void LayoutScene::addAccessory(const LayoutAccessory &accessory)
{
    auto *item = new LayoutAccessoryItem(accessory);
    addItem(item);
    m_accessories.insert(accessory.id, item);
    placeAccessory(item);
}

qreal LayoutScene::accessoryParameter(const LayoutAccessory &accessory, const LayoutSegment &segment)
{
    return segment.lengthMm > 0 ? std::clamp(accessory.offsetMm / segment.lengthMm, 0.0, 1.0) : 0.5;
}

void LayoutScene::placeAccessory(LayoutAccessoryItem *item, std::optional<qreal> u)
{
    LayoutSegmentItem *segment = m_segments.value(item->accessory().segmentId);
    if (!segment)
        return;
    QPointF tangent;
    const QPointF point = segment->pointAt(u.value_or(accessoryParameter(item->accessory(), segment->segment())),
                                           &tangent);
    item->setPlacement(point, tangent, segment->lineWidth());
}

void LayoutScene::placeAccessoriesOn(const QString &segmentId)
{
    for (LayoutAccessoryItem *item : std::as_const(m_accessories)) {
        if (item->accessory().segmentId == segmentId)
            placeAccessory(item);
    }
}

void LayoutScene::previewAccessory(const QString &id, qreal u)
{
    if (LayoutAccessoryItem *item = m_accessories.value(id))
        placeAccessory(item, u);
}

void LayoutScene::previewSegment(const LayoutSegment &segment)
{
    if (LayoutSegmentItem *item = m_segments.value(segment.id)) {
        item->setSegment(segment);
        updateSegmentEnds(item);
    }
}

void LayoutScene::updateSegmentEnds(LayoutSegmentItem *item)
{
    LayoutNodeItem *a = m_nodes.value(item->segment().nodeA);
    LayoutNodeItem *b = m_nodes.value(item->segment().nodeB);
    if (a && b)
        item->setEnds(a->pos(), b->pos());
    updateLegs(a);
    updateLegs(b);
    placeAccessoriesOn(item->id());
}

void LayoutScene::updateLegs(LayoutNodeItem *node)
{
    if (!node)
        return;
    std::vector<LayoutNodeItem::Leg> legs;
    for (const LayoutSegmentItem *segment : std::as_const(m_segments)) {
        const LayoutSegment &s = segment->segment();
        const QString other = s.nodeA == node->id() ? s.nodeB : s.nodeB == node->id() ? s.nodeA : QString();
        const LayoutNodeItem *far = other.isEmpty() ? nullptr : m_nodes.value(other);
        if (!far)
            continue;
        // A curved segment leaves towards its control point (the curve's end tangent), one
        // drawn through route points towards the first of them.
        const QPointF toward = !s.via.empty() ? (s.nodeA == node->id() ? s.via.front() : s.via.back())
                               : s.bend ? bendControlPoint(segment->endA(), segment->endB(), s.bend) : far->pos();
        QPointF d = toward - node->pos();
        if (std::hypot(d.x(), d.y()) < 1e-6)
            d = far->pos() - node->pos();
        const qreal length = std::hypot(d.x(), d.y());
        legs.push_back({length > 1e-6 ? d / length : QPointF(1, 0), segment->lineWidth()});
    }
    // Model order of segments is not stable in a hash; sort so equal sets compare equal.
    std::sort(legs.begin(), legs.end(), [](const LayoutNodeItem::Leg &l, const LayoutNodeItem::Leg &r) {
        return std::atan2(l.direction.y(), l.direction.x()) < std::atan2(r.direction.y(), r.direction.x());
    });
    node->setLegs(std::move(legs));
}

void LayoutScene::nodeMoved(LayoutNodeItem *item)
{
    for (LayoutSegmentItem *segment : std::as_const(m_segments)) {
        if (segment->segment().nodeA == item->id() || segment->segment().nodeB == item->id())
            updateSegmentEnds(segment);
    }
}

void LayoutScene::onAdded(EntityKind kind, const QString &id)
{
    if (kind == EntityKind::LayoutNode)
        addNode(*m_model->find<LayoutNode>(id));
    else if (kind == EntityKind::LayoutSegment)
        addSegment(*m_model->find<LayoutSegment>(id));
    else if (kind == EntityKind::Note)
        addNote(*m_model->find<Note>(id));
    else if (kind == EntityKind::LayoutAccessory)
        addAccessory(*m_model->find<LayoutAccessory>(id));
    scheduleRefresh();
}

void LayoutScene::onChanged(EntityKind kind, const QString &id)
{
    if (kind == EntityKind::LayoutNode) {
        if (LayoutNodeItem *item = m_nodes.value(id)) {
            item->setNode(*m_model->find<LayoutNode>(id), {}); // label follows in refreshCaptions()
            nodeMoved(item);
        }
    } else if (kind == EntityKind::LayoutSegment) {
        if (LayoutSegmentItem *item = m_segments.value(id)) {
            const LayoutSegment old = item->segment();
            item->setSegment(*m_model->find<LayoutSegment>(id));
            updateSegmentEnds(item);
            updateLegs(m_nodes.value(old.nodeA)); // in case the segment was re-attached
            updateLegs(m_nodes.value(old.nodeB));
        }
    } else if (kind == EntityKind::Note) {
        if (NoteItem *item = m_notes.value(id))
            item->setNote(*m_model->find<Note>(id));
        refreshFlagNumbers();
        return; // notes do not affect captions
    } else if (kind == EntityKind::LayoutAccessory) {
        if (LayoutAccessoryItem *item = m_accessories.value(id)) {
            item->setAccessory(*m_model->find<LayoutAccessory>(id));
            placeAccessory(item);
        }
        return;
    }
    scheduleRefresh();
}

void LayoutScene::onRemoved(EntityKind kind, const QString &id)
{
    if (kind == EntityKind::Note) {
        delete m_notes.take(id);
        refreshFlagNumbers();
        return;
    }
    if (kind == EntityKind::LayoutAccessory) {
        delete m_accessories.take(id);
        return;
    }
    if (kind == EntityKind::LayoutNode)
        delete m_nodes.take(id);
    else if (kind == EntityKind::LayoutSegment) {
        std::unique_ptr<LayoutSegmentItem> item(m_segments.take(id));
        if (item) {
            updateLegs(m_nodes.value(item->segment().nodeA));
            updateLegs(m_nodes.value(item->segment().nodeB));
        }
    }
    scheduleRefresh();
}

void LayoutScene::scheduleRefresh()
{
    if (m_refreshPending)
        return;
    m_refreshPending = true;
    QTimer::singleShot(0, this, [this] {
        m_refreshPending = false;
        refreshCaptions();
    });
}

void LayoutScene::refreshCaptions()
{
    const Harness &h = m_model->harness();
    const calc::LayoutGraph graph(h);
    const auto usage = calc::wiresBySegment(h, graph);
    m_factory = calc::factoryOnlyParts(h, usage);
    QHash<QString, QString> labels;
    for (const LayoutRef &ref : layoutRefs(h))
        labels.insert(ref.refId, ref.label);
    QSet<QString> cutEnds;
    for (const FreeEnd &f : h.freeEnds) {
        if (f.kind == FreeEndKind::Cut)
            cutEnds.insert(f.id);
    }
    for (LayoutNodeItem *item : std::as_const(m_nodes)) {
        const LayoutNode &node = item->node();
        // A cut (both its cut ends at this point) is labeled with how far it is from the
        // nearest factory connector: where an installer measures from to find it.
        if (cutEnds.contains(node.refId)) {
            item->setNode(node, tr("Cut"));
            const auto factory = calc::nearestFactoryConnector(h, graph, item->id());
            const Connector *c = factory ? m_model->find<Connector>(factory->connectorId) : nullptr;
            item->setSubLabel(c && m_showLengths
                                  ? tr("%1 from %2").arg(formatLengthWords(factory->distanceMm, h.info.units), c->label)
                                  : QString());
            continue;
        }
        // Splices side by side at one point show together, e.g. "S1, S2".
        QStringList names{labels.value(node.refId)};
        for (const QString &id : node.sharedRefIds)
            names.append(labels.value(id));
        item->setNode(node, names.join(tr(", ")));
        // Splice covering (Phase 12): a band over the splice (the first of splices side by
        // side that has one).
        SpliceCoveringKind covering = SpliceCoveringKind::None;
        if (node.type == LayoutNodeType::Splice) {
            QStringList ids{node.refId};
            ids.append(QStringList(node.sharedRefIds.begin(), node.sharedRefIds.end()));
            for (const QString &id : std::as_const(ids)) {
                const Splice *s = m_model->find<Splice>(id);
                if (s && s->covering.kind != SpliceCoveringKind::None) {
                    covering = s->covering.kind;
                    break;
                }
            }
        }
        item->setCovering(covering);
        // A splice partway along a run shows where it goes, the way a builder finds it: its
        // distance from the connector at an end of the run (else from the nearer end). The
        // segment captions beside it only show the pieces.
        if (const auto at = m_showLengths ? calc::splicePositionInRun(h, item->id()) : std::nullopt) {
            const LayoutNode *from = m_model->find<LayoutNode>(at->fromNodeId);
            const QString name = !from || from->refId.isEmpty() ? tr("the branch point")
                                                                : labels.value(from->refId);
            item->setSubLabel(tr("%1 from %2").arg(formatLengthWords(at->distanceMm, h.info.units), name));
        } else {
            item->setSubLabel(QString());
        }
    }

    const Library &library = m_model->library();
    QHash<QString, const Wire *> wiresById;
    for (const Wire &w : h.wires)
        wiresById.insert(w.id, &w);
    QHash<QString, int> twistGroup; // conductor wire id -> its twisted cable's index
    for (size_t c = 0; c < h.cables.size(); ++c) {
        if (h.cables[c].twisted) {
            for (const QString &id : h.cables[c].wireIds)
                twistGroup.insert(id, int(c));
        }
    }
    QHash<QString, const calc::Problem *> lengthProblems; // supplied wire id -> its problem
    std::vector<calc::Problem> suppliedProblems;
    if (m_showLengthChecks)
        calc::addSuppliedLengthProblems(h, graph, preferences::problemOptions(), suppliedProblems);
    for (const calc::Problem &p : suppliedProblems)
        lengthProblems.insert(p.itemId, &p);
    for (LayoutSegmentItem *item : std::as_const(m_segments)) {
        const LayoutSegment &s = item->segment();
        const auto wires = usage.value(s.id); // in model order: stripes line up across segments
        QString lengthText = s.lengthMm > 0 ? formatLength(s.lengthMm, h.info.units) : tr("no length");
        if (!m_showLengths)
            lengthText.clear();
        if (const Sleeving *sleeving = library.sleeving(s.sleevingId))
            lengthText += (lengthText.isEmpty() ? QString() : QStringLiteral(" \u00b7 ")) + sleeving->sizeLabel;
        QStringList details;
        if (!s.label.isEmpty())
            details << s.label;
        QStringList tip{lengthText, tr("%n wire(s)", nullptr, int(wires.size()))};
        QStringList layers;
        for (const ProtectionLayer &layer : s.protectionLayers) {
            if (const Sleeving *sleeving = library.sleeving(layer.sleevingId))
                layers << sleeving->family + u' ' + sleeving->sizeLabel;
        }
        if (!layers.isEmpty())
            tip << tr("Over the sleeving: %1").arg(layers.join(QStringLiteral(", ")));
        if (!wires.empty()) {
            const calc::BundleDiameter bundle = calc::bundleDiameter(h, library, wires);
            // "~" marks a diameter that uses estimated wire ODs.
            const QString diameter = QStringLiteral("\u00d8 %1%2")
                                         .arg(bundle.estimatedWireIds.empty() ? QString() : QStringLiteral("~"),
                                              formatLength(bundle.diameterMm, h.info.units));
            tip << diameter;
            if (m_showDiameters)
                details << diameter;
            // Single line: the stripes no longer show how many wires (D11-6-3 b).
            if (m_singleLine)
                details << tr("%n wire(s)", nullptr, int(wires.size()));
            QStringList cables;
            for (const Cable &c : h.cables) {
                const bool here = std::any_of(c.wireIds.begin(), c.wireIds.end(), [&](const QString &id) {
                    return std::find(wires.begin(), wires.end(), id) != wires.end();
                });
                if (here)
                    cables << (c.label.isEmpty() ? tr("(unlabeled)") : c.label);
            }
            if (!cables.isEmpty())
                tip << tr("Cables: %1").arg(cables.join(QStringLiteral(", ")));
        }
        if (!s.label.isEmpty())
            tip.prepend(s.label);
        auto check = LayoutSegmentItem::LengthCheck::Ok;
        for (const QString &id : wires) {
            const calc::Problem *problem = lengthProblems.value(id);
            if (!problem)
                continue;
            tip << problem->message;
            if (problem->error)
                check = LayoutSegmentItem::LengthCheck::Error;
            else if (check == LayoutSegmentItem::LengthCheck::Ok)
                check = LayoutSegmentItem::LengthCheck::Warning;
        }
        item->setLengthCheck(check);
        item->setCaption(lengthText, details.join(QStringLiteral(" \u00b7 ")));
        item->setToolTip(tip.join(QStringLiteral(" \u00b7 ")));
        std::vector<LayoutSegmentItem::WireStripe> stripes;
        stripes.reserve(wires.size());
        // A twisted cable's conductors side by side, where its first one comes, so they can
        // twist around each other; the same order on every segment.
        std::vector<bool> placed(wires.size(), false);
        for (size_t i = 0; i < wires.size(); ++i) {
            if (placed[i])
                continue;
            const int group = twistGroup.value(wires[i], -1);
            for (size_t j = i; j < wires.size(); ++j) {
                if (placed[j] || (j != i && (group < 0 || twistGroup.value(wires[j], -1) != group)))
                    continue;
                placed[j] = true;
                const Wire *w = wiresById.value(wires[j]);
                stripes.push_back({w ? wireColor(w->baseColor) : QColor(), w ? wireColor(w->stripeColor) : QColor(),
                                   w && w->factory, group});
            }
        }
        item->setWires(std::move(stripes));
        item->setSingleLine(m_singleLine);
        item->update();
    }
    // Branch boots follow the segment widths, accessories the bundle width.
    for (LayoutNodeItem *node : std::as_const(m_nodes))
        updateLegs(node);
    for (LayoutAccessoryItem *item : std::as_const(m_accessories))
        placeAccessory(item);
    applyHighlight();
}

void LayoutScene::setHighlight(const std::optional<calc::HighlightSet> &set)
{
    m_highlight = set;
    applyHighlight();
}

void LayoutScene::applyHighlight()
{
    const qreal kDimmed = isPhotoVisible() ? 0.5 : 0.18; // fainter would be lost on a photo
    constexpr qreal kFactory = 0.5; // the existing (factory) harness, faded
    const calc::HighlightSet *set = m_highlight ? &*m_highlight : nullptr;
    for (auto it = m_nodes.cbegin(); it != m_nodes.cend(); ++it) {
        const bool factory = m_factory.nodeIds.contains(it.key());
        it.value()->setVisible(m_showFactory || !factory);
        it.value()->setOpacity((!set || set->layoutNodes.contains(it.key()) ? 1.0 : kDimmed)
                               * (factory ? kFactory : 1.0));
    }
    for (auto it = m_segments.cbegin(); it != m_segments.cend(); ++it) {
        const bool factory = m_factory.segmentIds.contains(it.key());
        it.value()->setVisible(m_showFactory || !factory);
        it.value()->setOpacity((!set || set->layoutSegments.contains(it.key()) ? 1.0 : kDimmed)
                               * (factory ? kFactory : 1.0));
    }
    for (LayoutAccessoryItem *item : std::as_const(m_accessories)) {
        const bool factory = m_factory.segmentIds.contains(item->accessory().segmentId);
        item->setVisible(m_showFactory || !factory);
        item->setOpacity((!set || set->layoutSegments.contains(item->accessory().segmentId) ? 1.0 : kDimmed)
                         * (factory ? kFactory : 1.0));
    }
}

void LayoutScene::setLengthChecksShown(bool on)
{
    if (on == m_showLengthChecks)
        return;
    m_showLengthChecks = on;
    refreshCaptions();
}

void LayoutScene::setShowFactoryHarness(bool on)
{
    m_showFactory = on;
    applyHighlight();
}

void LayoutScene::setLengthsShown(bool on)
{
    m_showLengths = on;
    refreshCaptions();
}

void LayoutScene::setSingleLineWires(bool on)
{
    m_singleLine = on;
    refreshCaptions();
}

void LayoutScene::setShowBundleDiameters(bool on)
{
    m_showDiameters = on;
    refreshCaptions();
}

void LayoutScene::syncSelectionToModel()
{
    if (m_syncingSelection)
        return;
    // A selection made here replaces the whole selection (including the schematic's).
    Selection selection;
    for (QGraphicsItem *item : selectedItems()) {
        if (item->type() == LayoutNodeItemType)
            selection.layoutNodes.insert(static_cast<LayoutNodeItem *>(item)->id());
        else if (item->type() == LayoutSegmentItemType)
            selection.layoutSegments.insert(static_cast<LayoutSegmentItem *>(item)->id());
        else if (item->type() == NoteItemType)
            selection.notes.insert(static_cast<NoteItem *>(item)->id());
        else if (item->type() == LayoutAccessoryItemType)
            selection.accessories.insert(static_cast<LayoutAccessoryItem *>(item)->id());
    }
    m_syncingSelection = true;
    m_selection->setSelection(selection);
    m_syncingSelection = false;
}

void LayoutScene::syncSelectionFromModel()
{
    if (m_syncingSelection)
        return;
    m_syncingSelection = true;
    const Selection &s = m_selection->selection();
    for (auto it = m_nodes.cbegin(); it != m_nodes.cend(); ++it)
        it.value()->setSelected(s.layoutNodes.contains(it.key()));
    for (auto it = m_segments.cbegin(); it != m_segments.cend(); ++it)
        it.value()->setSelected(s.layoutSegments.contains(it.key()));
    for (auto it = m_notes.cbegin(); it != m_notes.cend(); ++it)
        it.value()->setSelected(s.notes.contains(it.key()));
    for (auto it = m_accessories.cbegin(); it != m_accessories.cend(); ++it)
        it.value()->setSelected(s.accessories.contains(it.key()));
    m_syncingSelection = false;
}

void LayoutScene::drawBackground(QPainter *painter, const QRectF &rect)
{
    drawCanvasBackground(painter, rect, palette());
    const QRectF target = photoRect();
    if (!target.intersects(rect))
        return;
    painter->save();
    if (m_photo.isNull()) { // the file has no readable picture
        painter->setPen(QPen(palette().color(QPalette::Text), 0, Qt::DashLine));
        painter->drawRect(target);
        painter->drawText(target, Qt::AlignCenter, tr("The photo cannot be shown."));
    } else {
        painter->setRenderHint(QPainter::SmoothPixmapTransform);
        painter->setOpacity(1 - m_photoTransparency);
        painter->drawPixmap(target, m_photo, m_photo.rect());
    }
    painter->restore();
}

void LayoutScene::drawForeground(QPainter *painter, const QRectF &)
{
    if (!isPhotoVisible())
        return;
    const Harness &h = m_model->harness();
    const qreal scale = std::max(painter->worldTransform().m11(), 1e-6);
    const QColor amber(0xff, 0xa0, 0x00);
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    // The same size on screen at any zoom, like a tool rather than a part of the drawing.
    auto draw = [&](const PhotoReference &r) {
        QPen under(QColor(0, 0, 0, 160), 5);
        under.setCosmetic(true);
        QPen line(amber, 2.5, Qt::DashLine);
        line.setCosmetic(true);
        for (const QPen &pen : {under, line}) {
            painter->setPen(pen);
            painter->drawLine(r.a, r.b);
        }
        painter->setPen(Qt::NoPen);
        painter->setBrush(amber);
        for (const QPointF &end : {r.a, r.b})
            painter->drawEllipse(end, 5 / scale, 5 / scale);
        if (r.lengthMm <= 0)
            return;
        painter->save();
        painter->translate((r.a + r.b) / 2);
        painter->scale(1 / scale, 1 / scale);
        const QString text = tr("%1: %2").arg(r.name, formatLength(r.lengthMm, h.info.units));
        painter->setPen(amber); // without a pen there is no bounding rectangle
        const QRectF field = painter->boundingRect(QRectF(8, 4, 1, 1), Qt::TextDontClip, text).adjusted(-4, -2, 4, 2);
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(0, 0, 0, 190));
        painter->drawRoundedRect(field, 3, 3);
        painter->setPen(amber);
        painter->drawText(field, Qt::AlignCenter, text);
        painter->restore();
    };
    bool previewed = false;
    for (const PhotoReference &r : calc::photoAt(*h.photo, photoRect()).references) {
        const bool preview = m_previewReference && m_previewReference->id == r.id;
        draw(preview ? *m_previewReference : r);
        previewed = previewed || preview;
    }
    if (m_previewReference && !previewed) // one being drawn
        draw(*m_previewReference);
    if (m_showPhotoHandles) {
        const QRectF frame = photoRect();
        QPen pen(amber, 2);
        pen.setCosmetic(true);
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(frame);
        painter->setBrush(amber);
        const qreal half = 6 / scale;
        for (const QPointF &corner : {frame.topLeft(), frame.topRight(), frame.bottomLeft(), frame.bottomRight()})
            painter->drawRect(QRectF(corner - QPointF(half, half), QSizeF(2 * half, 2 * half)));
    }
    painter->restore();
}

QPointF LayoutScene::snapped(const QPointF &point) const
{
    return snapToGrid() ? snapToCanvasGrid(point) : point;
}

QRectF LayoutScene::photoRect() const
{
    if (!isPhotoVisible())
        return {};
    const LayoutPhoto &photo = *m_model->harness().photo;
    return m_previewPhotoRect.value_or(QRectF(photo.position, photo.size));
}

void LayoutScene::setPhotoShown(bool on)
{
    if (on == m_showPhoto)
        return;
    m_showPhoto = on;
    loadPhoto();
}

void LayoutScene::setPhotoTransparency(double transparency)
{
    m_photoTransparency = std::clamp(transparency, 0.0, 1.0);
    update();
}

void LayoutScene::previewReference(const std::optional<PhotoReference> &reference)
{
    m_previewReference = reference;
    update();
}

void LayoutScene::previewPhotoRect(const std::optional<QRectF> &rect)
{
    m_previewPhotoRect = rect;
    update();
}

void LayoutScene::setPhotoHandlesShown(bool on)
{
    m_showPhotoHandles = on;
    update();
}

void LayoutScene::loadPhoto()
{
    m_previewReference.reset();
    m_previewPhotoRect.reset();
    const QByteArray bytes = isPhotoVisible() ? m_model->harness().photo->jpeg : QByteArray();
    if (bytes != m_photoBytes) {
        m_photoBytes = bytes;
        m_photo = bytes.isEmpty() ? QPixmap() : QPixmap::fromImage(decodePhoto(bytes));
    }
    applyHighlight();
    update();
}

} // namespace tbh::app
