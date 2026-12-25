// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "mcp/ToolArgs.h"
#include "model/Harness.h"

#include <QHash>
#include <QPointF>
#include <QSizeF>
#include <QUndoCommand>

#include <memory>

namespace tbh {
class HarnessModel;
}
namespace tbh::app {
class Document;
}

namespace tbh::mcp {

// Applies the operations of the edit_harness tool to an open document, through the same undo
// commands the editors use. Throws ToolError at the first operation that cannot be done; the
// caller then drops the document, so a file gets all of the operations or none.
//
// Items are named by id, by the `ref` an earlier operation of the same call gave them, or by
// what the user sees: a connector's or splice's label, "J1:3" for a pin, a wire's circuit id.
// A name that fits more than one item is refused.
class HarnessEditor
{
public:
    explicit HarnessEditor(app::Document *document);

    // What was created or removed: {"op", "id", "ref"?, "label"?...}.
    QJsonObject apply(const QJsonObject &operation, int index);

    // The JSON schema of one operation, for the tool's definition.
    static QJsonObject operationSchema();
    // One line per operation: its fields.
    static QString operationsHelp();

private:
    using Handler = void (HarnessEditor::*)(const ToolArgs &, QJsonObject &);
    static const std::vector<std::pair<QString, Handler>> &handlers();

    void setInfo(const ToolArgs &args, QJsonObject &result);
    void setSettings(const ToolArgs &args, QJsonObject &result);
    void addConnector(const ToolArgs &args, QJsonObject &result);
    void updateConnector(const ToolArgs &args, QJsonObject &result);
    void setPins(const ToolArgs &args, QJsonObject &result);
    void updatePin(const ToolArgs &args, QJsonObject &result);
    void addSplice(const ToolArgs &args, QJsonObject &result);
    void updateSplice(const ToolArgs &args, QJsonObject &result);
    void addFreeEnd(const ToolArgs &args, QJsonObject &result);
    void updateFreeEnd(const ToolArgs &args, QJsonObject &result);
    void addWire(const ToolArgs &args, QJsonObject &result);
    void updateWire(const ToolArgs &args, QJsonObject &result);
    void moveWireEnd(const ToolArgs &args, QJsonObject &result);
    void addCable(const ToolArgs &args, QJsonObject &result);
    void addLayoutPoint(const ToolArgs &args, QJsonObject &result);
    void addSegment(const ToolArgs &args, QJsonObject &result);
    void updateSegment(const ToolArgs &args, QJsonObject &result);
    void addBomLine(const ToolArgs &args, QJsonObject &result);
    void remove(const ToolArgs &args, QJsonObject &result);

    const Harness &harness() const;
    void push(std::unique_ptr<QUndoCommand> command);
    // Notes the new item's id under the operation's "ref", if it has one.
    void created(const ToolArgs &args, QJsonObject &result, const QString &id, const QString &label = {});

    template<typename T>
    const T &item(const ToolArgs &args, const QString &name, const QString &what) const;
    template<typename T>
    std::vector<QString> matches(const QString &name) const;
    WireEnd wireEnd(const ToolArgs &args, const QString &name) const;
    std::vector<PinRef> pinMatches(const QString &name) const;
    QString layoutPoint(const ToolArgs &args, const QString &name) const;

    void readConnector(const ToolArgs &args, Connector &connector) const;
    void readWire(const ToolArgs &args, Wire &wire) const;
    void readSegment(const ToolArgs &args, LayoutSegment &segment) const;
    // `label` is not yet used by another connector or splice.
    void checkLabel(const ToolArgs &args, const QString &label, const QString &ownId) const;
    QString freeLabel(const QString &prefix) const;
    // "x"/"y" of the operation, or a free place for something of `size`.
    QPointF schematicPosition(const ToolArgs &args, const QSizeF &size) const;
    QPointF layoutPosition(const ToolArgs &args) const;

    app::Document *m_document;
    HarnessModel *m_model;
    QHash<QString, QString> m_refs;
};

} // namespace tbh::mcp
