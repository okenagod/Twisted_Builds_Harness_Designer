// SPDX-License-Identifier: GPL-3.0-or-later
#include "layout/LayoutView.h"

#include "Document.h"
#include "SelectionModel.h"
#include "calc/PhotoMeasure.h"
#include "calc/WireLength.h"
#include "commands/EditOps.h"
#include "commands/EntityCommands.h"
#include "commands/HarnessCommands.h"
#include "layout/LayoutScene.h"
#include "layout/PhotoImport.h"
#include "model/Queries.h"
#include "ui/Format.h"

#include <QApplication>
#include <QGraphicsLineItem>
#include <QGraphicsPathItem>
#include <QLineF>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QContextMenuEvent>
#include <QPushButton>
#include <QSplitter>
#include <QTimer>
#include <QVBoxLayout>

namespace tbh::app {

LayoutView::LayoutView(Document *document, SelectionModel *selection, QWidget *parent)
    : CanvasView(parent)
    , m_document(document)
    , m_selection(selection)
    , m_scene(new LayoutScene(document->model(), selection, this))
{
    setScene(m_scene);
    m_scene->setLengthChecksShown(true);
    m_scene->setPhotoShown(true);
    setAccessibleName(tr("Layout editor"));
    setAccessibleDescription(tr("Branch points and segments of the physical harness. Press ] or [ to move "
                                "between items, arrow keys to move points, Delete to delete."));
    centerOn(0, 0);
    connect(document->model(), &HarnessModel::harnessReset, this, [this] {
        closeEditor();
        cancelSegment();
        fitWhenShown();
    });
}

void LayoutView::setTool(Tool tool)
{
    m_tool = tool;
    cancelSegment();
    m_scene->setPhotoHandlesShown(tool == Tool::Photo);
    viewport()->setCursor(tool == Tool::Select || tool == Tool::Photo ? Qt::ArrowCursor : Qt::CrossCursor);
    if (tool == Tool::Photo)
        emit statusMessage(tr("Drag a corner to resize the photo, or the photo to move it. What is measured on it goes "
                              "along; hold Shift to take everything on it along."));
}

void LayoutView::setSnapToGrid(bool on)
{
    m_scene->setSnapToGrid(on);
}

LayoutNodeItem *LayoutView::nodeAt(const QPoint &viewPos) const
{
    for (QGraphicsItem *item : items(viewPos)) {
        if (item->type() == LayoutNodeItemType)
            return static_cast<LayoutNodeItem *>(item);
    }
    return nullptr;
}

LayoutNodeItem *LayoutView::nodeNear(const QPointF &scenePos, const QSet<QString> &exclude,
                                     qreal toleranceGrid, qreal tolerancePixels) const
{
    const qreal tolerance = std::max(toleranceGrid * kCanvasGrid, tolerancePixels / std::max(transform().m11(), 1e-6));
    LayoutNodeItem *best = nullptr;
    qreal bestDistance = tolerance;
    for (const LayoutNode &node : m_document->model()->harness().layoutNodes) {
        if (exclude.contains(node.id))
            continue;
        LayoutNodeItem *item = m_scene->nodeItem(node.id);
        if (!item)
            continue;
        const qreal distance = QLineF(item->pos(), scenePos).length();
        if (distance <= bestDistance) {
            best = item;
            bestDistance = distance;
        }
    }
    return best;
}

LayoutNodeItem *LayoutView::nodeLeadAt(const QPoint &viewPos) const
{
    LayoutNodeItem *node = nodeAt(viewPos);
    return node && node->isStubAt(node->mapFromScene(mapToScene(viewPos))) ? node : nullptr;
}

void LayoutView::setHoveredLead(LayoutNodeItem *node)
{
    const QString id = node ? node->id() : QString();
    if (id == m_hoveredLead)
        return;
    if (LayoutNodeItem *old = m_scene->nodeItem(m_hoveredLead))
        old->setStubHovered(false);
    m_hoveredLead = id;
    if (node)
        node->setStubHovered(true);
    if (m_tool == Tool::Select)
        viewport()->setCursor(node ? Qt::CrossCursor : Qt::ArrowCursor);
}

QPointF LayoutView::nextPlacePosition()
{
    // The first free spot from the view's center on: diagonally in runs of 8, each run starting
    // further right, so many items placed at once stay visible. In view if one is free there.
    const QRectF visible = mapToScene(viewport()->rect()).boundingRect();
    const std::vector<LayoutNode> &nodes = m_document->model()->harness().layoutNodes;
    auto isFree = [&](const QPointF &p) {
        return std::none_of(nodes.begin(), nodes.end(), [&](const LayoutNode &n) {
            const QPointF d = n.position - p;
            return std::abs(d.x()) < 25 && std::abs(d.y()) < 25;
        });
    };
    std::optional<QPointF> outside;
    for (int n = 0; n < 200; ++n) {
        const int step = n % 8;
        const int run = (n / 8 + 1) / 2 * (n / 8 % 2 ? 1 : -1); // 0, 1, -1, 2, -2...
        const QPointF p = snapToCanvasGrid(visible.center() + QPointF(30 * step + 120 * run, 30 * step));
        if (!isFree(p))
            continue;
        if (visible.contains(p))
            return p;
        if (!outside)
            outside = p;
    }
    return outside.value_or(snapToCanvasGrid(visible.center()));
}

void LayoutView::addBranchPoint()
{
    LayoutNode node{newId(), LayoutNodeType::Branch, {}, nextPlacePosition(), {}};
    const QString id = node.id;
    m_document->undoStack()->push(
        new AddEntityCommand<LayoutNode>(m_document->model(), std::move(node), {}, tr("Add branch point")));
    Selection s;
    s.layoutNodes.insert(id);
    m_selection->setSelection(s);
}

void LayoutView::placeRefs(const std::vector<LayoutRef> &refs)
{
    if (refs.empty())
        return;
    HarnessModel *model = m_document->model();
    QUndoStack *stack = m_document->undoStack();
    stack->beginMacro(tr("Place in layout"));
    Selection s;
    QSet<QString> placedWithPair;
    for (const LayoutRef &ref : refs) {
        if (placedWithPair.contains(ref.refId))
            continue;
        // Both cut ends of a cut share one point: with the other one if it is placed,
        // else both on a new point.
        const FreeEnd *free = findFreeEnd(model->harness(), ref.refId);
        const FreeEnd *pair = free && free->kind == FreeEndKind::Cut ? findFreeEnd(model->harness(), free->pairedCutId)
                                                                     : nullptr;
        if (pair && pair->kind != FreeEndKind::Cut)
            pair = nullptr;
        if (pair) {
            const auto &nodes = model->harness().layoutNodes;
            const auto holder = std::find_if(nodes.begin(), nodes.end(), [&](const LayoutNode &n) {
                return n.refId == pair->id
                       || std::find(n.sharedRefIds.begin(), n.sharedRefIds.end(), pair->id) != n.sharedRefIds.end();
            });
            if (holder != nodes.end()) {
                LayoutNode joined = *holder;
                joined.sharedRefIds.push_back(ref.refId);
                s.layoutNodes.insert(joined.id);
                stack->push(new UpdateEntityCommand<LayoutNode>(model, joined, tr("Place in layout")));
                continue;
            }
        }
        LayoutNode node{newId(), ref.nodeType, ref.refId, nextPlacePosition(), {}};
        if (pair) {
            node.sharedRefIds = {pair->id};
            placedWithPair.insert(pair->id);
        }
        s.layoutNodes.insert(node.id);
        stack->push(new AddEntityCommand<LayoutNode>(model, std::move(node), {}, tr("Place in layout")));
    }
    stack->endMacro();
    m_selection->setSelection(s);
}

void LayoutView::addNote()
{
    addNoteAt(nextPlacePosition());
}

void LayoutView::addNoteAt(const QPointF &scenePos)
{
    const QPointF position = snapToCanvasGrid(scenePos);
    editText(QRectF(position, QSizeF(NoteItem::kWidth, 18)), {}, [this, position](const QString &value, Nav) {
        const QString text = value.trimmed();
        if (text.isEmpty())
            return; // nothing typed: no note
        Note note{newId(), NoteCanvas::Layout, text, position, {}};
        const QString id = note.id;
        m_document->undoStack()->push(
            new AddEntityCommand<Note>(m_document->model(), std::move(note), {}, tr("Add note")));
        Selection s;
        s.notes.insert(id);
        m_selection->setSelection(s);
    });
}

void LayoutView::setNoteFlag(const QString &noteId, bool flag)
{
    const Note *note = m_document->model()->find<Note>(noteId);
    if (!note || note->flag == flag)
        return;
    Note updated = *note;
    updated.flag = flag;
    m_document->undoStack()->push(new UpdateEntityCommand<Note>(m_document->model(), updated,
                                                                flag ? tr("Flag note") : tr("Unflag note")));
}

void LayoutView::editNote(const QString &noteId)
{
    NoteItem *item = m_scene->noteItem(noteId);
    if (!item)
        return;
    const QRectF rect(item->pos(), QSizeF(NoteItem::kWidth, 18));
    editText(rect, item->note().text, [this, noteId](const QString &value, Nav) {
        if (auto command = setNoteText(m_document->model(), noteId, value)) // empty text deletes
            m_document->undoStack()->push(command.release());
    });
}

void LayoutView::straightenSegment(const QString &segmentId)
{
    HarnessModel *model = m_document->model();
    const LayoutSegment *current = model->find<LayoutSegment>(segmentId);
    if (!current || (!current->bend && current->via.empty()))
        return;
    LayoutSegment updated = *current;
    updated.bend.reset();
    updated.via.clear();
    pushSegment(updated, tr("Straighten segment"));
}

void LayoutView::deleteSelection()
{
    const Selection &s = m_selection->selection();
    if (s.layoutNodes.isEmpty() && s.layoutSegments.isEmpty() && s.notes.isEmpty() && s.accessories.isEmpty())
        return;
    m_document->undoStack()->push(
        removeLayoutItems(m_document->model(), s.layoutNodes, s.layoutSegments, s.notes, s.accessories).release());
}

LayoutAccessoryItem *LayoutView::accessoryAt(const QPoint &viewPos) const
{
    for (QGraphicsItem *item : items(viewPos)) {
        if (item->type() == LayoutAccessoryItemType)
            return static_cast<LayoutAccessoryItem *>(item);
    }
    return nullptr;
}

QString LayoutView::addAccessoryAt(const QString &segmentId, const QPointF &scenePos, AccessoryKind kind)
{
    HarnessModel *model = m_document->model();
    const LayoutSegment *segment = model->find<LayoutSegment>(segmentId);
    LayoutSegmentItem *item = m_scene->segmentItem(segmentId);
    if (!segment || !item)
        return {};
    return addAccessory(segmentId,
                        segment->lengthMm > 0 ? std::round(item->parameterNear(scenePos) * segment->lengthMm * 10) / 10
                                              : 0,
                        kind);
}

QString LayoutView::addAccessory(const QString &segmentId, double offsetMm, AccessoryKind kind)
{
    HarnessModel *model = m_document->model();
    if (!model->find<LayoutSegment>(segmentId))
        return {};
    LayoutAccessory accessory;
    accessory.id = newId();
    accessory.kind = kind;
    accessory.segmentId = segmentId;
    accessory.offsetMm = offsetMm;
    // The same label stock or tie as the last one, so a run of them needs no retyping.
    const auto &existing = model->harness().accessories;
    for (auto it = existing.rbegin(); it != existing.rend(); ++it) {
        if (it->kind == kind) {
            accessory.partNumber = it->partNumber;
            break;
        }
    }
    const QString id = accessory.id;
    m_document->undoStack()->push(new AddEntityCommand<LayoutAccessory>(
        model, std::move(accessory), {}, kind == AccessoryKind::Label ? tr("Add label") : tr("Add tie")));
    Selection selection;
    selection.accessories.insert(id);
    m_selection->setSelection(selection);
    if (kind == AccessoryKind::Label)
        editAccessoryText(id);
    return id;
}

QString LayoutView::addTieAtNode(const QString &nodeId)
{
    const Harness &h = m_document->model()->harness();
    const auto usage = calc::wiresBySegment(h, calc::LayoutGraph(h));
    const LayoutSegment *best = nullptr;
    for (const LayoutSegment &s : h.layoutSegments) {
        if ((s.nodeA == nodeId || s.nodeB == nodeId)
            && (!best || usage.value(s.id).size() > usage.value(best->id).size()))
            best = &s;
    }
    if (!best)
        return {};
    return addAccessory(best->id, best->nodeA == nodeId ? 0 : best->lengthMm, AccessoryKind::Tie);
}

void LayoutView::editAccessoryText(const QString &accessoryId)
{
    LayoutAccessoryItem *item = m_scene->accessoryItem(accessoryId);
    const LayoutAccessory *accessory = m_document->model()->find<LayoutAccessory>(accessoryId);
    if (!item || !accessory || accessory->kind != AccessoryKind::Label)
        return;
    QRectF rect = item->mapRectToScene(item->tagRect());
    rect.setWidth(std::max(rect.width(), 120.0));
    editText(rect, accessory->text, [this, accessoryId](const QString &text, Nav) {
        HarnessModel *model = m_document->model();
        const LayoutAccessory *current = model->find<LayoutAccessory>(accessoryId);
        if (!current || current->text == text.trimmed())
            return;
        LayoutAccessory updated = *current;
        updated.text = text.trimmed();
        m_document->undoStack()->push(new UpdateEntityCommand<LayoutAccessory>(model, updated, tr("Edit label text")));
    });
}

void LayoutView::selectAll()
{
    for (QGraphicsItem *item : m_scene->items()) {
        if (item->flags() & QGraphicsItem::ItemIsSelectable)
            item->setSelected(true);
    }
}

void LayoutView::editSegmentLength(const QString &segmentId)
{
    LayoutSegmentItem *item = m_scene->segmentItem(segmentId);
    if (!item)
        return;
    const Units units = m_document->model()->harness().info.units;
    const LayoutSegment &segment = item->segment();
    const QString text = segment.lengthMm > 0 ? formatLength(segment.lengthMm, units, false) : QString();
    editText(QRectF(item->midpoint() - QPointF(46, 17), QSizeF(92, 18)), text,
             [this, segmentId, units](const QString &value, Nav) {
                 HarnessModel *model = m_document->model();
                 const LayoutSegment *current = model->find<LayoutSegment>(segmentId);
                 if (!current)
                     return;
                 if (value.trimmed().isEmpty() && current->lengthMm <= 0)
                     return;
                 const auto mm = parseLength(value, units);
                 if (!mm) {
                     emit statusMessage(notALengthText(value, units));
                     return;
                 }
                 // A length typed on a splice's stub off a loom puts the splice in the loom.
                 if (placeSpliceAlongLoom(segmentId, *mm))
                     return;
                 if (!spliceOfStub(model->harness(), segmentId).isEmpty())
                     emit statusMessage(tr("The splice stays on its own branch: it goes inside a loom only at a "
                                           "distance inside the loom most of its wires run through."));
                 LayoutSegment updated = *current;
                 // Keep the stored value if the shown (rounded) text was not changed.
                 if (value == formatLength(current->lengthMm, units, false))
                     return;
                 updated.lengthMm = *mm;
                 m_document->undoStack()->push(
                     new UpdateEntityCommand<LayoutSegment>(model, updated, tr("Set segment length")));
             });
}

bool LayoutView::placeSpliceAlongLoom(const QString &stubId, double distanceMm)
{
    HarnessModel *model = m_document->model();
    const auto position = loomPositionForStub(model->harness(), stubId, distanceMm);
    const LayoutSegment *stub = model->find<LayoutSegment>(stubId);
    if (!position || !stub)
        return false;
    const QString spliceNodeId = spliceOfStub(model->harness(), stubId);
    if (!position->atNodeId.isEmpty())
        return placeSpliceOnPoint(spliceNodeId, position->atNodeId);
    const LayoutSegment *loom = model->find<LayoutSegment>(position->segmentId);
    LayoutSegmentItem *loomItem = m_scene->segmentItem(position->segmentId);
    if (!loom || !loomItem)
        return false;
    // The drawing is not to scale: keep the splice clear of the loom's ends.
    const double fromA = position->fromNodeA ? position->offsetMm / loom->lengthMm
                                             : 1 - position->offsetMm / loom->lengthMm;
    // One measured on the photo is.
    const double clear = calc::followsPhoto(model->harness(), *loom) ? 0.0 : 0.2;
    const SegmentSplit split = splitAt(loomItem->endA(), loomItem->endB(), *loom, std::clamp(fromA, clear, 1 - clear));
    const QString loomId = loom->id;
    const bool fromNodeA = position->fromNodeA;
    const double offsetMm = position->offsetMm;
    QUndoStack *stack = m_document->undoStack();
    stack->beginMacro(tr("Place splice in loom"));
    LayoutNode moved = *model->find<LayoutNode>(spliceNodeId);
    moved.position = split.point;
    stack->push(new UpdateEntityCommand<LayoutNode>(model, moved, {}));
    stack->push(removeLayoutItems(model, {}, {stubId}, {}).release());
    QString newSegmentId;
    stack->push(splitSegmentAt(model, loomId, spliceNodeId, split.fraction, split.bendA, split.bendB, &newSegmentId)
                    .release());
    if (auto distance = setDistanceAlongRun(model, spliceNodeId, fromNodeA ? loomId : newSegmentId, offsetMm))
        stack->push(distance.release());
    stack->endMacro();
    return true;
}

bool LayoutView::placeSpliceOnPoint(const QString &spliceNodeId, const QString &pointId,
                                    std::unique_ptr<QUndoCommand> *before)
{
    HarnessModel *model = m_document->model();
    const Harness &h = model->harness();
    const LayoutNode *spliceNode = model->find<LayoutNode>(spliceNodeId);
    const LayoutNode *point = model->find<LayoutNode>(pointId);
    if (!spliceNode || !point || spliceNodeId == pointId || !isLoomPoint(h, *spliceNode))
        return false;
    const bool ontoSplice = isLoomPoint(h, *point);
    if (!ontoSplice && point->type != LayoutNodeType::Branch)
        return false;
    const auto legs = std::count_if(h.layoutSegments.begin(), h.layoutSegments.end(), [&](const LayoutSegment &s) {
        return s.nodeA == spliceNodeId || s.nodeB == spliceNodeId;
    });
    const QString stubId = stubOfSplice(h, spliceNodeId);
    if (legs > 1 || (legs == 1 && stubId.isEmpty()))
        return false;

    QUndoStack *stack = m_document->undoStack();
    stack->beginMacro(tr("Place splice in loom"));
    if (before && *before)
        stack->push(before->release());
    if (ontoSplice) {
        // Side by side with the splices already at that point: this splice's own point and
        // stub go away, and the point holds its splice too.
        LayoutNode joined = *model->find<LayoutNode>(pointId);
        const LayoutNode leaving = *model->find<LayoutNode>(spliceNodeId);
        joined.sharedRefIds.push_back(leaving.refId);
        joined.sharedRefIds.insert(joined.sharedRefIds.end(), leaving.sharedRefIds.begin(),
                                      leaving.sharedRefIds.end());
        stack->push(removeLayoutItems(model, {spliceNodeId}, {}, {}).release());
        stack->push(new UpdateEntityCommand<LayoutNode>(model, joined, {}));
    } else {
        // In place of the bend or fork: the stub goes (unless it runs to this very point,
        // when joining removes it), the splice moves there and takes the point's segments.
        const LayoutSegment *stub = model->find<LayoutSegment>(stubId);
        if (stub && stub->nodeA != pointId && stub->nodeB != pointId)
            stack->push(removeLayoutItems(model, {}, {stubId}, {}).release());
        LayoutNode moved = *model->find<LayoutNode>(spliceNodeId);
        moved.position = model->find<LayoutNode>(pointId)->position;
        stack->push(new UpdateEntityCommand<LayoutNode>(model, moved, {}));
        if (auto join = mergeBranchInto(model, pointId, spliceNodeId))
            stack->push(join.release());
    }
    stack->endMacro();
    return true;
}

bool LayoutView::joinCutEnds(const QString &cutNodeId, const QString &pointId, std::unique_ptr<QUndoCommand> *before)
{
    HarnessModel *model = m_document->model();
    const Harness &h = model->harness();
    auto holdsCut = [&](const LayoutNode *n) {
        const FreeEnd *free = n ? findFreeEnd(h, n->refId) : nullptr;
        return free && free->kind == FreeEndKind::Cut;
    };
    const LayoutNode *leaving = model->find<LayoutNode>(cutNodeId);
    const LayoutNode *point = model->find<LayoutNode>(pointId);
    if (cutNodeId == pointId || !holdsCut(leaving) || !holdsCut(point)
        || std::any_of(h.layoutSegments.begin(), h.layoutSegments.end(), [&](const LayoutSegment &s) {
               return s.nodeA == cutNodeId || s.nodeB == cutNodeId;
           }))
        return false;
    LayoutNode joined = *point;
    joined.sharedRefIds.push_back(leaving->refId);
    joined.sharedRefIds.insert(joined.sharedRefIds.end(), leaving->sharedRefIds.begin(), leaving->sharedRefIds.end());
    QUndoStack *stack = m_document->undoStack();
    stack->beginMacro(tr("Join cut ends"));
    if (before && *before)
        stack->push(before->release());
    stack->push(removeLayoutItems(model, {cutNodeId}, {}, {}).release());
    stack->push(new UpdateEntityCommand<LayoutNode>(model, joined, {}));
    stack->endMacro();
    return true;
}

LayoutSegmentItem *LayoutView::bendHandleAt(const QPoint &viewPos) const
{
    const QPointF scenePos = mapToScene(viewPos);
    const qreal tolerance = 3.0 / std::max(transform().m11(), 1e-6);
    for (QGraphicsItem *item : m_scene->selectedItems()) {
        if (item->type() == LayoutSegmentItemType) {
            auto *segment = static_cast<LayoutSegmentItem *>(item);
            if (segment->isBendHandleAt(scenePos, tolerance))
                return segment;
        }
    }
    return nullptr;
}

void LayoutView::recordPressPositions()
{
    m_pressPositions.clear();
    m_notePressPositions.clear();
    for (QGraphicsItem *item : m_scene->selectedItems()) {
        if (item->type() == LayoutNodeItemType)
            m_pressPositions[static_cast<LayoutNodeItem *>(item)->id()] = item->pos();
        else if (item->type() == NoteItemType)
            m_notePressPositions[static_cast<NoteItem *>(item)->id()] = item->pos();
    }
}

void LayoutView::mousePressEvent(QMouseEvent *event)
{
    closeEditor();
    if (event->button() == Qt::LeftButton && m_tool == Tool::Route) {
        routeClick(event->pos());
        return;
    }
    if (event->button() == Qt::LeftButton && m_tool == Tool::Photo) {
        m_dragPhoto = photoHandleAt(event->pos());
        m_dragPhotoFrom = mapToScene(event->pos());
        return;
    }
    if (event->button() == Qt::LeftButton && m_tool == Tool::Reference) {
        if (!m_scene->isPhotoVisible()) {
            emit statusMessage(tr("Add a photo to the layout first (Place > Add Photo)."));
            return;
        }
        // Its id is set when it is added.
        m_dragReference = PhotoReference{{}, {}, mapToScene(event->pos()), mapToScene(event->pos()), 0.0, {}};
        m_dragReferenceEnd = ReferencePart::EndB;
        return;
    }
    if (event->button() == Qt::LeftButton && m_tool == Tool::Select) {
        if (const auto point = routePointAt(event->pos())) {
            m_dragRoutePoint = point;
            return;
        }
        if (const auto reference = referenceAt(event->pos());
            reference && reference->second != ReferencePart::Line && !nodeAt(event->pos())) {
            m_dragReference = *calc::photoReference(m_document->model()->harness(), reference->first);
            m_dragReferenceEnd = reference->second;
            return;
        }
        if (LayoutSegmentItem *segment = bendHandleAt(event->pos())) {
            m_bendSegment = segment->id();
            return;
        }
        if (LayoutAccessoryItem *accessory = accessoryAt(event->pos())) {
            CanvasView::mousePressEvent(event); // selects it
            m_dragAccessory = accessory->id();
            m_accessoryPress = event->pos();
            m_accessoryDrop.reset();
            return;
        }
    }
    if (event->button() == Qt::LeftButton) {
        LayoutNodeItem *node = m_tool == Tool::Segment ? nodeAt(event->pos()) : nodeLeadAt(event->pos());
        if (node) {
            m_segmentStart = node->id();
            m_preview = new QGraphicsLineItem(QLineF(node->pos(), node->pos()));
            m_preview->setPen(QPen(palette().color(QPalette::Highlight), 3, Qt::DashLine));
            m_preview->setZValue(10);
            m_scene->addItem(m_preview);
            return;
        }
    }
    CanvasView::mousePressEvent(event);
    if (event->button() == Qt::LeftButton)
        recordPressPositions();
}

void LayoutView::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_routeStart.isEmpty()) {
        const LayoutNodeItem *node = nodeAt(event->pos());
        if (!node)
            node = nodeNear(mapToScene(event->pos()), {}, 0, 8);
        previewRoute(node ? node->pos() : mapToScene(event->pos()));
        CanvasView::mouseMoveEvent(event);
        return;
    }
    if (m_dragPhoto) {
        m_scene->previewPhotoRect(draggedPhotoRect(mapToScene(event->pos())));
        return;
    }
    if (m_dragReference) {
        (m_dragReferenceEnd == ReferencePart::EndA ? m_dragReference->a : m_dragReference->b) = mapToScene(event->pos());
        m_scene->previewReference(m_dragReference);
        return;
    }
    if (m_dragRoutePoint) {
        const LayoutSegment *current = m_document->model()->find<LayoutSegment>(m_dragRoutePoint->first);
        if (current && m_dragRoutePoint->second < int(current->via.size())) {
            LayoutSegment preview = *current;
            preview.via[size_t(m_dragRoutePoint->second)] = mapToScene(event->pos());
            m_scene->previewSegment(preview);
        }
        return;
    }
    if (!m_dragAccessory.isEmpty()) {
        const LayoutAccessory *accessory = m_document->model()->find<LayoutAccessory>(m_dragAccessory);
        LayoutSegmentItem *segment = accessory ? m_scene->segmentItem(accessory->segmentId) : nullptr;
        if (segment && (m_accessoryDrop
                        || (event->pos() - m_accessoryPress).manhattanLength() >= QApplication::startDragDistance())) {
            m_accessoryDrop = segment->parameterNear(mapToScene(event->pos()));
            m_scene->previewAccessory(m_dragAccessory, *m_accessoryDrop);
        }
        return;
    }
    if (!m_bendSegment.isEmpty()) {
        if (const LayoutSegment *current = m_document->model()->find<LayoutSegment>(m_bendSegment)) {
            LayoutSegment preview = *current;
            preview.bend = bendFor(preview, mapToScene(event->pos()));
            m_scene->previewSegment(preview);
        }
        return;
    }
    if (m_preview) {
        QPointF end = mapToScene(event->pos());
        LayoutNodeItem *node = nodeAt(event->pos());
        if (!node)
            node = nodeNear(snapToCanvasGrid(end), {m_segmentStart});
        if (node)
            end = node->pos();
        m_preview->setLine(QLineF(m_preview->line().p1(), end));
        return;
    }
    if (event->buttons() == Qt::NoButton) {
        if (m_tool == Tool::Photo) {
            const auto handle = photoHandleAt(event->pos());
            viewport()->setCursor(!handle                         ? Qt::ArrowCursor
                                  : *handle < 0                   ? Qt::SizeAllCursor
                                  : *handle == 0 || *handle == 3 ? Qt::SizeFDiagCursor
                                                                  : Qt::SizeBDiagCursor);
            CanvasView::mouseMoveEvent(event);
            return;
        }
        setHoveredLead(nodeLeadAt(event->pos()));
        if (m_hoveredLead.isEmpty() && m_tool == Tool::Select) {
            const auto reference = referenceAt(event->pos());
            const bool handle = bendHandleAt(event->pos()) || routePointAt(event->pos())
                                || (reference && reference->second != ReferencePart::Line);
            viewport()->setCursor(handle ? Qt::SizeAllCursor : Qt::ArrowCursor);
        }
    }
    CanvasView::mouseMoveEvent(event);
}

void LayoutView::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_tool == Tool::Photo && event->button() == Qt::LeftButton) {
        if (!m_dragPhoto)
            return;
        const QPointF to = mapToScene(event->pos());
        const QRectF rect = draggedPhotoRect(to);
        const bool dragged = QLineF(m_dragPhotoFrom, to).length() * transform().m11() >= 3;
        m_dragPhoto.reset();
        m_scene->previewPhotoRect(std::nullopt);
        if (dragged) {
            if (auto command = placePhoto(m_document->model(), rect, event->modifiers() & Qt::ShiftModifier))
                m_document->undoStack()->push(command.release());
        }
        return;
    }
    if (m_dragReference && event->button() == Qt::LeftButton) {
        finishReference();
        return;
    }
    if (m_dragRoutePoint && event->button() == Qt::LeftButton) {
        const auto [id, index] = *std::exchange(m_dragRoutePoint, std::nullopt);
        const LayoutSegment *current = m_document->model()->find<LayoutSegment>(id);
        if (!current || index >= int(current->via.size()))
            return;
        LayoutSegment updated = *current;
        updated.via[size_t(index)] = mapToScene(event->pos());
        // A click on it, not a drag.
        if (QLineF(updated.via[size_t(index)], current->via[size_t(index)]).length() * transform().m11() < 3)
            m_scene->previewSegment(*current);
        else
            pushSegment(updated, tr("Move route point"));
        return;
    }
    if (!m_dragAccessory.isEmpty() && event->button() == Qt::LeftButton) {
        const QString id = std::exchange(m_dragAccessory, QString());
        CanvasView::mouseReleaseEvent(event);
        HarnessModel *model = m_document->model();
        const LayoutAccessory *current = model->find<LayoutAccessory>(id);
        const LayoutSegment *segment = current ? model->find<LayoutSegment>(current->segmentId) : nullptr;
        if (!m_accessoryDrop || !segment)
            return;
        LayoutAccessory updated = *current;
        // Along the entered length; a segment without a length has no distance to keep.
        updated.offsetMm = segment->lengthMm > 0 ? std::round(*m_accessoryDrop * segment->lengthMm * 10) / 10 : 0;
        if (updated != *current)
            m_document->undoStack()->push(new UpdateEntityCommand<LayoutAccessory>(
                model, updated, updated.kind == AccessoryKind::Label ? tr("Move label") : tr("Move tie")));
        else
            m_scene->previewAccessory(id, LayoutScene::accessoryParameter(*current, *segment));
        return;
    }
    if (!m_bendSegment.isEmpty() && event->button() == Qt::LeftButton) {
        const QString id = std::exchange(m_bendSegment, QString());
        HarnessModel *model = m_document->model();
        if (const LayoutSegment *current = model->find<LayoutSegment>(id)) {
            LayoutSegment updated = *current;
            updated.bend = bendFor(updated, mapToScene(event->pos()));
            if (updated.bend != current->bend)
                pushSegment(updated, updated.bend ? tr("Bend segment") : tr("Straighten segment"));
            else
                m_scene->previewSegment(*current);
        }
        return;
    }
    if (m_preview && event->button() == Qt::LeftButton) {
        finishSegment(event->pos());
        return;
    }
    CanvasView::mouseReleaseEvent(event);
    if (event->button() == Qt::LeftButton)
        commitMoves();
}

void LayoutView::finishSegment(const QPoint &viewPos)
{
    const QString from = m_segmentStart;
    const QPointF scenePos = mapToScene(viewPos);
    const QPointF startPos = m_preview->line().p1();
    cancelSegment();
    HarnessModel *model = m_document->model();
    LayoutNodeItem *target = nodeAt(viewPos);
    if (!target) // dropped next to a point: join it rather than stack a new one on it
        target = nodeNear(snapToCanvasGrid(scenePos), {from});
    if (target && target->id() == from)
        return;
    if (!target && QLineF(startPos, scenePos).length() < 15)
        return; // a click, not a drag

    // Released over a bundle: a splice's lead puts the splice itself inside the bundle;
    // any other lead ends on a new point inside the bundle (a branch off it), not on a
    // point that only lies on top of it.
    const QString onSegment = target ? QString() : segmentAt(scenePos, {from});
    if (!onSegment.isEmpty() && placeSpliceInSegment(from, onSegment, scenePos))
        return;

    QUndoStack *stack = m_document->undoStack();
    auto macro = std::make_unique<QUndoCommand>(tr("Add segment"));
    QString to;
    if (target) {
        to = target->id();
    } else {
        LayoutNode branch{newId(), LayoutNodeType::Branch, {}, m_scene->snapped(scenePos), {}};
        to = branch.id;
        new AddEntityCommand<LayoutNode>(model, std::move(branch), {}, {}, macro.get());
    }
    LayoutSegment segment{newId(), from, to, 0.0, {}, {}, SleevingCoverage::Full, std::nullopt, {}};
    const QString segmentId = segment.id;
    new AddEntityCommand<LayoutSegment>(model, std::move(segment), {}, {}, macro.get());
    if (onSegment.isEmpty()) {
        stack->push(macro.release());
    } else {
        // Into the bundle first (the point goes onto its line), then the new segment.
        LayoutSegmentItem *loomItem = m_scene->segmentItem(onSegment);
        const SegmentSplit split = splitNear(loomItem->endA(), loomItem->endB(), loomItem->segment(), scenePos);
        stack->beginMacro(tr("Add segment"));
        LayoutNode branch{newId(), LayoutNodeType::Branch, {}, split.point, {}};
        const QString branchId = branch.id;
        stack->push(new AddEntityCommand<LayoutNode>(model, std::move(branch), {}, {}));
        stack->push(splitSegmentAt(model, onSegment, branchId, split.fraction, split.bendA, split.bendB).release());
        LayoutSegment drawn{segmentId, from, branchId, 0.0, {}, {}, SleevingCoverage::Full, std::nullopt, {}};
        stack->push(new AddEntityCommand<LayoutSegment>(model, std::move(drawn), {}, {}));
        stack->endMacro();
        macro.reset();
    }
    Selection s;
    s.layoutSegments.insert(segmentId);
    m_selection->setSelection(s);
    // Lengths are entered, not measured: ask for it right away.
    QTimer::singleShot(0, this, [this, segmentId] { editSegmentLength(segmentId); });
}

std::optional<QPointF> LayoutView::bendFor(const LayoutSegment &segment, const QPointF &scenePos) const
{
    LayoutSegmentItem *item = m_scene->segmentItem(segment.id);
    if (!item)
        return segment.bend;
    return bendThroughMidpoint(item->endA(), item->endB(), scenePos);
}

void LayoutView::cancelBend()
{
    const QString id = std::exchange(m_bendSegment, QString());
    if (const LayoutSegment *current = m_document->model()->find<LayoutSegment>(id))
        m_scene->previewSegment(*current);
}

void LayoutView::cancelSegment()
{
    delete m_preview;
    m_preview = nullptr;
    m_segmentStart.clear();
    cancelPhotoDrags();
}

void LayoutView::commitMoves()
{
    HarnessModel *model = m_document->model();
    auto macro = std::make_unique<QUndoCommand>(tr("Move"));
    QSet<QString> moved;
    for (const auto &[id, before] : m_pressPositions) {
        LayoutNodeItem *item = m_scene->nodeItem(id);
        const LayoutNode *node = model->find<LayoutNode>(id);
        if (!item || !node || item->pos() == before)
            continue;
        LayoutNode updated = *node;
        updated.position = item->pos();
        new UpdateEntityCommand<LayoutNode>(model, updated, {}, macro.get());
        moved.insert(id);
    }
    m_pressPositions.clear();
    for (const auto &[id, before] : m_notePressPositions) {
        NoteItem *item = m_scene->noteItem(id);
        const Note *note = model->find<Note>(id);
        if (!item || !note || item->pos() == before)
            continue;
        Note updated = *note;
        updated.position = item->pos();
        new UpdateEntityCommand<Note>(model, updated, {}, macro.get());
    }
    m_notePressPositions.clear();
    if (macro->childCount() == 0)
        return;
    const PhotoLengthKeeper lengths(m_document->undoStack(), model, macro->text());
    // A route goes along when both its ends are moved the same way.
    for (const LayoutSegment &s : model->harness().layoutSegments) {
        if (s.via.empty() || !moved.contains(s.nodeA) || !moved.contains(s.nodeB))
            continue;
        const QPointF delta = m_scene->nodeItem(s.nodeA)->pos() - model->find<LayoutNode>(s.nodeA)->position;
        const QPointF other = m_scene->nodeItem(s.nodeB)->pos() - model->find<LayoutNode>(s.nodeB)->position;
        if (QLineF(delta, other).length() > 0.5)
            continue;
        LayoutSegment updated = s;
        for (QPointF &p : updated.via)
            p += delta;
        new UpdateEntityCommand<LayoutSegment>(model, updated, {}, macro.get());
    }
    // A point dropped onto another joins it: the branch point of the two goes away. A
    // splice dropped onto a point in the loom goes there (placeSpliceOnPoint()).
    std::vector<std::pair<QString, QString>> joins; // branch id, into id
    if (moved.size() == 1) {
        const QString id = *moved.begin();
        if (LayoutNodeItem *other = nodeNear(m_scene->nodeItem(id)->pos(), moved, 0.4, 5)) {
            if (placeSpliceOnPoint(id, other->id(), &macro) || joinCutEnds(id, other->id(), &macro)
                || joinCutEnds(other->id(), id, &macro))
                return;
            if (model->find<LayoutNode>(id)->type == LayoutNodeType::Branch)
                joins.emplace_back(id, other->id());
            else if (other->node().type == LayoutNodeType::Branch)
                joins.emplace_back(other->id(), id);
        }
    }
    QUndoStack *stack = m_document->undoStack();
    if (joins.empty() && moved.size() == 1) {
        // A splice dropped onto a bundle goes inside it.
        const QString id = *moved.begin();
        const QPointF pos = m_scene->nodeItem(id)->pos();
        const QString segmentId = segmentAt(pos, {id, stubOfSplice(model->harness(), id)});
        if (!segmentId.isEmpty() && placeSpliceInSegment(id, segmentId, pos, &macro))
            return;
    }
    if (joins.empty()) {
        stack->push(macro.release());
        return;
    }
    stack->beginMacro(tr("Join points"));
    stack->push(macro.release());
    for (const auto &[branch, into] : joins) {
        if (auto join = mergeBranchInto(model, branch, into))
            stack->push(join.release());
    }
    stack->endMacro();
}

QString LayoutView::segmentAt(const QPointF &scenePos, const QSet<QString> &skip) const
{
    // The bundle's own shape (line plus caption) under the point.
    for (QGraphicsItem *under : m_scene->items(scenePos)) {
        if (under->type() != LayoutSegmentItemType)
            continue;
        const LayoutSegment &segment = static_cast<LayoutSegmentItem *>(under)->segment();
        if (!skip.contains(segment.id) && !skip.contains(segment.nodeA) && !skip.contains(segment.nodeB))
            return segment.id;
    }
    return {};
}

bool LayoutView::placeSpliceInSegment(const QString &spliceNodeId, const QString &segmentId,
                                      const QPointF &scenePos, std::unique_ptr<QUndoCommand> *before)
{
    HarnessModel *model = m_document->model();
    const Harness &h = model->harness();
    const LayoutNode *node = model->find<LayoutNode>(spliceNodeId);
    const LayoutSegment *target = model->find<LayoutSegment>(segmentId);
    LayoutSegmentItem *segmentItem = m_scene->segmentItem(segmentId);
    if (!node || !target || !segmentItem || !isLoomPoint(h, *node)
        || target->nodeA == spliceNodeId || target->nodeB == spliceNodeId)
        return false;
    const QString stubId = stubOfSplice(h, spliceNodeId);
    const bool hasSegments = std::any_of(h.layoutSegments.begin(), h.layoutSegments.end(), [&](const LayoutSegment &s) {
        return s.nodeA == spliceNodeId || s.nodeB == spliceNodeId;
    });
    if (hasSegments && stubId.isEmpty())
        return false; // already inside a run, or a branch of its own

    const SegmentSplit split = splitNear(segmentItem->endA(), segmentItem->endB(), *target, scenePos);
    // The stub's length is a distance along the bundle only when the bundle starts where the
    // stub did; otherwise the distance is asked for.
    const LayoutSegment *stub = model->find<LayoutSegment>(stubId);
    const QString far = !stub ? QString() : stub->nodeA == spliceNodeId ? stub->nodeB : stub->nodeA;
    const bool fromNodeA = far == target->nodeA;
    const double stubLengthMm = stub && (fromNodeA || far == target->nodeB) ? stub->lengthMm : 0;
    QUndoStack *stack = m_document->undoStack();
    stack->beginMacro(tr("Place splice in bundle"));
    if (before && *before)
        stack->push(before->release());
    LayoutNode updated = *model->find<LayoutNode>(spliceNodeId);
    updated.position = split.point; // onto the line itself
    stack->push(new UpdateEntityCommand<LayoutNode>(model, updated, {}));
    if (!stubId.isEmpty())
        stack->push(removeLayoutItems(model, {}, {stubId}, {}).release());
    QString newSegmentId;
    stack->push(splitSegmentAt(model, segmentId, spliceNodeId, split.fraction, split.bendA, split.bendB, &newSegmentId)
                    .release());
    bool placed = false;
    if (stubLengthMm > 0) {
        const QString fromId = fromNodeA ? segmentId : newSegmentId;
        if (auto distance = setDistanceAlongRun(model, spliceNodeId, fromId, stubLengthMm))
            stack->push(distance.release());
        placed = model->find<LayoutSegment>(fromId)->lengthMm == stubLengthMm;
    }
    stack->endMacro();
    if (!placed)
        QTimer::singleShot(0, this, [this, spliceNodeId] { editPositionAlongRun(spliceNodeId); });
    return true;
}

void LayoutView::editPositionAlongRun(const QString &nodeId)
{
    HarnessModel *model = m_document->model();
    const LayoutNode *node = model->find<LayoutNode>(nodeId);
    if (!node || !isLoomPoint(model->harness(), *node))
        return;
    std::vector<const LayoutSegment *> run;
    for (const LayoutSegment &s : model->harness().layoutSegments) {
        if (s.nodeA == nodeId || s.nodeB == nodeId)
            run.push_back(&s);
    }
    if (run.size() != 2)
        return;
    // Measure from a connector end when there is one (e.g. "2 in from the ECU").
    const auto farOf = [&](const LayoutSegment *s) {
        return model->find<LayoutNode>(s->nodeA == nodeId ? s->nodeB : s->nodeA);
    };
    if (farOf(run[0])->type != LayoutNodeType::Connector && farOf(run[1])->type == LayoutNodeType::Connector)
        std::swap(run[0], run[1]);
    const LayoutSegment &from = *run[0];
    LayoutSegmentItem *fromItem = m_scene->segmentItem(from.id);
    LayoutNodeItem *farItem = m_scene->nodeItem(from.nodeA == nodeId ? from.nodeB : from.nodeA);
    LayoutNodeItem *spliceItem = m_scene->nodeItem(nodeId);
    if (!fromItem || !farItem || !spliceItem)
        return;
    const QString farLabel = farItem->label().isEmpty() ? tr("the branch point") : farItem->label();
    emit statusMessage(tr("Distance from %1 to %2 (the bundle keeps its total length).")
                           .arg(farLabel, spliceItem->label()));
    const Units units = model->harness().info.units;
    const QString segmentId = from.id;
    const QString text = from.lengthMm > 0 ? formatLength(from.lengthMm, units, false) : QString();
    editText(QRectF(fromItem->midpoint() - QPointF(46, 17), QSizeF(92, 18)), text,
             [this, nodeId, segmentId, units, text](const QString &value, Nav) {
                 if (value.trimmed().isEmpty() || value == text)
                     return;
                 const auto mm = parseLength(value, units);
                 if (!mm) {
                     emit statusMessage(notALengthText(value, units));
                     return;
                 }
                 if (auto command = setDistanceAlongRun(m_document->model(), nodeId, segmentId, *mm))
                     m_document->undoStack()->push(command.release());
                 else
                     emit statusMessage(tr("It must sit inside the bundle: enter a distance shorter than its total length."));
             });
}

bool LayoutView::nudgeSelection(const QPointF &delta)
{
    recordPressPositions();
    if (m_pressPositions.empty() && m_notePressPositions.empty())
        return false;
    for (const auto &[id, pos] : m_pressPositions)
        m_scene->nodeItem(id)->setPos(pos + delta);
    for (const auto &[id, pos] : m_notePressPositions)
        m_scene->noteItem(id)->setPos(pos + delta);
    commitMoves();
    return true;
}

void LayoutView::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && m_tool == Tool::Route) {
        finishRouteAtLastPoint(); // its first click added the point
        return;
    }
    if (event->button() == Qt::LeftButton) {
        for (QGraphicsItem *item : items(event->pos())) {
            if (item->type() == NoteItemType) {
                editNote(static_cast<NoteItem *>(item)->id());
                return;
            }
            if (item->type() == LayoutAccessoryItemType) {
                editAccessoryText(static_cast<LayoutAccessoryItem *>(item)->id());
                return;
            }
            if (item->type() == LayoutSegmentItemType) {
                editSegmentLength(static_cast<LayoutSegmentItem *>(item)->id());
                return;
            }
            if (item->type() == LayoutNodeItemType) {
                const auto *node = static_cast<LayoutNodeItem *>(item);
                if (isLoomPoint(m_document->model()->harness(), node->node()) && node->legCount() == 2) {
                    editPositionAlongRun(node->id());
                    return;
                }
                break;
            }
        }
        if (const auto reference = referenceAt(event->pos()); reference && !nodeAt(event->pos())) {
            editReferenceLength(reference->first);
            return;
        }
    }
    CanvasView::mouseDoubleClickEvent(event);
}

void LayoutView::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        if (!m_bendSegment.isEmpty())
            cancelBend();
        else if (m_preview || !m_routeStart.isEmpty() || m_dragReference || m_dragRoutePoint || m_dragPhoto)
            cancelSegment();
        else
            m_scene->clearSelection();
        return;
    }
    if (!m_routeStart.isEmpty()) {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            finishRouteAtLastPoint();
            return;
        }
        if (event->key() == Qt::Key_Backspace) {
            if (!m_routePoints.empty())
                m_routePoints.pop_back();
            previewRoute(mapToScene(viewport()->mapFromGlobal(QCursor::pos())));
            return;
        }
    }
    CanvasView::keyPressEvent(event);
}

void LayoutView::contextMenuEvent(QContextMenuEvent *event)
{
    if (!m_routeStart.isEmpty()) { // a right-click ends the route where it is
        finishRouteAtLastPoint();
        return;
    }
    for (QGraphicsItem *item : items(event->pos())) {
        QMenu menu(this);
        if (item->type() == NoteItemType) {
            const QString id = static_cast<NoteItem *>(item)->id();
            menu.addAction(tr("Edit Note"), this, [this, id] { editNote(id); });
            if (const Note *note = m_document->model()->find<Note>(id); note && !note->frameSize) {
                QAction *flag = menu.addAction(tr("&Flag Note"));
                flag->setCheckable(true);
                flag->setChecked(note->flag);
                flag->setToolTip(tr("Show the note as a numbered symbol where it is placed, with its text in the "
                                    "printed Notes box"));
                connect(flag, &QAction::toggled, this, [this, id](bool on) { setNoteFlag(id, on); });
            }
        } else if (item->type() == LayoutAccessoryItemType) {
            const auto *accessory = static_cast<LayoutAccessoryItem *>(item);
            const QString id = accessory->id();
            if (accessory->accessory().kind == AccessoryKind::Label)
                menu.addAction(tr("Edit Label Text"), this, [this, id] { editAccessoryText(id); });
            menu.addAction(tr("Delete"), this, [this, id] {
                m_document->undoStack()->push(removeLayoutItems(m_document->model(), {}, {}, {}, {id}).release());
            });
        } else if (item->type() == LayoutSegmentItemType) {
            const auto *segment = static_cast<LayoutSegmentItem *>(item);
            const QString id = segment->id();
            const QPointF scenePos = mapToScene(event->pos());
            menu.addAction(tr("Edit Length"), this, [this, id] { editSegmentLength(id); });
            menu.addAction(tr("Add Label Here"), this,
                           [this, id, scenePos] { addAccessoryAt(id, scenePos, AccessoryKind::Label); });
            menu.addAction(tr("Add Zip Tie Here"), this,
                           [this, id, scenePos] { addAccessoryAt(id, scenePos, AccessoryKind::Tie); });
            // The end nearer to the click, unless nothing else is there.
            const LayoutSegment &drawn = segment->segment();
            const bool nearA = QLineF(scenePos, segment->endA()).length() < QLineF(scenePos, segment->endB()).length();
            const QString endId = nearA ? drawn.nodeA : drawn.nodeB;
            if (const LayoutNodeItem *end = m_scene->nodeItem(endId)) {
                QAction *detach = menu.addAction(tr("Detach This End"), this, [this, id, endId] { detachFrom(endId, {id}); });
                detach->setEnabled(end->legCount() > 1 || end->node().type != LayoutNodeType::Branch);
            }
            QAction *straighten = menu.addAction(tr("Straighten Segment"), this, [this, id] { straightenSegment(id); });
            straighten->setEnabled(segment->segment().bend || !segment->segment().via.empty());
            if (m_scene->isPhotoVisible() || !segment->segment().via.empty()) {
                const int point = segment->routePointAt(scenePos, 3.0 / std::max(transform().m11(), 1e-6));
                if (point >= 0)
                    menu.addAction(tr("Remove Route Point"), this, [this, id, point] { removeRoutePoint(id, point); });
                else
                    menu.addAction(tr("Add Route Point Here"), this, [this, id, scenePos] { addRoutePoint(id, scenePos); });
            }
        } else if (item->type() == LayoutNodeItemType) {
            const auto *node = static_cast<LayoutNodeItem *>(item);
            const QString id = node->id();
            const bool alongRun = isLoomPoint(m_document->model()->harness(), node->node()) && node->legCount() == 2;
            if (alongRun)
                menu.addAction(tr("Position Along Bundle..."), this, [this, id] { editPositionAlongRun(id); });
            if (node->legCount() > 0)
                menu.addAction(node->node().type == LayoutNodeType::Branch ? tr("Add Zip Tie at Branch")
                                                                          : tr("Add Zip Tie Here"),
                               this, [this, id] { addTieAtNode(id); });
            if (node->legCount() > 1)
                menu.addAction(tr("Separate Segments"), this, [this, id] { detachFrom(id); });
            if (joinSegmentsAt(m_document->model(), id))
                menu.addAction(tr("Remove Point, Join Segments"), this, [this, id] { joinAt(id); });
            if (menu.isEmpty())
                break;
        } else {
            continue;
        }
        addSheetActions(menu);
        menu.exec(event->globalPos());
        return;
    }
    if (const auto reference = referenceAt(event->pos()); reference && isBlankAt(event->pos())) {
        QMenu menu(this);
        const QString id = reference->first;
        // Once the menu has closed, as for a note below.
        menu.addAction(tr("Edit Reference Length"), this,
                       [this, id] { QTimer::singleShot(0, this, [this, id] { editReferenceLength(id); }); });
        menu.addAction(tr("Delete Reference"), this, [this, id] { deleteReference(id); });
        menu.exec(event->globalPos());
        return;
    }
    if (isBlankAt(event->pos())) {
        QMenu menu(this);
        const QPointF notePos = mapToScene(event->pos());
        // Once the menu has closed: focus going back to the view as it closes would close the
        // note's editor.
        menu.addAction(tr("Add Note"), this,
                       [this, notePos] { QTimer::singleShot(0, this, [this, notePos] { addNoteAt(notePos); }); });
        addSheetActions(menu);
        menu.exec(event->globalPos());
        return;
    }
    CanvasView::contextMenuEvent(event);
}

void LayoutView::clearSharedSelection()
{
    m_selection->setSelection({});
}

// ---- Photo ----

QRectF LayoutView::backgroundBounds() const
{
    return m_scene->photoRect();
}

bool LayoutView::setPhoto(const QString &path, QString *error)
{
    const auto jpeg = importPhoto(path, error);
    if (!jpeg)
        return false;
    HarnessModel *model = m_document->model();
    // As large as the layout already drawn, so there is room for it on the photo.
    QRectF drawn;
    for (const LayoutNode &n : model->harness().layoutNodes)
        drawn |= QRectF(n.position, QSizeF(1, 1));
    const double longerSide = std::clamp(std::max(drawn.width(), drawn.height()), kPhotoSize, kMaxPhotoSize / 2);
    auto photo = makeLayoutPhoto(*jpeg, drawn.isEmpty() ? mapToScene(viewport()->rect().center()) : drawn.center(),
                                 longerSide);
    if (!photo) {
        if (error)
            *error = tr("The photo cannot be shown.");
        return false;
    }
    if (const auto &old = model->harness().photo) {
        const qreal was = old->size.width() / old->size.height();
        const qreal is = photo->size.width() / photo->size.height();
        if (std::abs(was - is) < 0.01 * was) {
            LayoutPhoto updated = *old;
            updated.jpeg = photo->jpeg;
            photo = updated;
        } else {
            // Another picture: what was measured on the old one means nothing on it.
            m_document->undoStack()->beginMacro(tr("Replace photo"));
            m_document->undoStack()->push(tbh::app::removePhoto(model).release());
            m_document->undoStack()->push(new SetPhotoCommand(model, photo, {}));
            m_document->undoStack()->endMacro();
            zoomToFit();
            return true;
        }
    }
    m_document->undoStack()->push(new SetPhotoCommand(model, photo, tr("Add photo")));
    zoomToFit();
    return true;
}

std::optional<int> LayoutView::photoHandleAt(const QPoint &viewPos) const
{
    const QRectF rect = m_scene->photoRect();
    if (rect.isEmpty())
        return std::nullopt;
    const QPointF p = mapToScene(viewPos);
    const qreal tolerance = 12 / std::max(transform().m11(), 1e-6);
    const QPointF corners[] = {rect.topLeft(), rect.topRight(), rect.bottomLeft(), rect.bottomRight()};
    for (int i = 0; i < 4; ++i) {
        if (QLineF(p, corners[i]).length() <= tolerance)
            return i;
    }
    return rect.contains(p) ? std::optional(-1) : std::nullopt;
}

QRectF LayoutView::draggedPhotoRect(const QPointF &scenePos) const
{
    const LayoutPhoto &photo = *m_document->model()->harness().photo;
    const QRectF rect(photo.position, photo.size);
    const QPointF delta = scenePos - m_dragPhotoFrom;
    if (*m_dragPhoto < 0) {
        QRectF moved = rect.translated(delta);
        // Its middle stays on the canvas.
        const QRectF canvas = m_scene->sceneRect();
        moved.moveCenter({std::clamp(moved.center().x(), canvas.left(), canvas.right()),
                          std::clamp(moved.center().y(), canvas.top(), canvas.bottom())});
        return moved;
    }
    // The opposite corner stays; the size follows the pointer along the diagonal.
    const bool left = *m_dragPhoto % 2 == 0;
    const bool top = *m_dragPhoto < 2;
    const QPointF fixed(left ? rect.right() : rect.left(), top ? rect.bottom() : rect.top());
    const QPointF diagonal = 2 * (rect.center() - fixed);
    const double longer = std::max(rect.width(), rect.height());
    const double factor = std::clamp(1 + QPointF::dotProduct(delta, diagonal) / QPointF::dotProduct(diagonal, diagonal),
                                     std::min(1.0, kMinPhotoSize / longer), std::max(1.0, kMaxPhotoSize / longer));
    return QRectF(fixed, fixed + factor * diagonal).normalized();
}

void LayoutView::detachFrom(const QString &nodeId, const QSet<QString> &segmentIds)
{
    HarnessModel *model = m_document->model();
    QSet<QString> ids = segmentIds;
    if (ids.isEmpty()) {
        for (const LayoutSegment &s : model->harness().layoutSegments) {
            if (s.nodeA == nodeId || s.nodeB == nodeId)
                ids.insert(s.id);
        }
    }
    Selection selection;
    auto command = detachSegments(model, nodeId, ids, &selection.layoutNodes);
    if (!command)
        return;
    {
        const PhotoLengthKeeper lengths(m_document->undoStack(), model, command->text());
        m_document->undoStack()->push(command.release());
    }
    m_selection->setSelection(selection);
    emit statusMessage(tr("Drag an end onto another point to join it there."));
}

void LayoutView::joinAt(const QString &nodeId)
{
    HarnessModel *model = m_document->model();
    if (auto command = joinSegmentsAt(model, nodeId)) {
        const PhotoLengthKeeper lengths(m_document->undoStack(), model, command->text());
        m_document->undoStack()->push(command.release());
    }
}

void LayoutView::removePhoto()
{
    cancelSegment();
    if (auto command = tbh::app::removePhoto(m_document->model()))
        m_document->undoStack()->push(command.release());
}

std::optional<std::pair<QString, LayoutView::ReferencePart>> LayoutView::referenceAt(const QPoint &viewPos) const
{
    if (!m_scene->isPhotoVisible())
        return std::nullopt;
    const QPointF p = mapToScene(viewPos);
    const qreal tolerance = 8 / std::max(transform().m11(), 1e-6);
    const auto &references = m_document->model()->harness().photo->references;
    for (const PhotoReference &r : references) {
        if (QLineF(p, r.a).length() <= tolerance)
            return std::pair(r.id, ReferencePart::EndA);
        if (QLineF(p, r.b).length() <= tolerance)
            return std::pair(r.id, ReferencePart::EndB);
    }
    for (const PhotoReference &r : references) {
        const double at = calc::fractionNear(r.a, r.b, {}, p);
        if (QLineF(p, r.a + at * (r.b - r.a)).length() <= tolerance)
            return std::pair(r.id, ReferencePart::Line);
    }
    return std::nullopt;
}

std::optional<std::pair<QString, int>> LayoutView::routePointAt(const QPoint &viewPos) const
{
    const QPointF p = mapToScene(viewPos);
    const qreal tolerance = 3.0 / std::max(transform().m11(), 1e-6);
    for (const QString &id : m_selection->selection().layoutSegments) {
        if (const LayoutSegmentItem *item = m_scene->segmentItem(id)) {
            if (const int index = item->routePointAt(p, tolerance); index >= 0)
                return std::pair(id, index);
        }
    }
    return std::nullopt;
}

void LayoutView::finishReference()
{
    const PhotoReference drawn = *std::exchange(m_dragReference, std::nullopt);
    HarnessModel *model = m_document->model();
    if (!model->harness().photo)
        return;
    if (!drawn.id.isEmpty()) { // an end was dragged
        LayoutPhoto photo = *model->harness().photo;
        for (PhotoReference &r : photo.references) {
            if (r.id == drawn.id)
                r = drawn;
        }
        m_scene->previewReference(std::nullopt);
        if (photo != *model->harness().photo) {
            const PhotoLengthKeeper lengths(m_document->undoStack(), model, tr("Move reference"));
            m_document->undoStack()->push(new SetPhotoCommand(model, photo, tr("Move reference")));
        }
        return;
    }
    if (QLineF(drawn.a, drawn.b).length() * transform().m11() < 10) {
        m_scene->previewReference(std::nullopt);
        return; // a click, not a drag
    }
    const Units units = model->harness().info.units;
    emit statusMessage(tr("Type the real length of the line you drew and press Enter."));
    editText(QRectF((drawn.a + drawn.b) / 2 - QPointF(46, 9), QSizeF(92, 18)), {},
             [this, drawn, units](const QString &value, Nav) {
                 HarnessModel *model = m_document->model();
                 m_scene->previewReference(std::nullopt);
                 if (value.trimmed().isEmpty() || !model->harness().photo)
                     return; // nothing typed: no reference
                 const auto mm = parseLength(value, units);
                 if (!mm || *mm <= 0) {
                     emit statusMessage(notALengthText(value, units));
                     return;
                 }
                 LayoutPhoto photo = *model->harness().photo;
                 PhotoReference reference = drawn;
                 reference.id = newId();
                 reference.lengthMm = *mm;
                 // The first number not in use.
                 for (int n = 1; reference.name.isEmpty(); ++n) {
                     const QString name = tr("Reference %1").arg(n);
                     if (std::none_of(photo.references.begin(), photo.references.end(),
                                      [&](const PhotoReference &r) { return r.name == name; }))
                         reference.name = name;
                 }
                 photo.references.push_back(reference);
                 m_document->undoStack()->push(new SetPhotoCommand(model, photo, tr("Add reference")));
             });
    // Esc closes the editor without the line's length: the line goes too.
    for (const QLineEdit *editor : viewport()->findChildren<QLineEdit *>())
        connect(editor, &QObject::destroyed, m_scene, [scene = m_scene] { scene->previewReference(std::nullopt); });
}

void LayoutView::editReferenceLength(const QString &referenceId)
{
    HarnessModel *model = m_document->model();
    const PhotoReference *reference = calc::photoReference(model->harness(), referenceId);
    if (!reference)
        return;
    const Units units = model->harness().info.units;
    const QString text = formatLength(reference->lengthMm, units, false);
    editText(QRectF((reference->a + reference->b) / 2 - QPointF(46, 9), QSizeF(92, 18)), text,
             [this, referenceId, units, text](const QString &value, Nav) {
                 HarnessModel *model = m_document->model();
                 if (value == text || !calc::photoReference(model->harness(), referenceId))
                     return;
                 const auto mm = parseLength(value, units);
                 if (!mm || *mm <= 0) {
                     emit statusMessage(notALengthText(value, units));
                     return;
                 }
                 LayoutPhoto photo = *model->harness().photo;
                 for (PhotoReference &r : photo.references) {
                     if (r.id == referenceId)
                         r.lengthMm = *mm;
                 }
                 const PhotoLengthKeeper lengths(m_document->undoStack(), model, tr("Set reference length"));
                 m_document->undoStack()->push(new SetPhotoCommand(model, photo, tr("Set reference length")));
             });
}

void LayoutView::deleteReference(const QString &referenceId)
{
    HarnessModel *model = m_document->model();
    if (!calc::photoReference(model->harness(), referenceId))
        return;
    LayoutPhoto photo = *model->harness().photo;
    std::erase_if(photo.references, [&](const PhotoReference &r) { return r.id == referenceId; });
    m_document->undoStack()->push(new SetPhotoCommand(model, photo, tr("Delete reference")));
}

void LayoutView::routeClick(const QPoint &viewPos)
{
    const Harness &h = m_document->model()->harness();
    const QPointF scenePos = mapToScene(viewPos);
    LayoutNodeItem *node = nodeAt(viewPos);
    if (!node) // right beside it, e.g. where the wires enter a connector
        node = nodeNear(scenePos, {}, 0, 8);
    if (m_routeStart.isEmpty()) {
        if (!m_scene->isPhotoVisible())
            emit statusMessage(tr("Add a photo to the layout first (Place > Add Photo)."));
        else if (!calc::nearestReference(h, scenePos))
            emit statusMessage(tr("Draw a reference length on the photo first (R)."));
        else if (!node)
            emit statusMessage(tr("Start the route on a connector, splice, wire end or branch point."));
        if (!node || !m_scene->isPhotoVisible() || !calc::nearestReference(h, scenePos))
            return;
        m_routeStart = node->id();
        m_routePoints.clear();
        m_routePreview = new QGraphicsPathItem;
        QPen pen(palette().color(QPalette::Highlight), 3, Qt::DashLine);
        pen.setCosmetic(true);
        m_routePreview->setPen(pen);
        m_routePreview->setZValue(10);
        m_scene->addItem(m_routePreview);
        emit statusMessage(tr("Click along the route and end it on another point or a bundle; Enter or a "
                              "double-click ends it here, Backspace takes back a point, Esc cancels."));
        return;
    }
    if (node && node->id() == m_routeStart)
        return;
    if (node) {
        finishRoute(node->id());
        return;
    }
    // Onto a bundle: the route branches off a new point inside it.
    const QString onSegment = segmentAt(scenePos, {m_routeStart});
    if (const LayoutSegmentItem *loom = onSegment.isEmpty() ? nullptr : m_scene->segmentItem(onSegment)) {
        HarnessModel *model = m_document->model();
        const SegmentSplit split = splitNear(loom->endA(), loom->endB(), loom->segment(), scenePos);
        LayoutNode branch{newId(), LayoutNodeType::Branch, {}, split.point, {}};
        const QString branchId = branch.id;
        QUndoStack *stack = m_document->undoStack();
        stack->beginMacro(tr("Draw route"));
        stack->push(new AddEntityCommand<LayoutNode>(model, std::move(branch), {}, {}));
        stack->push(splitSegmentAt(model, onSegment, branchId, split.fraction, split.bendA, split.bendB).release());
        finishRoute(branchId);
        stack->endMacro();
        return;
    }
    m_routePoints.push_back(scenePos);
    previewRoute(scenePos);
}

void LayoutView::previewRoute(const QPointF &to)
{
    const LayoutNodeItem *start = m_scene->nodeItem(m_routeStart);
    if (!start || !m_routePreview)
        return;
    QPainterPath path(start->pos());
    for (const QPointF &p : m_routePoints)
        path.lineTo(p);
    path.lineTo(to);
    m_routePreview->setPath(path);
}

void LayoutView::finishRouteAtLastPoint()
{
    if (m_routeStart.isEmpty() || m_routePoints.empty()) {
        cancelSegment();
        return;
    }
    LayoutNode branch{newId(), LayoutNodeType::Branch, {}, m_routePoints.back(), {}};
    const QString branchId = branch.id;
    m_routePoints.pop_back();
    QUndoStack *stack = m_document->undoStack();
    stack->beginMacro(tr("Draw route"));
    stack->push(new AddEntityCommand<LayoutNode>(m_document->model(), std::move(branch), {}, {}));
    finishRoute(branchId);
    stack->endMacro();
}

void LayoutView::finishRoute(const QString &toId)
{
    const QString from = m_routeStart;
    const std::vector<QPointF> via = m_routePoints;
    cancelSegment();
    drawRoute(from, toId, via);
}

QString LayoutView::drawRoute(const QString &fromId, const QString &toId, const std::vector<QPointF> &via)
{
    HarnessModel *model = m_document->model();
    const Harness &h = model->harness();
    const LayoutNode *from = model->find<LayoutNode>(fromId);
    const LayoutNode *to = model->find<LayoutNode>(toId);
    if (!from || !to || fromId == toId)
        return {};
    const PhotoReference *reference =
        calc::nearestReference(h, calc::splitRoute(from->position, to->position, via, 0.5).point);
    if (!reference)
        return {};
    const auto existing = std::find_if(h.layoutSegments.begin(), h.layoutSegments.end(), [&](const LayoutSegment &s) {
        return (s.nodeA == fromId && s.nodeB == toId) || (s.nodeA == toId && s.nodeB == fromId);
    });
    const bool isNew = existing == h.layoutSegments.end();
    LayoutSegment segment;
    if (isNew) {
        segment.id = newId();
        segment.nodeA = fromId;
        segment.nodeB = toId;
    } else {
        segment = *existing;
    }
    segment.via = via;
    if (segment.nodeA != fromId)
        std::reverse(segment.via.begin(), segment.via.end());
    segment.bend.reset();
    segment.photoReferenceId = reference->id;
    segment.lengthMm = calc::measuredLengthMm(h, segment).value_or(segment.lengthMm);
    const QString id = segment.id;
    const QString message = tr("Measured on the photo with %1: %2.")
                                .arg(reference->name, formatLength(segment.lengthMm, h.info.units));
    if (isNew)
        m_document->undoStack()->push(
            new AddEntityCommand<LayoutSegment>(model, std::move(segment), {}, tr("Draw route")));
    else
        m_document->undoStack()->push(
            new UpdateEntityCommand<LayoutSegment>(model, std::move(segment), tr("Draw route")));
    Selection s;
    s.layoutSegments.insert(id);
    m_selection->setSelection(s);
    emit statusMessage(message);
    return id;
}

void LayoutView::addRoutePoint(const QString &segmentId, const QPointF &scenePos)
{
    const LayoutSegment *current = m_document->model()->find<LayoutSegment>(segmentId);
    const LayoutSegmentItem *item = m_scene->segmentItem(segmentId);
    if (!current || !item)
        return;
    LayoutSegment updated = *current;
    const double at = calc::fractionNear(item->endA(), item->endB(), current->via, scenePos);
    const calc::RouteSplit split = calc::splitRoute(item->endA(), item->endB(), current->via, at);
    updated.via = split.before;
    updated.via.push_back(scenePos);
    updated.via.insert(updated.via.end(), split.after.begin(), split.after.end());
    updated.bend.reset();
    pushSegment(updated, tr("Add route point"));
}

void LayoutView::removeRoutePoint(const QString &segmentId, int index)
{
    const LayoutSegment *current = m_document->model()->find<LayoutSegment>(segmentId);
    if (!current || index < 0 || index >= int(current->via.size()))
        return;
    LayoutSegment updated = *current;
    updated.via.erase(updated.via.begin() + index);
    pushSegment(updated, tr("Remove route point"));
}

void LayoutView::pushSegment(const LayoutSegment &updated, const QString &text)
{
    HarnessModel *model = m_document->model();
    const PhotoLengthKeeper lengths(m_document->undoStack(), model, text);
    m_document->undoStack()->push(new UpdateEntityCommand<LayoutSegment>(model, updated, text));
}

void LayoutView::cancelPhotoDrags()
{
    delete m_routePreview;
    m_routePreview = nullptr;
    m_routeStart.clear();
    m_routePoints.clear();
    if (m_dragPhoto) {
        m_dragPhoto.reset();
        m_scene->previewPhotoRect(std::nullopt);
    }
    if (m_dragReference) {
        m_dragReference.reset();
        m_scene->previewReference(std::nullopt);
    }
    if (const auto point = std::exchange(m_dragRoutePoint, std::nullopt)) {
        if (const LayoutSegment *current = m_document->model()->find<LayoutSegment>(point->first))
            m_scene->previewSegment(*current);
    }
}

// ---- LayoutEditor ---------------------------------------------------------------

LayoutEditor::LayoutEditor(Document *document, SelectionModel *selection, QWidget *parent)
    : QWidget(parent)
    , m_document(document)
    , m_view(new LayoutView(document, selection, this))
    , m_unplaced(new QListWidget(this))
{
    auto *side = new QWidget(this);
    auto *title = new QLabel(tr("Not in the layout yet"), side);
    QFont font = title->font();
    font.setBold(true);
    title->setFont(font);
    auto *hint = new QLabel(tr("Double-click to place, or select several and press Place. Then draw segments by dragging the short lead "
                               "on the side of a point, and type each branch length. To put a splice inside "
                               "a loom, draw a segment from the connector to the splice and type its "
                               "distance, or drag the splice onto the loom; double-click it to change "
                               "the distance."),
                            side);
    hint->setWordWrap(true);
    hint->setEnabled(false);
    auto *place = new QPushButton(tr("Place"), side);
    auto *placeAll = new QPushButton(tr("Place All"), side);
    placeAll->setToolTip(tr("Place every item in the list, slightly offset from each other"));
    auto *branch = new QPushButton(tr("Add Branch Point"), side);
    auto *note = new QPushButton(tr("Add Note"), side);
    auto *sideLayout = new QVBoxLayout(side);
    sideLayout->setContentsMargins(6, 6, 6, 6);
    sideLayout->addWidget(title);
    sideLayout->addWidget(m_unplaced, 1);
    sideLayout->addWidget(place);
    sideLayout->addWidget(placeAll);
    sideLayout->addWidget(branch);
    sideLayout->addWidget(note);
    sideLayout->addWidget(hint);

    m_side = side;
    m_hint = hint;
    auto *splitter = new QSplitter(this);
    splitter->addWidget(side);
    splitter->addWidget(m_view);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({240, 900});
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(splitter);

    m_unplaced->setAccessibleName(tr("Items not in the layout yet"));
    m_unplaced->setSelectionMode(QAbstractItemView::ExtendedSelection);
    connect(m_unplaced, &QListWidget::itemActivated, this,
            [this](QListWidgetItem *item) { placeItems({item}); });
    connect(place, &QPushButton::clicked, this, &LayoutEditor::placeSelected);
    connect(placeAll, &QPushButton::clicked, this, &LayoutEditor::placeAll);
    connect(branch, &QPushButton::clicked, m_view, &LayoutView::addBranchPoint);
    connect(note, &QPushButton::clicked, m_view, &LayoutView::addNote);

    HarnessModel *model = document->model();
    auto schedule = [this] {
        if (m_refreshPending)
            return;
        m_refreshPending = true;
        QTimer::singleShot(0, this, [this] {
            m_refreshPending = false;
            refreshUnplaced();
        });
    };
    connect(model, &HarnessModel::harnessReset, this, schedule);
    connect(model, &HarnessModel::entityAdded, this, schedule);
    connect(model, &HarnessModel::entityChanged, this, schedule);
    connect(model, &HarnessModel::entityRemoved, this, schedule);
    refreshUnplaced();
}

void LayoutEditor::refreshUnplaced()
{
    const Harness &h = m_document->model()->harness();
    QSet<QString> placed;
    for (const LayoutNode &n : h.layoutNodes) {
        placed.insert(n.refId);
        for (const QString &id : n.sharedRefIds)
            placed.insert(id);
    }
    const QString current = m_unplaced->currentItem() ? m_unplaced->currentItem()->data(Qt::UserRole).toString()
                                                      : QString();
    m_unplaced->clear();
    for (const LayoutRef &ref : layoutRefs(h)) {
        if (placed.contains(ref.refId))
            continue;
        QString kind;
        switch (ref.nodeType) {
        case LayoutNodeType::Connector:
            kind = tr("Connector");
            break;
        case LayoutNodeType::Splice:
            kind = tr("Splice");
            break;
        default:
            kind = tr("Wire end");
            break;
        }
        auto *item = new QListWidgetItem(QStringLiteral("%1: %2").arg(kind, ref.label), m_unplaced);
        item->setData(Qt::UserRole, ref.refId);
        if (ref.refId == current)
            m_unplaced->setCurrentItem(item);
    }
    fitSidePanel();
}

void LayoutEditor::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    fitSidePanel();
}

void LayoutEditor::fitSidePanel()
{
    constexpr int kNarrow = 600;
    const bool narrow = width() < kNarrow;
    m_side->setVisible(!narrow || m_unplaced->count() > 0);
    m_hint->setVisible(!narrow);
}

void LayoutEditor::placeSelected()
{
    QList<QListWidgetItem *> items = m_unplaced->selectedItems();
    if (items.isEmpty() && m_unplaced->currentItem())
        items.append(m_unplaced->currentItem());
    placeItems(items);
}

void LayoutEditor::placeAll()
{
    QList<QListWidgetItem *> items;
    for (int i = 0; i < m_unplaced->count(); ++i)
        items.append(m_unplaced->item(i));
    placeItems(items);
}

void LayoutEditor::placeItems(const QList<QListWidgetItem *> &items)
{
    QSet<QString> wanted;
    for (const QListWidgetItem *item : items)
        wanted.insert(item->data(Qt::UserRole).toString());
    std::vector<LayoutRef> refs; // model order, so the cascade follows the list
    for (const LayoutRef &ref : layoutRefs(m_document->model()->harness())) {
        if (wanted.contains(ref.refId))
            refs.push_back(ref);
    }
    m_view->placeRefs(refs);
}

} // namespace tbh::app
