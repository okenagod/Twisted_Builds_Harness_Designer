// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/properties/ConnectionPointsBox.h"

#include "Document.h"
#include "commands/EditOps.h"
#include "commands/EntityCommands.h"
#include "commands/UndoBatch.h"
#include "schematic/WireLanes.h"
#include "ui/ConnectorEdits.h"

#include <QCompleter>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QStyledItemDelegate>
#include <QTableView>
#include <QUndoStack>
#include <QVBoxLayout>
#include <QFormLayout>

namespace tbh::app {

ConnectionPointsModel::ConnectionPointsModel(Document *document, QObject *parent)
    : QAbstractTableModel(parent)
    , m_document(document)
{
    // Wires, labels of what they go to, and sheets all show in the rows: reload on any change.
    HarnessModel *model = document->model();
    auto reloadAll = [this] { reload(); };
    connect(model, &HarnessModel::harnessReset, this, reloadAll);
    connect(model, &HarnessModel::entityAdded, this, reloadAll);
    connect(model, &HarnessModel::entityChanged, this, reloadAll);
    connect(model, &HarnessModel::entityRemoved, this, reloadAll);
    connect(model, &HarnessModel::placementChanged, this, reloadAll);
    connect(model, &HarnessModel::sheetsChanged, this, reloadAll);
}

ConnectionPointsModel::~ConnectionPointsModel() = default;

void ConnectionPointsModel::setItem(const WireEnd &item)
{
    m_item = item;
    reload();
}

void ConnectionPointsModel::reload()
{
    beginResetModel();
    m_rows = connectionPointRows(m_document->model()->harness(), m_item);
    endResetModel();
}

int ConnectionPointsModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

int ConnectionPointsModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant ConnectionPointsModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= int(m_rows.size()))
        return {};
    const ConnectionPointRow &row = m_rows[size_t(index.row())];
    if (role == Qt::ToolTipRole && index.column() == Circuit && row.wireId.isEmpty())
        return tr("Spare point: the circuit planned for it. Wiring the point names the new wire after it.");
    if (role != Qt::DisplayRole && role != Qt::EditRole)
        return {};
    switch (index.column()) {
    case Number:
        return row.number;
    case CircuitId:
        return row.circuitId;
    case Circuit:
        return row.circuit;
    case Wired:
        return row.wiredTo;
    case OtherSheet:
        return row.otherSheet;
    default:
        return {};
    }
}

Qt::ItemFlags ConnectionPointsModel::flags(const QModelIndex &index) const
{
    Qt::ItemFlags f = QAbstractTableModel::flags(index);
    if (index.column() == Circuit || index.column() == Wired)
        f |= Qt::ItemIsEditable;
    return f;
}

QVariant ConnectionPointsModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal)
        return {};
    if (role == Qt::ToolTipRole) {
        switch (section) {
        case Wired:
            return tr("What the point's wire goes to, e.g. \"ECU : 12\", a splice or an eyelet, on any "
                      "sheet. Type it to wire the point; clear it to remove the wire.");
        case OtherSheet:
            return tr("The sheet the wire goes to, when it is drawn there with an off-sheet tag.");
        default:
            return {};
        }
    }
    if (role != Qt::DisplayRole)
        return {};
    switch (section) {
    case Number:
        return tr("#");
    case CircuitId:
        return tr("Circuit ID");
    case Circuit:
        return tr("Circuit");
    case Wired:
        return tr("Wired to");
    case OtherSheet:
        return tr("Off sheet");
    default:
        return {};
    }
}

QStringList ConnectionPointsModel::wiredChoices() const
{
    QStringList choices;
    for (const WireEndChoice &choice : wireEndChoices(m_document->model()->harness())) {
        if (choice.end != m_item)
            choices << choice.text;
    }
    return choices;
}

int ConnectionPointsModel::wiredCount() const
{
    return int(std::count_if(m_rows.begin(), m_rows.end(), [](const ConnectionPointRow &r) { return !r.wireId.isEmpty(); }));
}

void ConnectionPointsModel::storePoints(const std::vector<ConnectionPoint> &points, UndoBatch &batch)
{
    HarnessModel *model = m_document->model();
    if (const auto *s = std::get_if<SpliceRef>(&m_item)) {
        const Splice *current = model->find<Splice>(s->spliceId);
        if (!current || current->points == points)
            return;
        Splice updated = *current;
        updated.points = points;
        batch.push(std::make_unique<UpdateEntityCommand<Splice>>(model, updated, tr("Edit connections")));
    } else if (const auto *f = std::get_if<FreeEndRef>(&m_item)) {
        const FreeEnd *current = model->find<FreeEnd>(f->freeEndId);
        if (!current || current->points == points)
            return;
        FreeEnd updated = *current;
        updated.points = points;
        batch.push(updateFreeEnd(model, updated, tr("Edit connections")));
    }
}

bool ConnectionPointsModel::setCount(int count)
{
    std::vector<ConnectionPoint> points = connectionPoints(m_document->model()->harness(), m_item);
    if (count < wiredCount() || count == int(points.size()))
        return false;
    while (int(points.size()) < count)
        points.push_back({});
    // Fewer: spare points go, last first.
    for (int i = int(points.size()) - 1; i >= 0 && int(points.size()) > count; --i) {
        if (points[size_t(i)].wireId.isEmpty())
            points.erase(points.begin() + i);
    }
    UndoBatch batch(m_document->undoStack(), tr("Change connection count"));
    storePoints(points, batch);
    return batch.pushedAny();
}

bool ConnectionPointsModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (role != Qt::EditRole || !index.isValid() || index.row() >= int(m_rows.size()))
        return false;
    switch (index.column()) {
    case Circuit:
        return setCircuit(index.row(), value.toString());
    case Wired:
        return setWired(index.row(), value.toString().trimmed());
    default:
        return false;
    }
}

bool ConnectionPointsModel::setCircuit(int row, const QString &text)
{
    const ConnectionPointRow current = m_rows[size_t(row)];
    if (text == current.circuit)
        return false;
    HarnessModel *model = m_document->model();
    UndoBatch batch(m_document->undoStack(), tr("Edit circuit"));
    if (!current.wireId.isEmpty()) {
        const Wire *wire = model->find<Wire>(current.wireId);
        if (!wire)
            return false;
        Wire renamed = *wire;
        renamed.name = text;
        batch.push(updateWires(model, {renamed}, tr("Edit circuit")));
    } else {
        std::vector<ConnectionPoint> points = connectionPoints(model->harness(), m_item);
        points[size_t(row)].circuitText = text;
        storePoints(points, batch);
    }
    return batch.pushedAny();
}

bool ConnectionPointsModel::setWired(int row, const QString &text)
{
    const ConnectionPointRow current = m_rows[size_t(row)];
    if (text == current.wiredTo)
        return false;
    HarnessModel *model = m_document->model();
    const Harness &harness = model->harness();
    auto *parentWidget = qobject_cast<QWidget *>(QObject::parent());
    std::vector<ConnectionPoint> points = connectionPoints(harness, m_item);
    if (text.isEmpty()) {
        if (current.wireId.isEmpty())
            return false;
        if (!confirmWireRemoval(parentWidget, harness, {current.wireId}, tr("Clearing this connection")))
            return false;
        UndoBatch batch(m_document->undoStack(), tr("Remove connection"));
        points[size_t(row)] = ConnectionPoint{}; // the point stays, spare
        storePoints(points, batch);
        batch.push(removeItems(model, {}, {}, {}, {current.wireId}));
        return batch.pushedAny();
    }
    const std::optional<WireEnd> end = findWireEnd(harness, text);
    if (!end || *end == m_item) {
        emit connectionsNotFound({text});
        return false;
    }
    UndoBatch batch(m_document->undoStack(), tr("Edit connection"));
    if (!current.wireId.isEmpty()) {
        const Wire *wire = model->find<Wire>(current.wireId);
        if (!wire)
            return false;
        batch.push(setWireEnd(model, wire->id, wire->endA == m_item, *end));
        return batch.pushedAny();
    }
    const WireStyle &style = m_document->wireStyle();
    Wire wire;
    wire.id = newId();
    wire.endA = m_item;
    wire.endB = *end;
    wire.name = points[size_t(row)].circuitText;
    wire.baseColor = style.baseColor;
    wire.stripeColor = style.stripeColor;
    wire.gauge = style.gauge;
    wire.wireTypeId = style.wireTypeId;
    SchematicPlacement drawnOn;
    drawnOn.sheetId = harness.schematic.sheetOf(wireEndItemId(m_item));
    points[size_t(row)] = ConnectionPoint{wire.id, {}};
    const QString sheetKey = Schematic::wireSheetKey(wire.id);
    const QString wireId = wire.id;
    batch.push(addWire(model, std::move(wire), {{sheetKey, drawnOn}}, tr("Add wire")));
    batch.push(newWireLanes(model, {wireId}, tr("Add wire"))); // #14
    storePoints(points, batch);
    return batch.pushedAny();
}

// ---- ConnectionPointsBox ------------------------------------------------------------

namespace {

// Completion of pin, splice and free end names in the Wired column.
class WiredDelegate : public QStyledItemDelegate
{
public:
    WiredDelegate(ConnectionPointsModel *points, QObject *parent)
        : QStyledItemDelegate(parent)
        , m_points(points)
    {
    }

    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option,
                          const QModelIndex &index) const override
    {
        QWidget *editor = QStyledItemDelegate::createEditor(parent, option, index);
        if (auto *line = qobject_cast<QLineEdit *>(editor); line && index.column() == ConnectionPointsModel::Wired) {
            auto *completer = new QCompleter(m_points->wiredChoices(), line);
            completer->setCaseSensitivity(Qt::CaseInsensitive);
            completer->setFilterMode(Qt::MatchContains);
            line->setCompleter(completer);
        }
        return editor;
    }

private:
    ConnectionPointsModel *m_points;
};

} // namespace

ConnectionPointsBox::ConnectionPointsBox(Document *document, QWidget *parent)
    : QGroupBox(tr("Connections"), parent)
    , m_model(new ConnectionPointsModel(document, this))
    , m_count(new QSpinBox(this))
    , m_table(new QTableView(this))
    , m_message(new QLabel(this))
{
    m_count->setRange(0, kMaxPins);
    m_count->setAccessibleName(tr("Connection count"));
    m_count->setToolTip(tr("Numbered connection points, like a connector's pins. At least one per wire "
                           "landed here; the others are spare."));
    m_count->setKeyboardTracking(false);
    m_table->setModel(m_model);
    m_table->setItemDelegate(new WiredDelegate(m_model, m_table));
    m_table->setAccessibleName(tr("Connection points"));
    m_table->verticalHeader()->hide();
    // Columns fit their text; what a point goes to gets the room left over.
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(ConnectionPointsModel::Wired, QHeaderView::Stretch);
    m_table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed
                             | QAbstractItemView::AnyKeyPressed);
    m_message->setWordWrap(true);
    m_message->hide();
    auto *form = new QFormLayout;
    form->setContentsMargins(0, 0, 0, 0);
    form->addRow(tr("Co&unt:"), m_count);
    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(m_table);
    layout->addWidget(m_message);
    connect(m_count, &QSpinBox::valueChanged, this, [this](int count) {
        if (!m_model->setCount(count))
            refreshCount();
    });
    connect(m_model, &QAbstractItemModel::modelReset, this, &ConnectionPointsBox::refreshCount);
    connect(m_model, &ConnectionPointsModel::connectionsNotFound, this, [this](const QStringList &names) {
        m_message->setText(tr("Not wired: nothing is called %1. Use a pin as \"Connector : Pin\", a splice "
                              "or a flying lead name.")
                               .arg(names.join(tr(", "))));
        m_message->show();
    });
    connect(document->undoStack(), &QUndoStack::indexChanged, m_message, &QWidget::hide);
}

void ConnectionPointsBox::setItem(const WireEnd &item)
{
    m_model->setItem(item);
    m_message->hide();
}

void ConnectionPointsBox::refreshCount()
{
    const QSignalBlocker blocker(m_count);
    m_count->setMinimum(m_model->wiredCount());
    m_count->setValue(m_model->rowCount());
}

} // namespace tbh::app
