// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The numbered connection points of a splice or free end (eyelet, ring terminal, flying
// lead...), like a connector's pin table: one row per point with its circuit and what it is
// wired to. Typing a pin, splice or free end in "Wired to" wires the point, on any sheet.

#include "model/Queries.h"

#include <QAbstractTableModel>
#include <QGroupBox>

#include <vector>

class QLabel;
class QSpinBox;
class QTableView;

namespace tbh::app {

class Document;
class UndoBatch;

class ConnectionPointsModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    // OtherSheet: the far end's sheet when the wire is drawn as an off-sheet tag (read-only).
    enum Column { Number, CircuitId, Circuit, Wired, OtherSheet, ColumnCount };

    explicit ConnectionPointsModel(Document *document, QObject *parent = nullptr);
    ~ConnectionPointsModel() override;

    // A SpliceRef or FreeEndRef.
    void setItem(const WireEnd &item);
    const WireEnd &item() const { return m_item; }

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    // Circuit: renames the point's wire, or plans the circuit of a spare point. Wired: moves
    // the far end of the point's wire, wires a spare point with a new wire (named with the
    // planned circuit, drawn on the item's sheet), or, cleared, removes the wire after asking.
    bool setData(const QModelIndex &index, const QVariant &value, int role) override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

    // Names a Wired cell can take: every wire end except the item itself.
    QStringList wiredChoices() const;
    // Points with a wire on them: the lowest connection count.
    int wiredCount() const;
    // Sets the connection count: adds spare points at the end, or removes spare points from
    // the end. False if `count` is below wiredCount() or nothing changes.
    bool setCount(int count);

signals:
    // Typed Wired names that match no pin, splice or free end (nothing was changed).
    void connectionsNotFound(const QStringList &names);

private:
    void reload();
    // Saves `points` as the item's points (one undo command into `batch`).
    void storePoints(const std::vector<ConnectionPoint> &points, UndoBatch &batch);
    bool setWired(int row, const QString &text);
    bool setCircuit(int row, const QString &text);

    Document *m_document;
    WireEnd m_item{SpliceRef{}};
    std::vector<ConnectionPointRow> m_rows;
};

// "Connections": the connection count and the points table, for the splice and free end
// Properties pages.
class ConnectionPointsBox : public QGroupBox
{
    Q_OBJECT

public:
    explicit ConnectionPointsBox(Document *document, QWidget *parent = nullptr);

    void setItem(const WireEnd &item);
    ConnectionPointsModel *model() const { return m_model; }
    QSpinBox *countBox() const { return m_count; }
    QTableView *table() const { return m_table; }

private:
    void refreshCount();

    ConnectionPointsModel *m_model;
    QSpinBox *m_count;
    QTableView *m_table;
    QLabel *m_message;
};

} // namespace tbh::app
