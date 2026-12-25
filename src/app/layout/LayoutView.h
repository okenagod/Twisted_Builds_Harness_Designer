// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "model/Queries.h"
#include "ui/CanvasView.h"

#include <QSet>
#include <QUndoCommand>

#include <map>
#include <memory>

class QGraphicsLineItem;
class QGraphicsPathItem;
class QLabel;
class QListWidget;
class QListWidgetItem;

namespace tbh::app {

class Document;
class LayoutAccessoryItem;
class LayoutNodeItem;
class LayoutSegmentItem;
class LayoutScene;
class SelectionModel;

// Interactive layout editor. Select tool: move nodes and notes, select, double-click a
// segment to type its length (or a note to edit it), drag a selected segment's middle
// handle to curve it, drag a node's lead (the short dash on either side) to draw a segment.
// Segment tool: drag from anywhere on a node. A segment goes to another node, to empty
// space, which adds a branch point, or onto a bundle, which adds a branch point inside it;
// its length editor opens at once. Drawn from a splice's lead onto a bundle, the splice
// itself goes inside the bundle (as when dropped there). Dropping a branch
// point onto another point (or a point onto a branch point) joins the two. Dropping a
// splice that has no segments, or only a stub off a loom point, onto a segment puts it
// inside that bundle (the segment is split there, the stub removed); double-click it to
// type its distance along the bundle. Dropped onto a bend or fork it takes that point's
// place; dropped onto another splice it sits side by side with it.
// With a photo under the layout: the Reference tool drags a line over something of known
// size and asks for its length. The Route tool clicks from a point along the way a loom
// takes to another point (or onto a bundle, or ends in empty space with a double-click or
// Enter), which makes or updates the segment between the two and measures it. With the
// Select tool, drag the ends of a reference and the points of a selected segment's route.
// The Photo tool drags the photo, or a corner to resize it.
class LayoutView : public CanvasView
{
    Q_OBJECT

public:
    enum class Tool { Select, Segment, Reference, Route, Photo };

    LayoutView(Document *document, SelectionModel *selection, QWidget *parent = nullptr);

    LayoutScene *layoutScene() const { return m_scene; }
    void setTool(Tool tool);
    void setSnapToGrid(bool on);

    void addBranchPoint();
    // Opens a text editor near the view center; typing text and pressing Enter adds a note.
    void addNote();
    // The same at scene point `scenePos` (snapped to the grid), e.g. where the user right-clicked.
    void addNoteAt(const QPointF &scenePos);
    // Makes the note a numbered flag note, or a plain note again (one undo step).
    void setNoteFlag(const QString &noteId, bool flag);
    // Edits a note's text in place; clearing the text deletes the note.
    void editNote(const QString &noteId);
    void straightenSegment(const QString &segmentId);
    // Adds a node standing for each ref near the view center, each a little offset from the
    // last so none hide under another. One undo step; the new nodes are selected.
    void placeRefs(const std::vector<LayoutRef> &refs);
    void deleteSelection();
    void selectAll();
    void editSegmentLength(const QString &segmentId);
    // Adds a label or tie on segment `segmentId` at the point nearest `scenePos` and selects
    // it; a label's text editor opens at once. Returns the new accessory's id.
    QString addAccessoryAt(const QString &segmentId, const QPointF &scenePos, AccessoryKind kind);
    // Adds a label or tie `offsetMm` along segment `segmentId`, with the part number of the
    // last one of its kind, selects it and, for a label, opens its text editor.
    QString addAccessory(const QString &segmentId, double offsetMm, AccessoryKind kind);
    // Types a label's text in place.
    void editAccessoryText(const QString &accessoryId);
    // Adds a zip tie at node `nodeId` (e.g. strain relief at a branch point): on the segment
    // there that carries the most wires, at the node's end. Returns the tie's id.
    QString addTieAtNode(const QString &nodeId);
    // A splice drawn as a stub off a point on a loom goes inside that loom, `distanceMm`
    // from the point (loomPositionForStub()); the stub is removed. One undo step. False,
    // with nothing changed, when the stub does not qualify.
    bool placeSpliceAlongLoom(const QString &stubId, double distanceMm);
    // Puts splice node `spliceNodeId` on loom point `pointId`: a bend or fork, which the
    // splice node replaces (it moves there and takes the point's segments), or another
    // splice's point, which then holds this splice too (its own node goes away). The splice
    // node must have no segments, or only a stub off a loom point (stubOfSplice()), which is
    // removed. One undo step, with `before` (e.g. the drag that dropped it) first. False,
    // with nothing changed and `before` kept, when the splice or point does not qualify.
    bool placeSpliceOnPoint(const QString &spliceNodeId, const QString &pointId,
                            std::unique_ptr<QUndoCommand> *before = nullptr);
    // Joins cut end node `cutNodeId`, which has no segments, into `pointId`, another point
    // holding a cut end: both cut ends of a cut sit at one point. One undo step, with
    // `before` first. False, with nothing changed and `before` kept, when they do not qualify.
    bool joinCutEnds(const QString &cutNodeId, const QString &pointId, std::unique_ptr<QUndoCommand> *before = nullptr);
    // For a splice inside a bundle (on exactly two segments): types its distance from the
    // far end of its first segment; the bundle's total length stays the same.
    void editPositionAlongRun(const QString &nodeId);

    // Puts the picture in file `path` under the layout, around the view's center. In place of
    // a photo there already, it keeps that one's place, references and routes only if it has
    // the same proportions (e.g. a sharper copy). False with `error` when it cannot be read.
    bool setPhoto(const QString &path, QString *error);
    void removePhoto();
    // Types the length of the photo's reference `referenceId`.
    void editReferenceLength(const QString &referenceId);
    // Segments measured with it keep their lengths, and are listed as a problem.
    void deleteReference(const QString &referenceId);
    // detachSegments() of these segments, or of all on the point (empty), as one undo step;
    // the new end points are selected.
    void detachFrom(const QString &nodeId, const QSet<QString> &segmentIds = {});
    // joinSegmentsAt() as one undo step.
    void joinAt(const QString &nodeId);
    // Draws the segment from `fromId` to `toId` through `via` and measures it on the photo
    // with the nearest reference, as one undo step: the segment there already, else a new
    // one. Returns its id; empty, with nothing changed, without a usable reference.
    QString drawRoute(const QString &fromId, const QString &toId, const std::vector<QPointF> &via);
    // Adds a route point to the segment at `scenePos`, or removes one.
    void addRoutePoint(const QString &segmentId, const QPointF &scenePos);
    void removeRoutePoint(const QString &segmentId, int index);

signals:
    void statusMessage(const QString &message);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    bool nudgeSelection(const QPointF &delta) override;
    void clearSharedSelection() override;
    QRectF backgroundBounds() const override;

private:
    LayoutNodeItem *nodeAt(const QPoint &viewPos) const;
    LayoutAccessoryItem *accessoryAt(const QPoint &viewPos) const;
    // Nearest node to `scenePos`, skipping `exclude`, within `toleranceGrid` grid steps or
    // `tolerancePixels` screen pixels (whichever is farther), or null.
    LayoutNodeItem *nodeNear(const QPointF &scenePos, const QSet<QString> &exclude, qreal toleranceGrid = 1,
                             qreal tolerancePixels = 8) const;
    // The node whose lead is under `viewPos`, or null.
    LayoutNodeItem *nodeLeadAt(const QPoint &viewPos) const;
    void setHoveredLead(LayoutNodeItem *node);
    QPointF nextPlacePosition();
    // Selected segment whose bend handle is under `viewPos`, or null.
    LayoutSegmentItem *bendHandleAt(const QPoint &viewPos) const;
    // Bend that puts the segment's midpoint at `scenePos`.
    std::optional<QPointF> bendFor(const LayoutSegment &segment, const QPointF &scenePos) const;
    void cancelBend();
    void recordPressPositions();
    void finishSegment(const QPoint &viewPos);
    void cancelSegment();
    void commitMoves();
    // Photo tool: what a press at `viewPos` takes: a corner of the photo (0 top left, 1 top
    // right, 2 bottom left, 3 bottom right) or its whole (-1).
    std::optional<int> photoHandleAt(const QPoint &viewPos) const;
    // Where the photo goes with the pointer at `scenePos` during that drag.
    QRectF draggedPhotoRect(const QPointF &scenePos) const;
    // A photo reference under `viewPos`: its id and, on one of its ends, which.
    enum class ReferencePart { Line, EndA, EndB };
    std::optional<std::pair<QString, ReferencePart>> referenceAt(const QPoint &viewPos) const;
    // A route point of a selected segment under `viewPos`: segment id and index.
    std::optional<std::pair<QString, int>> routePointAt(const QPoint &viewPos) const;
    // Asks for the length of the reference just drawn, then adds it.
    void finishReference();
    // Route tool: a click at `viewPos`, the line to the pointer, and the end in empty space
    // at the last point clicked.
    void routeClick(const QPoint &viewPos);
    void previewRoute(const QPointF &to);
    void finishRouteAtLastPoint();
    // Ends the route on node `toId`.
    void finishRoute(const QString &toId);
    // Replaces the segment, measured again if it follows the photo, as one undo step.
    void pushSegment(const LayoutSegment &updated, const QString &text);
    void cancelPhotoDrags();
    // Segment drawn under `scenePos`, or empty. Segments in `skip`, or with an end in it,
    // are passed over.
    QString segmentAt(const QPointF &scenePos, const QSet<QString> &skip) const;
    // Puts splice node `spliceNodeId` inside segment `segmentId` at the point nearest
    // `scenePos` (the segment is split there). The splice must have no segments, or only a
    // stub off a loom point (stubOfSplice()), which is removed; when the segment starts where
    // the stub did, the stub's length is the splice's distance along it, otherwise the
    // distance is asked for. One undo step, with `before` first. False, with nothing changed
    // and `before` kept, when the splice does not qualify.
    bool placeSpliceInSegment(const QString &spliceNodeId, const QString &segmentId, const QPointF &scenePos,
                              std::unique_ptr<QUndoCommand> *before = nullptr);

    Document *m_document;
    SelectionModel *m_selection;
    LayoutScene *m_scene;
    Tool m_tool = Tool::Select;
    QString m_segmentStart; // node id while drawing a segment
    QGraphicsLineItem *m_preview = nullptr;
    QString m_hoveredLead; // node id whose lead is under the pointer
    QString m_bendSegment; // segment id while its bend handle is dragged
    QString m_dragAccessory; // accessory id while it is dragged along its segment
    QPoint m_accessoryPress;
    std::optional<qreal> m_accessoryDrop; // curve parameter it would land at
    QGraphicsPathItem *m_routePreview = nullptr;
    QString m_routeStart; // node id while drawing a route
    std::vector<QPointF> m_routePoints;
    std::optional<PhotoReference> m_dragReference; // being drawn, or with an end dragged
    ReferencePart m_dragReferenceEnd = ReferencePart::EndB;
    std::optional<std::pair<QString, int>> m_dragRoutePoint;
    std::optional<int> m_dragPhoto; // photoHandleAt() of the press
    QPointF m_dragPhotoFrom;
    std::map<QString, QPointF> m_pressPositions;     // selected nodes at mouse press
    std::map<QString, QPointF> m_notePressPositions; // selected notes at mouse press
};

// The Layout tab: a list of items not yet placed in the layout next to the canvas.
class LayoutEditor : public QWidget
{
    Q_OBJECT

public:
    LayoutEditor(Document *document, SelectionModel *selection, QWidget *parent = nullptr);
    LayoutView *view() const { return m_view; }

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void refreshUnplaced();
    // In a narrow editor (Split View side by side) the side panel leaves the room to the
    // drawing: gone while everything is placed, and without its hint otherwise.
    void fitSidePanel();
    void placeSelected();
    void placeAll();
    void placeItems(const QList<QListWidgetItem *> &items);

    Document *m_document;
    LayoutView *m_view;
    QListWidget *m_unplaced;
    QWidget *m_side = nullptr;
    QLabel *m_hint = nullptr;
    bool m_refreshPending = false;
};

} // namespace tbh::app
