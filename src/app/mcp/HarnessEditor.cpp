// SPDX-License-Identifier: GPL-3.0-or-later
#include "mcp/HarnessEditor.h"

#include "Document.h"
#include "commands/EditOps.h"
#include "commands/EntityCommands.h"
#include "commands/HarnessCommands.h"
#include "model/HarnessModel.h"
#include "model/PinLabels.h"
#include "model/Queries.h"
#include "schematic/SchematicItems.h"
#include "ui/WireColors.h"

#include <QRectF>
#include <QRegularExpression>

#include <algorithm>
#include <type_traits>

namespace tbh::mcp {

using namespace Qt::StringLiterals;
using namespace tbh::app;

namespace {

constexpr double kMaxLengthMm = 1e6; // 1 km
constexpr double kMaxPosition = 1e5;

const std::vector<std::pair<QString, Gender>> kGenders{
    {u"none"_s, Gender::None}, {u"male"_s, Gender::Male}, {u"female"_s, Gender::Female}};
const std::vector<std::pair<QString, FreeEndKind>> kFreeEndKinds{{u"flying_lead"_s, FreeEndKind::FlyingLead},
                                                                {u"eyelet"_s, FreeEndKind::Eyelet},
                                                                {u"ring_terminal"_s, FreeEndKind::RingTerminal},
                                                                {u"bare"_s, FreeEndKind::Bare}};

template<typename E>
E choice(const ToolArgs &args, const char *key, const std::vector<std::pair<QString, E>> &choices, E fallback)
{
    if (!args.has(key))
        return fallback;
    const QString text = args.text(key);
    QStringList names;
    for (const auto &[name, value] : choices) {
        if (name == text)
            return value;
        names << name;
    }
    args.fail(u"\"%1\" must be one of: %2."_s.arg(QLatin1StringView(key), names.join(u", "_s)));
}

// The name the user knows an item by (besides its id).
QString nameOf(const Connector &c) { return c.label; }
QString nameOf(const Splice &s) { return s.label; }
QString nameOf(const FreeEnd &f) { return f.label; }
QString nameOf(const Wire &w) { return w.circuitId; }
QString nameOf(const Cable &c) { return c.label; }
QString nameOf(const LayoutSegment &s) { return s.label; }
QString nameOf(const LayoutNode &) { return {}; }
QString nameOf(const Note &) { return {}; }
QString nameOf(const LayoutAccessory &) { return {}; }
QString nameOf(const BomExtra &) { return {}; }

const std::vector<Connector> &itemsOf(const Harness &h, const Connector *) { return h.connectors; }
const std::vector<Splice> &itemsOf(const Harness &h, const Splice *) { return h.splices; }
const std::vector<FreeEnd> &itemsOf(const Harness &h, const FreeEnd *) { return h.freeEnds; }
const std::vector<Wire> &itemsOf(const Harness &h, const Wire *) { return h.wires; }
const std::vector<Cable> &itemsOf(const Harness &h, const Cable *) { return h.cables; }
const std::vector<LayoutSegment> &itemsOf(const Harness &h, const LayoutSegment *) { return h.layoutSegments; }
const std::vector<LayoutNode> &itemsOf(const Harness &h, const LayoutNode *) { return h.layoutNodes; }
const std::vector<Note> &itemsOf(const Harness &h, const Note *) { return h.notes; }
const std::vector<LayoutAccessory> &itemsOf(const Harness &h, const LayoutAccessory *) { return h.accessories; }
const std::vector<BomExtra> &itemsOf(const Harness &h, const BomExtra *) { return h.bomExtras; }

QSizeF connectorSize(qsizetype pins)
{
    return {ConnectorItem::kWidth, ConnectorItem::kHeaderHeight + ConnectorItem::kRowHeight * double(pins)};
}

constexpr QSizeF kPointSize(60, 40); // a splice or free end with its leads

// Pins named by a pattern ("1-12", "A1-A8, B1"); pins that keep their label keep the rest.
std::vector<Pin> pinsFor(const ToolArgs &args, const QString &pattern, const std::vector<Pin> &current)
{
    QString error;
    const auto labels = expandPinPattern(pattern, 1, false, &error);
    if (!labels)
        args.fail(u"\"pins\": "_s + error);
    std::vector<Pin> pins;
    std::vector<Pin> left = current;
    QSet<QString> seen;
    for (const QString &label : *labels) {
        if (seen.contains(label))
            args.fail(u"Pin \"%1\" is listed twice."_s.arg(label));
        seen.insert(label);
        const auto old = std::find_if(left.begin(), left.end(), [&](const Pin &p) { return p.label == label; });
        if (old != left.end()) {
            pins.push_back(*old);
            left.erase(old);
        } else {
            Pin pin;
            pin.id = newId();
            pin.label = label;
            pins.push_back(std::move(pin));
        }
    }
    return pins;
}

QString readColor(const ToolArgs &args, const char *key, const QString &fallback)
{
    if (!args.has(key))
        return fallback;
    const QString text = args.text(key);
    if (text.isEmpty())
        return {};
    const QString color = text.startsWith(u'#') ? text.toLower() : text.toUpper();
    if (!wireColor(color).isValid())
        args.fail(u"\"%1\" is not a wire color. Use #rrggbb or one of: %2."_s.arg(
            text, standardWireColorCodes().join(u", "_s)));
    return color;
}

} // namespace

HarnessEditor::HarnessEditor(Document *document)
    : m_document(document)
    , m_model(document->model())
{
}

const std::vector<std::pair<QString, HarnessEditor::Handler>> &HarnessEditor::handlers()
{
    static const std::vector<std::pair<QString, Handler>> list{
        {u"set_info"_s, &HarnessEditor::setInfo},
        {u"set_settings"_s, &HarnessEditor::setSettings},
        {u"add_connector"_s, &HarnessEditor::addConnector},
        {u"update_connector"_s, &HarnessEditor::updateConnector},
        {u"set_pins"_s, &HarnessEditor::setPins},
        {u"update_pin"_s, &HarnessEditor::updatePin},
        {u"add_splice"_s, &HarnessEditor::addSplice},
        {u"update_splice"_s, &HarnessEditor::updateSplice},
        {u"add_free_end"_s, &HarnessEditor::addFreeEnd},
        {u"update_free_end"_s, &HarnessEditor::updateFreeEnd},
        {u"add_wire"_s, &HarnessEditor::addWire},
        {u"update_wire"_s, &HarnessEditor::updateWire},
        {u"move_wire_end"_s, &HarnessEditor::moveWireEnd},
        {u"add_cable"_s, &HarnessEditor::addCable},
        {u"add_layout_point"_s, &HarnessEditor::addLayoutPoint},
        {u"add_segment"_s, &HarnessEditor::addSegment},
        {u"update_segment"_s, &HarnessEditor::updateSegment},
        {u"add_bom_line"_s, &HarnessEditor::addBomLine},
        {u"remove"_s, &HarnessEditor::remove},
    };
    return list;
}

QJsonObject HarnessEditor::operationSchema()
{
    QJsonArray names;
    for (const auto &[name, handler] : handlers())
        names.append(name);
    return {{u"type"_s, u"object"_s},
            {u"properties"_s, QJsonObject{{u"op"_s, QJsonObject{{u"type"_s, u"string"_s}, {u"enum"_s, names}}}}},
            {u"required"_s, QJsonArray{u"op"_s}}};
}

QString HarnessEditor::operationsHelp()
{
    return u"Operations (fields with ? are optional; lengths in mm):\n"
           "set_info: name?, description?, part_number?, revision?, author?\n"
           "set_settings: service_loop_percent?, wire_waste_percent?, sleeving_waste_percent?, length_rounding_mm?\n"
           "add_connector: label?, part_number?, pins? (\"1-12\", \"A1-A8, B1-B4\" or \"A, B, C\"; ranges need numbers; default: the library "
           "housing's cavities, else 1), manufacturer?, description?, gender? (none|male|female), notes?, "
           "factory?, backshell?, strain_relief?, boot? (part numbers), x?, y?, ref?\n"
           "update_connector: connector, then any field of add_connector except pins, x, y\n"
           "set_pins: connector, pins (the whole new list; pins keeping their label keep everything), "
           "allow_wire_loss? (needed if a removed pin has wires)\n"
           "update_pin: pin (\"J1:3\"), label?, circuit?, terminal?, seal?, plug? (part numbers), "
           "cavity_plug? (true: unused cavity with a plug), notes?\n"
           "add_splice: label?, part_number?, x?, y?, ref? | update_splice: splice, label?, part_number?\n"
           "add_free_end: kind (flying_lead|eyelet|ring_terminal|bare), label?, terminal?, x?, y?, ref? | "
           "update_free_end: free_end, kind?, label?, terminal?\n"
           "add_wire: from, to (\"J1:3\", a splice or a free end), gauge? (\"18 AWG\", \"0.5 mm2\"; default "
           "18 AWG), color? (BLK, RED... or #rrggbb; default BLK), stripe?, name?, wire_type? (library id), "
           "factory?, length_override_mm? (null: calculated), ref?\n"
           "update_wire: wire (circuit id such as C001), then any field of add_wire except from, to\n"
           "move_wire_end: wire, end (A|B), to\n"
           "add_cable: wires (two or more), label?, twisted? (default true), ref?\n"
           "add_layout_point: item? (connector, splice or free end; none = a branch point), x?, y?, ref?\n"
           "add_segment: from, to (layout points: the item there, a ref or an id), length_mm?, label?, "
           "sleeving? (library id), ref? | update_segment: segment, length_mm?, label?, sleeving?\n"
           "add_bom_line: description, part_number?, quantity?, unit?, notes?\n"
           "remove: items (names, ids or refs of anything). Removing a connector, splice or free end also "
           "removes its wires; the answer lists them.\n"
           "Give a new item a \"ref\" to name it in later operations of the same call."_s;
}

QJsonObject HarnessEditor::apply(const QJsonObject &operation, int index)
{
    const QString op = operation.value(u"op").toString();
    const ToolArgs args(operation, u"operations[%1] (%2)"_s.arg(index).arg(op));
    const auto &list = handlers();
    const auto it = std::find_if(list.begin(), list.end(), [&](const auto &h) { return h.first == op; });
    if (it == list.end()) {
        QStringList names;
        for (const auto &[name, handler] : list)
            names << name;
        args.fail(u"Unknown operation. Known: %1."_s.arg(names.join(u", "_s)));
    }
    args.has("op");
    QJsonObject result{{u"op"_s, op}};
    (this->*it->second)(args, result);
    args.finish();
    return result;
}

const Harness &HarnessEditor::harness() const
{
    return m_model->harness();
}

void HarnessEditor::push(std::unique_ptr<QUndoCommand> command)
{
    if (command) // null: nothing changes
        m_document->undoStack()->push(command.release());
}

void HarnessEditor::created(const ToolArgs &args, QJsonObject &result, const QString &id, const QString &label)
{
    result[u"id"] = id;
    if (!label.isEmpty())
        result[u"label"] = label;
    const QString ref = args.text("ref");
    if (ref.isEmpty())
        return;
    if (m_refs.contains(ref))
        args.fail(u"The ref \"%1\" is already used."_s.arg(ref));
    m_refs.insert(ref, id);
    result[u"ref"] = ref;
}

// ---- Finding items ----

template<typename T>
std::vector<QString> HarnessEditor::matches(const QString &name) const
{
    if (name.isEmpty())
        return {};
    const QString id = m_refs.value(name, name);
    if (m_model->find<T>(id))
        return {id};
    std::vector<QString> ids;
    for (const T &item : itemsOf(harness(), static_cast<const T *>(nullptr))) {
        bool named = nameOf(item) == name;
        if constexpr (std::is_same_v<T, FreeEnd>)
            named = named || describeFreeEnd(item) == name; // "Eyelet GND", as readings show it
        if (named)
            ids.push_back(item.id);
    }
    return ids;
}

template<typename T>
const T &HarnessEditor::item(const ToolArgs &args, const QString &name, const QString &what) const
{
    const std::vector<QString> ids = matches<T>(name);
    if (ids.empty())
        args.fail(u"There is no %1 \"%2\"."_s.arg(what, name));
    if (ids.size() > 1)
        args.fail(u"More than one %1 is called \"%2\"; use the id."_s.arg(what, name));
    return *m_model->find<T>(ids.front());
}

std::vector<PinRef> HarnessEditor::pinMatches(const QString &name) const
{
    std::vector<PinRef> found;
    // Labels may hold colons themselves: try each one.
    for (qsizetype colon = name.indexOf(u':'); colon >= 0; colon = name.indexOf(u':', colon + 1)) {
        const QString pinName = name.mid(colon + 1).trimmed();
        for (const QString &id : matches<Connector>(name.left(colon).trimmed())) {
            for (const Pin &p : m_model->find<Connector>(id)->pins) {
                if (!pinName.isEmpty() && (p.id == pinName || p.label == pinName))
                    found.push_back({id, p.id});
            }
        }
    }
    return found;
}

WireEnd HarnessEditor::wireEnd(const ToolArgs &args, const QString &name) const
{
    std::vector<WireEnd> found;
    for (const PinRef &pin : pinMatches(name))
        found.push_back(pin);
    for (const QString &id : matches<Splice>(name))
        found.push_back(SpliceRef{id});
    for (const QString &id : matches<FreeEnd>(name))
        found.push_back(FreeEndRef{id});
    if (found.empty())
        args.fail(u"\"%1\" is not a pin (write \"J1:3\"), splice or free end."_s.arg(name));
    if (found.size() > 1)
        args.fail(u"\"%1\" fits more than one place; use the id."_s.arg(name));
    return found.front();
}

QString HarnessEditor::layoutPoint(const ToolArgs &args, const QString &name) const
{
    const QString id = m_refs.value(name, name);
    if (m_model->find<LayoutNode>(id))
        return id;
    std::vector<QString> items = matches<Connector>(name);
    for (const QString &other : matches<Splice>(name))
        items.push_back(other);
    for (const QString &other : matches<FreeEnd>(name))
        items.push_back(other);
    if (items.empty())
        args.fail(u"\"%1\" is not a layout point."_s.arg(name));
    if (items.size() > 1)
        args.fail(u"More than one item is called \"%1\"; use the id."_s.arg(name));
    for (const LayoutNode &n : harness().layoutNodes) {
        if (n.refId == items.front()
            || std::find(n.sharedRefIds.begin(), n.sharedRefIds.end(), items.front()) != n.sharedRefIds.end())
            return n.id;
    }
    args.fail(u"\"%1\" is not in the layout yet; use add_layout_point first."_s.arg(name));
}

void HarnessEditor::checkLabel(const ToolArgs &args, const QString &label, const QString &ownId) const
{
    if (label.isEmpty())
        args.fail(u"\"label\" must not be empty."_s);
    const auto taken = [&](const auto &items) {
        return std::any_of(items.begin(), items.end(),
                           [&](const auto &i) { return i.label == label && i.id != ownId; });
    };
    if (taken(harness().connectors) || taken(harness().splices))
        args.fail(u"The label \"%1\" is already used."_s.arg(label));
}

QString HarnessEditor::freeLabel(const QString &prefix) const
{
    QSet<QString> used;
    for (const Connector &c : harness().connectors)
        used.insert(c.label);
    for (const Splice &s : harness().splices)
        used.insert(s.label);
    int n = 1;
    while (used.contains(prefix + QString::number(n)))
        ++n;
    return prefix + QString::number(n);
}

QPointF HarnessEditor::schematicPosition(const ToolArgs &args, const QSizeF &size) const
{
    const auto x = args.number("x", -kMaxPosition, kMaxPosition);
    const auto y = args.number("y", -kMaxPosition, kMaxPosition);
    if (x.has_value() != y.has_value())
        args.fail(u"Give both \"x\" and \"y\", or neither."_s);
    if (x)
        return {*x, *y};
    std::vector<QRectF> taken;
    const Schematic &schematic = harness().schematic;
    const QString sheet = schematic.sheets.front().id;
    const auto add = [&](const QString &id, const QSizeF &s, const QPointF &offset) {
        if (const auto at = schematic.positionOn(id, sheet))
            taken.emplace_back(*at + offset, s);
    };
    // A connector's position is its top left corner, a splice's or free end's its middle.
    const QPointF middle(-kPointSize.width() / 2, -kPointSize.height() / 2);
    for (const Connector &c : harness().connectors)
        add(c.id, connectorSize(qsizetype(c.pins.size())), {});
    for (const Splice &s : harness().splices)
        add(s.id, kPointSize, middle);
    for (const FreeEnd &f : harness().freeEnds)
        add(f.id, kPointSize, middle);
    QPointF origin;
    if (!taken.empty()) {
        QRectF all = taken.front();
        for (const QRectF &r : taken)
            all = all.united(r);
        origin = QPointF(std::floor(all.left() / 20) * 20, std::floor(all.top() / 20) * 20);
    }
    // Columns 1200 high, with room for wires between them.
    for (int column = 0;; ++column) {
        for (int row = 0; row == 0 || row * 20 + size.height() <= 1200; ++row) {
            const QPointF at = origin + QPointF(column * 460, row * 20);
            const QRectF area = QRectF(at, size).adjusted(-60, -20, 60, 20);
            if (std::none_of(taken.begin(), taken.end(), [&](const QRectF &r) { return r.intersects(area); }))
                return size == kPointSize ? at - middle : at;
        }
    }
}

QPointF HarnessEditor::layoutPosition(const ToolArgs &args) const
{
    const auto x = args.number("x", -kMaxPosition, kMaxPosition);
    const auto y = args.number("y", -kMaxPosition, kMaxPosition);
    if (x.has_value() != y.has_value())
        args.fail(u"Give both \"x\" and \"y\", or neither."_s);
    if (x)
        return {*x, *y};
    const auto &nodes = harness().layoutNodes;
    for (int n = 0;; ++n) {
        const QPointF at(200.0 * (n % 6), 160.0 * (n / 6)); // rows of six
        if (std::none_of(nodes.begin(), nodes.end(), [&](const LayoutNode &node) {
                const QPointF d = node.position - at;
                return std::abs(d.x()) < 80 && std::abs(d.y()) < 80;
            }))
            return at;
    }
}

// ---- Operations ----

void HarnessEditor::setInfo(const ToolArgs &args, QJsonObject &)
{
    HarnessInfo info = harness().info;
    info.name = args.text("name", info.name);
    info.description = args.text("description", info.description);
    info.partNumber = args.text("part_number", info.partNumber);
    info.revision = args.text("revision", info.revision);
    info.author = args.text("author", info.author);
    push(std::make_unique<SetHarnessInfoCommand>(m_model, info));
}

void HarnessEditor::setSettings(const ToolArgs &args, QJsonObject &)
{
    Settings s = harness().settings;
    s.serviceLoopPercent = args.number("service_loop_percent", 0, 500).value_or(s.serviceLoopPercent);
    s.wasteFactorWirePercent = args.number("wire_waste_percent", 0, 500).value_or(s.wasteFactorWirePercent);
    s.wasteFactorSleevingPercent =
        args.number("sleeving_waste_percent", 0, 500).value_or(s.wasteFactorSleevingPercent);
    s.lengthRoundingIncrementMm = args.number("length_rounding_mm", 0, 1000).value_or(s.lengthRoundingIncrementMm);
    push(std::make_unique<SetHarnessSettingsCommand>(m_model, s));
}

// The fields add_connector and update_connector share. A library part number fills in what
// the library knows, as picking a housing in Properties does.
void HarnessEditor::readConnector(const ToolArgs &args, Connector &c) const
{
    if (args.has("part_number")) {
        c.partNumber = args.text("part_number");
        if (const ConnectorPart *housing = m_model->library().connectorPart(c.partNumber)) {
            if (!housing->manufacturer.isEmpty())
                c.manufacturer = housing->manufacturer;
            QStringList description{housing->family, housing->description};
            description.removeAll(QString());
            if (!description.isEmpty())
                c.description = description.join(u", "_s);
            if (housing->gender != Gender::None)
                c.gender = housing->gender;
        }
    }
    c.manufacturer = args.text("manufacturer", c.manufacturer);
    c.description = args.text("description", c.description);
    c.gender = choice(args, "gender", kGenders, c.gender);
    c.notes = args.text("notes", c.notes);
    c.factory = args.flag("factory", c.factory);
    c.backshellPartNumber = args.text("backshell", c.backshellPartNumber);
    c.strainReliefPartNumber = args.text("strain_relief", c.strainReliefPartNumber);
    c.bootPartNumber = args.text("boot", c.bootPartNumber);
}

void HarnessEditor::addConnector(const ToolArgs &args, QJsonObject &result)
{
    Connector c;
    c.id = newId();
    c.label = args.text("label", freeLabel(u"J"_s));
    checkLabel(args, c.label, c.id);
    readConnector(args, c);
    const ConnectorPart *housing = m_model->library().connectorPart(c.partNumber);
    if (args.has("pins")) {
        c.pins = pinsFor(args, args.requiredText("pins"), {});
    } else {
        c.pins = resizedPins({}, housing ? std::max(1, int(housing->cavityLabels.size())) : 1);
        for (size_t i = 0; housing && i < size_t(housing->cavityLabels.size()); ++i)
            c.pins[i].label = housing->cavityLabels[qsizetype(i)];
    }
    SchematicPlacement placement;
    placement.position = schematicPosition(args, connectorSize(qsizetype(c.pins.size())));
    const QString id = c.id;
    const QString label = c.label;
    result[u"pins"] = int(c.pins.size());
    result[u"in_library"] = housing != nullptr;
    push(std::make_unique<AddEntityCommand<Connector>>(m_model, std::move(c), Placements{{id, placement}}, QString()));
    created(args, result, id, label);
}

void HarnessEditor::updateConnector(const ToolArgs &args, QJsonObject &)
{
    Connector c = item<Connector>(args, args.requiredText("connector"), u"connector"_s);
    if (args.has("label")) {
        c.label = args.text("label");
        checkLabel(args, c.label, c.id);
    }
    readConnector(args, c);
    push(app::updateConnector(m_model, c, QString()));
}

void HarnessEditor::setPins(const ToolArgs &args, QJsonObject &result)
{
    const Connector c = item<Connector>(args, args.requiredText("connector"), u"connector"_s);
    std::vector<Pin> pins = pinsFor(args, args.requiredText("pins"), c.pins);
    const std::vector<QString> lost = wiresLostByPinChange(harness(), c, pins);
    QJsonArray removed;
    for (const QString &id : lost)
        removed.append(m_model->find<Wire>(id)->circuitId);
    if (!args.flag("allow_wire_loss") && !lost.empty())
        args.fail(u"This would delete %1 wire(s) on pins that go away. Set \"allow_wire_loss\" to true if the "
                  "user wants that."_s.arg(lost.size()));
    if (!removed.isEmpty())
        result[u"removed_wires"] = removed;
    result[u"pins"] = int(pins.size());
    push(setConnectorPins(m_model, c.id, std::move(pins), QString()));
}

void HarnessEditor::updatePin(const ToolArgs &args, QJsonObject &)
{
    const QString name = args.requiredText("pin");
    const std::vector<PinRef> found = pinMatches(name);
    if (found.size() != 1)
        args.fail(found.empty() ? u"There is no pin \"%1\" (write \"J1:3\")."_s.arg(name)
                                : u"\"%1\" fits more than one pin; use ids."_s.arg(name));
    Connector c = *m_model->find<Connector>(found.front().connectorId);
    Pin &pin = *std::find_if(c.pins.begin(), c.pins.end(), [&](const Pin &p) { return p.id == found.front().pinId; });
    if (args.has("label")) {
        const QString label = args.requiredText("label");
        for (const Pin &p : c.pins) {
            if (p.id != pin.id && p.label == label)
                args.fail(u"Pin \"%1\" is already there."_s.arg(label));
        }
        pin.label = label;
    }
    pin.circuitText = args.text("circuit", pin.circuitText);
    pin.terminalPartNumber = args.text("terminal", pin.terminalPartNumber);
    pin.sealPartNumber = args.text("seal", pin.sealPartNumber);
    pin.isCavityPlug = args.flag("cavity_plug", pin.isCavityPlug);
    pin.plugPartNumber = args.text("plug", pin.plugPartNumber);
    if (!pin.isCavityPlug) {
        if (args.has("plug") && !pin.plugPartNumber.isEmpty())
            args.fail(u"A plug needs \"cavity_plug\": true."_s);
        pin.plugPartNumber.clear();
    }
    pin.notes = args.text("notes", pin.notes);
    push(app::updateConnector(m_model, c, QString()));
}

void HarnessEditor::addSplice(const ToolArgs &args, QJsonObject &result)
{
    Splice s;
    s.id = newId();
    s.label = args.text("label", freeLabel(u"S"_s));
    checkLabel(args, s.label, s.id);
    s.partNumber = args.text("part_number");
    SchematicPlacement placement;
    placement.position = schematicPosition(args, kPointSize);
    const QString id = s.id;
    const QString label = s.label;
    push(std::make_unique<AddEntityCommand<Splice>>(m_model, std::move(s), Placements{{id, placement}}, QString()));
    created(args, result, id, label);
}

void HarnessEditor::updateSplice(const ToolArgs &args, QJsonObject &)
{
    Splice s = item<Splice>(args, args.requiredText("splice"), u"splice"_s);
    if (args.has("label")) {
        s.label = args.text("label");
        checkLabel(args, s.label, s.id);
    }
    s.partNumber = args.text("part_number", s.partNumber);
    push(std::make_unique<UpdateEntityCommand<Splice>>(m_model, std::move(s), QString()));
}

void HarnessEditor::addFreeEnd(const ToolArgs &args, QJsonObject &result)
{
    FreeEnd f;
    f.id = newId();
    args.requiredText("kind");
    f.kind = choice(args, "kind", kFreeEndKinds, f.kind);
    f.label = args.text("label");
    f.terminalPartNumber = args.text("terminal");
    SchematicPlacement placement;
    placement.position = schematicPosition(args, kPointSize);
    const QString id = f.id;
    const QString label = f.label;
    push(std::make_unique<AddEntityCommand<FreeEnd>>(m_model, std::move(f), Placements{{id, placement}}, QString()));
    created(args, result, id, label);
}

void HarnessEditor::updateFreeEnd(const ToolArgs &args, QJsonObject &)
{
    FreeEnd f = item<FreeEnd>(args, args.requiredText("free_end"), u"free end"_s);
    if (args.has("kind") && f.kind == FreeEndKind::Cut)
        args.fail(u"A cut end's kind cannot be changed."_s);
    f.kind = choice(args, "kind", kFreeEndKinds, f.kind);
    f.label = args.text("label", f.label);
    f.terminalPartNumber = args.text("terminal", f.terminalPartNumber);
    push(app::updateFreeEnd(m_model, f, QString()));
}

void HarnessEditor::readWire(const ToolArgs &args, Wire &w) const
{
    if (args.has("gauge")) {
        const auto gauge = parseGauge(args.text("gauge"));
        if (!gauge)
            args.fail(u"\"gauge\" must be like \"18 AWG\" or \"0.5 mm2\"."_s);
        w.gauge = *gauge;
    }
    w.baseColor = readColor(args, "color", w.baseColor);
    if (w.baseColor.isEmpty())
        args.fail(u"\"color\" must not be empty."_s);
    w.stripeColor = readColor(args, "stripe", w.stripeColor);
    w.name = args.text("name", w.name);
    if (args.has("wire_type")) {
        w.wireTypeId = args.text("wire_type");
        if (!w.wireTypeId.isEmpty() && !m_model->library().wireType(w.wireTypeId))
            args.fail(u"There is no wire type with the id \"%1\"; see search_parts."_s.arg(w.wireTypeId));
    }
    w.factory = args.flag("factory", w.factory);
    if (args.has("length_override_mm")) {
        if (w.premade.isSet())
            args.fail(u"This wire comes with a pre-made part; its length is fixed."_s);
        w.lengthOverrideMm = args.number("length_override_mm", 0.1, kMaxLengthMm);
    }
}

void HarnessEditor::addWire(const ToolArgs &args, QJsonObject &result)
{
    Wire w;
    w.id = newId();
    w.baseColor = u"BLK"_s;
    w.gauge = Gauge{18, GaugeSystem::Awg};
    w.endA = wireEnd(args, args.requiredText("from"));
    w.endB = wireEnd(args, args.requiredText("to"));
    if (w.endA == w.endB)
        args.fail(u"Both ends are at the same place."_s);
    readWire(args, w);
    const QString id = w.id;
    push(app::addWire(m_model, std::move(w), {}, QString()));
    created(args, result, id);
    result[u"circuit_id"] = m_model->find<Wire>(id)->circuitId;
}

void HarnessEditor::updateWire(const ToolArgs &args, QJsonObject &)
{
    Wire w = item<Wire>(args, args.requiredText("wire"), u"wire"_s);
    readWire(args, w);
    push(updateWires(m_model, {w}, QString()));
}

void HarnessEditor::moveWireEnd(const ToolArgs &args, QJsonObject &)
{
    const Wire w = item<Wire>(args, args.requiredText("wire"), u"wire"_s);
    const bool endB = choice<bool>(args, "end", {{u"A"_s, false}, {u"B"_s, true}}, false);
    args.requiredText("end");
    const WireEnd to = wireEnd(args, args.requiredText("to"));
    if (to == (endB ? w.endA : w.endB))
        args.fail(u"Both ends would be at the same place."_s);
    push(setWireEnd(m_model, w.id, endB, to));
}

void HarnessEditor::addCable(const ToolArgs &args, QJsonObject &result)
{
    std::vector<QString> wires;
    for (const QString &name : args.texts("wires")) {
        const QString id = item<Wire>(args, name, u"wire"_s).id;
        if (std::find(wires.begin(), wires.end(), id) == wires.end())
            wires.push_back(id);
    }
    const QString label = args.text("label", nextCableLabel(harness()));
    QString id;
    auto command = makeCable(m_model, wires, label, &id);
    if (!command)
        args.fail(u"A cable needs two or more wires that are not a shield."_s);
    push(std::move(command));
    if (!args.flag("twisted", true)) {
        Cable cable = *m_model->find<Cable>(id);
        cable.twisted = false;
        push(std::make_unique<UpdateEntityCommand<Cable>>(m_model, std::move(cable), QString()));
    }
    created(args, result, id, label);
}

void HarnessEditor::addLayoutPoint(const ToolArgs &args, QJsonObject &result)
{
    LayoutNode node;
    node.id = newId();
    const QString name = args.text("item");
    if (args.has("item")) {
        const std::vector<QString> connectors = matches<Connector>(name);
        const std::vector<QString> splices = matches<Splice>(name);
        const std::vector<QString> freeEnds = matches<FreeEnd>(name);
        if (connectors.size() + splices.size() + freeEnds.size() != 1)
            args.fail(u"\"%1\" must name one connector, splice or free end."_s.arg(name));
        if (!connectors.empty()) {
            node.type = LayoutNodeType::Connector;
            node.refId = connectors.front();
        } else if (!splices.empty()) {
            node.type = LayoutNodeType::Splice;
            node.refId = splices.front();
        } else {
            const FreeEnd *end = m_model->find<FreeEnd>(freeEnds.front());
            if (end->kind == FreeEndKind::Cut)
                args.fail(u"Place cut ends in the program."_s);
            node.type = layoutNodeTypeFor(end->kind);
            node.refId = end->id;
        }
        for (const LayoutNode &n : harness().layoutNodes) {
            if (n.refId == node.refId
                || std::find(n.sharedRefIds.begin(), n.sharedRefIds.end(), node.refId) != n.sharedRefIds.end())
                args.fail(u"\"%1\" is already in the layout."_s.arg(name));
        }
    }
    node.position = layoutPosition(args);
    const QString id = node.id;
    push(std::make_unique<AddEntityCommand<LayoutNode>>(m_model, std::move(node), Placements{}, QString()));
    created(args, result, id, name);
}

void HarnessEditor::readSegment(const ToolArgs &args, LayoutSegment &s) const
{
    s.lengthMm = args.number("length_mm", 0, kMaxLengthMm).value_or(s.lengthMm);
    s.label = args.text("label", s.label);
    if (args.has("sleeving")) {
        s.sleevingId = args.text("sleeving");
        if (!s.sleevingId.isEmpty() && !m_model->library().sleeving(s.sleevingId))
            args.fail(u"There is no sleeving with the id \"%1\"; see search_parts."_s.arg(s.sleevingId));
    }
}

void HarnessEditor::addSegment(const ToolArgs &args, QJsonObject &result)
{
    LayoutSegment s;
    s.id = newId();
    s.nodeA = layoutPoint(args, args.requiredText("from"));
    s.nodeB = layoutPoint(args, args.requiredText("to"));
    if (s.nodeA == s.nodeB)
        args.fail(u"Both ends are the same point."_s);
    for (const LayoutSegment &other : harness().layoutSegments) {
        if ((other.nodeA == s.nodeA && other.nodeB == s.nodeB) || (other.nodeA == s.nodeB && other.nodeB == s.nodeA))
            args.fail(u"These points are already joined by a segment (id %1)."_s.arg(other.id));
    }
    readSegment(args, s);
    const QString id = s.id;
    const QString label = s.label;
    push(std::make_unique<AddEntityCommand<LayoutSegment>>(m_model, std::move(s), Placements{}, QString()));
    created(args, result, id, label);
}

void HarnessEditor::updateSegment(const ToolArgs &args, QJsonObject &)
{
    LayoutSegment s = item<LayoutSegment>(args, args.requiredText("segment"), u"layout segment"_s);
    readSegment(args, s);
    push(std::make_unique<UpdateEntityCommand<LayoutSegment>>(m_model, std::move(s), QString()));
}

void HarnessEditor::addBomLine(const ToolArgs &args, QJsonObject &result)
{
    BomExtra extra;
    extra.id = newId();
    extra.description = args.requiredText("description");
    extra.partNumber = args.text("part_number");
    extra.quantity = args.number("quantity", 0, 1e6).value_or(1);
    extra.unit = args.text("unit", u"ea"_s);
    extra.notes = args.text("notes");
    const QString id = extra.id;
    push(std::make_unique<AddEntityCommand<BomExtra>>(m_model, std::move(extra), Placements{}, QString()));
    created(args, result, id);
}

void HarnessEditor::remove(const ToolArgs &args, QJsonObject &result)
{
    QSet<QString> connectors, splices, freeEnds, wires, cables, notes, nodes, segments, accessories, extras;
    const QStringList names = args.texts("items");
    if (names.isEmpty())
        args.fail(u"\"items\" is required."_s);
    for (const QString &name : names) {
        qsizetype found = 0;
        const auto collect = [&](const std::vector<QString> &ids, QSet<QString> &into) {
            found += qsizetype(ids.size());
            into += QSet<QString>(ids.begin(), ids.end());
        };
        collect(matches<Connector>(name), connectors);
        collect(matches<Splice>(name), splices);
        collect(matches<FreeEnd>(name), freeEnds);
        collect(matches<Wire>(name), wires);
        collect(matches<Cable>(name), cables);
        collect(matches<Note>(name), notes);
        collect(matches<LayoutNode>(name), nodes);
        collect(matches<LayoutSegment>(name), segments);
        collect(matches<LayoutAccessory>(name), accessories);
        collect(matches<BomExtra>(name), extras);
        if (found == 0)
            args.fail(u"There is nothing called \"%1\"."_s.arg(name));
        if (found > 1)
            args.fail(u"\"%1\" fits more than one item; use the id."_s.arg(name));
    }
    QJsonArray alsoRemoved;
    for (const QString &id : wiresRemovedWith(harness(), connectors, splices, freeEnds, wires)) {
        if (!wires.contains(id))
            alsoRemoved.append(describeWire(harness(), *m_model->find<Wire>(id)));
    }
    if (!alsoRemoved.isEmpty())
        result[u"also_removed_wires"] = alsoRemoved;
    // Layout first: notes and accessories there may hang on what goes.
    if (!nodes.isEmpty() || !segments.isEmpty() || !accessories.isEmpty())
        push(removeLayoutItems(m_model, nodes, segments, {}, accessories));
    if (!connectors.isEmpty() || !splices.isEmpty() || !freeEnds.isEmpty() || !wires.isEmpty() || !notes.isEmpty()
        || !cables.isEmpty())
        push(removeItems(m_model, connectors, splices, freeEnds, wires, notes, cables));
    for (const QString &id : std::as_const(extras))
        push(std::make_unique<RemoveEntityCommand<BomExtra>>(m_model, id, QString()));
    result[u"removed"] = names.size();
}

} // namespace tbh::mcp
