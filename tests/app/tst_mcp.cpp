// SPDX-License-Identifier: GPL-3.0-or-later
// The MCP server: the messages, reading, editing with a backup, and what it must refuse.
#include "io/TbhFile.h"
#include "mcp/McpServer.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <cstdio>

using namespace tbh;
using namespace tbh::mcp;
using namespace Qt::StringLiterals;

namespace {

QJsonObject json(const char *text)
{
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(text, &error);
    if (error.error != QJsonParseError::NoError)
        qFatal("Bad JSON in the test: %s", text);
    return doc.object();
}

QByteArray request(const QString &method, const QJsonObject &params, int id = 1)
{
    return QJsonDocument(QJsonObject{{u"jsonrpc"_s, u"2.0"_s}, {u"id"_s, id}, {u"method"_s, method}, {u"params"_s, params}})
        .toJson(QJsonDocument::Compact);
}

QByteArray contents(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

} // namespace

class TestMcp : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<HarnessTools> m_tools;

    QString path(const QString &name) const { return QDir(m_dir->path()).canonicalPath() + u'/' + name; }

    // The message of the ToolError, or empty when the call worked.
    QString refusal(const QString &tool, const QJsonObject &arguments) const
    {
        try {
            m_tools->call(tool, arguments);
        } catch (const ToolError &e) {
            return e.message.isEmpty() ? u"(no message)"_s : e.message;
        }
        return {};
    }

    QString version(const QString &file) const
    {
        return call(u"get_harness"_s, {{u"file"_s, file}, {u"sections"_s, QJsonArray{u"info"_s}}})
            .value(u"version")
            .toString();
    }

    // A call that must work. An error it gives is written out: the exception alone would only
    // show as a crash.
    QJsonObject call(const QString &tool, const QJsonObject &arguments) const
    {
        try {
            return m_tools->call(tool, arguments);
        } catch (const ToolError &e) {
            std::fprintf(stderr, "%s: %s\n", qPrintable(tool), qPrintable(e.message));
            throw;
        }
    }

    QJsonObject edit(const QString &file, const char *operations, QJsonObject more = {}) const
    {
        more[u"file"] = file;
        more[u"version"] = version(file);
        more[u"operations"] = json(operations).value(u"ops");
        return call(u"edit_harness"_s, more);
    }

    QString editRefusal(const QString &file, const char *operations) const
    {
        return refusal(u"edit_harness"_s, {{u"file"_s, file},
                                           {u"version"_s, version(file)},
                                           {u"operations"_s, json(operations).value(u"ops")}});
    }

    // J1 (3 pins) and J2 (2 pins) joined over a branch point: 300 + 200 mm.
    void makeSample() const
    {
        call(u"create_harness"_s, {{u"file"_s, u"a.tbh"_s}, {u"name"_s, u"Test"_s}, {u"units"_s, u"mm"_s}});
        edit(u"a.tbh"_s, R"({"ops": [
            {"op": "add_connector", "label": "J1", "pins": "1-3"},
            {"op": "add_connector", "pins": "A, B", "ref": "sensor"},
            {"op": "update_pin", "pin": "J1:1", "circuit": "5V", "terminal": "T-1"},
            {"op": "add_wire", "from": "J1:1", "to": "sensor:A", "color": "red", "gauge": "0.5 mm2"},
            {"op": "add_layout_point", "item": "J1"},
            {"op": "add_layout_point", "item": "sensor"},
            {"op": "add_layout_point", "ref": "fork"},
            {"op": "add_segment", "from": "J1", "to": "fork", "length_mm": 300, "label": "trunk"},
            {"op": "add_segment", "from": "fork", "to": "J2", "length_mm": 200}
        ]})");
    }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(u"tbh-tests"_s);
        QCoreApplication::setApplicationName(u"tst_mcp"_s);
    }

    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(QDir(m_dir->path()).mkpath(u"allowed"_s));
        m_tools = std::make_unique<HarnessTools>(QStringList{path(u"allowed"_s)});
    }

    void messages()
    {
        Server server(*m_tools);
        const auto answer = [&](const QByteArray &message) { return json(server.handle(message).constData()); };

        QJsonObject result =
            answer(request(u"initialize"_s, {{u"protocolVersion"_s, u"2025-06-18"_s}})).value(u"result").toObject();
        QCOMPARE(result.value(u"protocolVersion").toString(), u"2025-06-18"_s);
        QVERIFY(result.value(u"capabilities").toObject().contains(u"tools"));
        // A revision it does not know: it offers its newest.
        result = answer(request(u"initialize"_s, {{u"protocolVersion"_s, u"2099-01-01"_s}})).value(u"result").toObject();
        QCOMPARE(result.value(u"protocolVersion").toString(), u"2025-11-25"_s);

        QVERIFY(server.handle(R"({"jsonrpc":"2.0","method":"notifications/initialized"})").isEmpty());
        QCOMPARE(answer(request(u"ping"_s, {}, 7)).value(u"id").toInt(), 7);
        QCOMPARE(answer("{nonsense").value(u"error").toObject().value(u"code").toInt(), -32700);
        QCOMPARE(answer("[]").value(u"error").toObject().value(u"code").toInt(), -32600);
        // Newer clients probe with this and fall back to initialize on an error.
        QCOMPARE(answer(request(u"server/discover"_s, {})).value(u"error").toObject().value(u"code").toInt(), -32601);
        QCOMPARE(answer(request(u"tools/call"_s, {{u"name"_s, u"nope"_s}})).value(u"error").toObject().value(u"code").toInt(),
                 -32602);

        const QJsonArray tools = answer(request(u"tools/list"_s, {})).value(u"result").toObject().value(u"tools").toArray();
        QCOMPARE(tools.size(), 8);
        for (const QJsonValue &tool : tools)
            QCOMPARE(tool[u"inputSchema"][u"type"].toString(), u"object"_s);

        // A refused call is a result the assistant reads, not a protocol error.
        result = answer(request(u"tools/call"_s, {{u"name"_s, u"get_bom"_s},
                                                  {u"arguments"_s, QJsonObject{{u"file"_s, u"none.tbh"_s}}}}))
                     .value(u"result")
                     .toObject();
        QCOMPARE(result.value(u"isError").toBool(), true);
        QVERIFY(result.value(u"content")[0][u"text"].toString().contains(u"none.tbh"));
    }

    void reading()
    {
        makeSample();
        QCOMPARE(call(u"list_harnesses"_s, {}).value(u"files").toArray().size(), 1); // not the backup

        const QJsonObject harness = call(u"get_harness"_s, {{u"file"_s, u"a.tbh"_s}});
        QCOMPARE(harness.value(u"connectors").toArray().size(), 2);
        const QJsonValue j1 = harness.value(u"connectors")[0];
        QCOMPARE(j1[u"pin_count"].toInt(), 3);
        QCOMPARE(j1[u"pins"].toArray().size(), 1); // the empty ones are left out
        QCOMPARE(j1[u"pins"][0][u"wires"][0].toString(), u"C001"_s);
        // Circuit text filled across the wire, as in the program.
        QCOMPARE(harness.value(u"connectors")[1][u"pins"][0][u"circuit"].toString(), u"5V"_s);
        QCOMPARE(harness.value(u"wires")[0][u"color"].toString(), u"RED"_s);

        // 300 + 200 = 500; no allowances, no service loop; rounded to 1 mm.
        QJsonValue wire = call(u"get_wire_lengths"_s, {{u"file"_s, u"a.tbh"_s}}).value(u"wires")[0];
        QCOMPARE(wire[u"cut_mm"].toDouble(), 500.0);
        // 10 % service loop: 500 * 1.1 = 550.
        edit(u"a.tbh"_s, R"({"ops": [{"op": "set_settings", "service_loop_percent": 10}]})");
        wire = call(u"get_wire_lengths"_s, {{u"file"_s, u"a.tbh"_s}}).value(u"wires")[0];
        QCOMPARE(wire[u"cut_mm"].toDouble(), 550.0);

        const QJsonObject bom = call(u"get_bom"_s, {{u"file"_s, u"a.tbh"_s}});
        QCOMPARE(bom.value(u"sections").toObject().value(u"cut-list").toArray().size(), 2); // header + 1 wire
        QCOMPARE(call(u"get_problems"_s, {{u"file"_s, u"a.tbh"_s}}).value(u"problems").toArray().size(), 0);

        const QJsonObject parts = call(u"search_parts"_s, {{u"query"_s, u"dt06 2s"_s}, {u"limit"_s, 1}});
        QVERIFY(parts.value(u"found").toInt() >= 1);
        QCOMPARE(parts.value(u"parts").toArray().size(), 1);
    }

    void libraryHousing()
    {
        makeSample();
        const QJsonObject result =
            edit(u"a.tbh"_s, R"({"ops": [{"op": "add_connector", "label": "X", "part_number": "DT06-2S"}]})");
        QCOMPARE(result.value(u"operations")[0][u"in_library"].toBool(), true);
        QCOMPARE(result.value(u"operations")[0][u"pins"].toInt(), 2);
        // The part is saved with the harness, so it opens the same elsewhere.
        QString error;
        QVERIFY(io::readTbhFile(path(u"allowed/a.tbh"_s), &error)->library.connectorPart(u"DT06-2S"_s));
    }

    void editMakesABackup()
    {
        makeSample();
        const QString file = path(u"allowed/a.tbh"_s);
        const QByteArray before = contents(file);
        const QJsonObject result = edit(u"a.tbh"_s, R"({"ops": [{"op": "set_info", "name": "Renamed"}]})");
        QCOMPARE(contents(QDir::fromNativeSeparators(result.value(u"backup").toString())), before);
        QString error;
        QCOMPARE(io::readTbhFile(file, &error)->info.name, u"Renamed"_s);
        QCOMPARE(result.value(u"version").toString(), version(u"a.tbh"_s));
    }

    void allOrNothing()
    {
        makeSample();
        const QByteArray before = contents(path(u"allowed/a.tbh"_s));
        const QString why = editRefusal(u"a.tbh"_s, R"({"ops": [
            {"op": "set_info", "name": "Half"}, {"op": "add_wire", "from": "J1:2", "to": "J9:1"}]})");
        QVERIFY2(why.contains(u"operations[1] (add_wire)") && why.contains(u"J9:1"), qPrintable(why));
        QCOMPARE(contents(path(u"allowed/a.tbh"_s)), before);

        QCOMPARE(edit(u"a.tbh"_s, R"({"ops": [{"op": "set_info", "name": "Try"}]})", {{u"dry_run"_s, true}})
                     .value(u"saved")
                     .toBool(),
                 false);
        QCOMPARE(contents(path(u"allowed/a.tbh"_s)), before);

        edit(u"a.tbh"_s, R"({"ops": [{"op": "set_info", "name": "Copy"}]})", {{u"save_as"_s, u"b.tbh"_s}});
        QCOMPARE(contents(path(u"allowed/a.tbh"_s)), before);
        QVERIFY(QFile::exists(path(u"allowed/b.tbh"_s)));
    }

    void oldVersionIsRefused()
    {
        makeSample();
        const QString old = version(u"a.tbh"_s);
        edit(u"a.tbh"_s, R"({"ops": [{"op": "set_info", "name": "Theirs"}]})");
        const QByteArray before = contents(path(u"allowed/a.tbh"_s));
        QVERIFY(refusal(u"edit_harness"_s, {{u"file"_s, u"a.tbh"_s},
                                            {u"version"_s, old},
                                            {u"operations"_s, QJsonArray{json(R"({"op": "set_info", "name": "Mine"})")}}})
                    .contains(u"changed since"));
        QCOMPARE(contents(path(u"allowed/a.tbh"_s)), before);
    }

    void everyOperation()
    {
        makeSample();
        QJsonObject result = edit(u"a.tbh"_s, R"({"ops": [
            {"op": "update_connector", "connector": "J2", "label": "SENSOR", "gender": "female", "notes": "n"},
            {"op": "set_pins", "connector": "SENSOR", "pins": "A, B, C"},
            {"op": "add_splice", "part_number": "SPL"},
            {"op": "update_splice", "splice": "S1", "label": "S5"},
            {"op": "add_free_end", "kind": "eyelet", "label": "GND", "ref": "gnd"},
            {"op": "update_free_end", "free_end": "GND", "kind": "ring_terminal", "terminal": "R-6"},
            {"op": "add_wire", "from": "J1:2", "to": "S5", "ref": "w"},
            {"op": "add_wire", "from": "S5", "to": "Ring terminal GND", "stripe": "WHT", "length_override_mm": 120},
            {"op": "update_wire", "wire": "w", "color": "lt grn", "gauge": "20 AWG", "name": "Ground"},
            {"op": "move_wire_end", "wire": "w", "end": "A", "to": "J1:3"},
            {"op": "add_cable", "wires": ["C001", "C002"], "label": "CAN"},
            {"op": "update_segment", "segment": "trunk", "length_mm": 350},
            {"op": "add_bom_line", "description": "Tape", "quantity": 2, "unit": "roll"}
        ]})");
        QCOMPARE(result.value(u"operations").toArray().size(), 13);
        QString error;
        auto h = io::readTbhFile(path(u"allowed/a.tbh"_s), &error);
        QVERIFY2(h, qPrintable(error));
        QCOMPARE(h->connectors[1].label, u"SENSOR"_s);
        QCOMPARE(h->connectors[1].pins.size(), size_t(3));
        QCOMPARE(h->wires.size(), size_t(3)); // the wire on A stayed
        QCOMPARE(std::get<PinRef>(h->wires[1].endA).pinId, h->connectors[0].pins[2].id);
        QCOMPARE(h->wires[1].baseColor, u"LT GRN"_s);
        QCOMPARE(h->freeEnds[0].kind, FreeEndKind::RingTerminal);
        QCOMPARE(h->cables[0].wireIds.size(), size_t(2));
        QCOMPARE(h->layoutSegments[0].lengthMm, 350.0);
        QCOMPARE(h->bomExtras[0].quantity, 2.0);
        // Everything new has its own place on the schematic.
        std::vector<QPointF> places;
        for (const auto &[key, placement] : h->schematic.placements) {
            QVERIFY(std::find(places.begin(), places.end(), placement.position) == places.end());
            places.push_back(placement.position);
        }
        QCOMPARE(places.size(), size_t(4));

        // Removing the splice takes both of its wires, and says so; the cable is left with one.
        result = edit(u"a.tbh"_s, R"({"ops": [{"op": "remove", "items": ["S5", "trunk"]}]})");
        QCOMPARE(result.value(u"operations")[0][u"also_removed_wires"].toArray().size(), 2);
        h = io::readTbhFile(path(u"allowed/a.tbh"_s), &error);
        QCOMPARE(h->wires.size(), size_t(1));
        QCOMPARE(h->cables.size(), size_t(0));
        QCOMPARE(h->layoutSegments.size(), size_t(1));
    }

    void badOperations_data()
    {
        QTest::addColumn<QByteArray>("operation");
        QTest::addColumn<QString>("reason");
        const auto row = [](const char *name, const char *op, const char *reason) {
            QTest::newRow(name) << QByteArray("{\"ops\": [") + op + "]}" << QString::fromLatin1(reason);
        };
        row("unknown", R"({"op": "explode"})", "Unknown operation");
        row("misspelled field", R"({"op": "set_info", "nmae": "x"})", "nmae");
        row("wrong type", R"({"op": "set_info", "name": 5})", "must be text");
        row("label taken", R"({"op": "add_connector", "label": "J1"})", "already used");
        row("pin loss", R"({"op": "set_pins", "connector": "J1", "pins": "2-3"})", "allow_wire_loss");
        row("too many pins", R"({"op": "add_connector", "pins": "1-5000"})", "pins");
        row("pin twice", R"({"op": "add_connector", "pins": "1, 1"})", "twice");
        row("no such wire", R"({"op": "update_wire", "wire": "C099"})", "C099");
        row("color", R"({"op": "update_wire", "wire": "C001", "color": "reddish"})", "not a wire color");
        row("gauge", R"({"op": "update_wire", "wire": "C001", "gauge": "thin"})", "gauge");
        row("same place", R"({"op": "add_wire", "from": "J1:2", "to": "J1:2"})", "same place");
        row("negative length", R"({"op": "update_segment", "segment": "trunk", "length_mm": -1})", "length_mm");
        row("sleeving", R"({"op": "update_segment", "segment": "trunk", "sleeving": "none"})", "search_parts");
        row("placed twice", R"({"op": "add_layout_point", "item": "J1"})", "already in the layout");
        row("one wire cable", R"({"op": "add_cable", "wires": ["C001"]})", "two or more");
        row("nothing to remove", R"({"op": "remove", "items": ["J77"]})", "J77");
        row("empty name", R"({"op": "remove", "items": [""]})", "nothing called");
    }

    void badOperations()
    {
        QFETCH(QByteArray, operation);
        QFETCH(QString, reason);
        makeSample();
        const QByteArray before = contents(path(u"allowed/a.tbh"_s));
        const QString why = editRefusal(u"a.tbh"_s, operation.constData());
        QVERIFY2(why.contains(reason), qPrintable(why));
        QCOMPARE(contents(path(u"allowed/a.tbh"_s)), before);
    }

    // Nothing outside the allowed folder can be read, written or probed.
    void staysInItsFolders()
    {
        makeSample();
        const QString outside = path(u"secret.tbh"_s);
        QVERIFY(QFile::copy(path(u"allowed/a.tbh"_s), outside));
        QStringList names{outside, u"../secret.tbh"_s, u"//computer/share/a.tbh"_s, u"\\\\computer\\share\\a.tbh"_s};
#ifndef Q_OS_WIN
        QVERIFY(QFile::link(outside, path(u"allowed/link.tbh"_s))); // a link that leads out
        names << u"link.tbh"_s;
#endif
        for (const QString &name : std::as_const(names))
            QVERIFY2(refusal(u"get_harness"_s, {{u"file"_s, name}}).contains(u"no harness file"), qPrintable(name));
        for (const QString &name : {path(u"new.tbh"_s), u"../new.tbh"_s, u"missing/new.tbh"_s, u"//computer/share/new.tbh"_s})
            QVERIFY2(!refusal(u"create_harness"_s, {{u"file"_s, name}, {u"name"_s, u"x"_s}}).isEmpty(), qPrintable(name));
        QVERIFY(!QFile::exists(path(u"new.tbh"_s)));
        QCOMPARE(call(u"list_harnesses"_s, {}).value(u"files").toArray().size(), 1);

        // Other files, and files that are there already.
        QFile text(path(u"allowed/notes.txt"_s));
        QVERIFY(text.open(QIODevice::WriteOnly));
        QVERIFY(refusal(u"get_harness"_s, {{u"file"_s, u"notes.txt"_s}}).contains(u"not a harness file"));
        QVERIFY(refusal(u"create_harness"_s, {{u"file"_s, u"a"_s}, {u"name"_s, u"x"_s}}).contains(u"already exists"));
    }

    // The program itself: --mcp over real pipes, without opening a window.
    void program()
    {
        QProcess process;
        process.start(QStringLiteral(TBH_PROGRAM), {u"--mcp"_s, path(u"allowed"_s)});
        QVERIFY(process.waitForStarted());
        process.write(request(u"initialize"_s, {{u"protocolVersion"_s, u"2025-11-25"_s}}, 1) + '\n');
        process.write("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\r\n");
        process.write(request(u"tools/call"_s, {{u"name"_s, u"list_harnesses"_s}, {u"arguments"_s, QJsonObject{}}}, 2) + '\n');
        process.closeWriteChannel();
        QVERIFY(process.waitForFinished());
        QCOMPARE(process.exitCode(), 0);
        const QList<QByteArray> lines = process.readAllStandardOutput().trimmed().split('\n');
        QCOMPARE(lines.size(), 2);
        QCOMPARE(json(lines[0].constData()).value(u"id").toInt(), 1);
        QCOMPARE(json(lines[1].constData()).value(u"id").toInt(), 2);

        process.start(QStringLiteral(TBH_PROGRAM), {u"--mcp"_s});
        QVERIFY(process.waitForFinished());
        QCOMPARE(process.exitCode(), 2); // no folder
    }
};

QTEST_GUILESS_MAIN(TestMcp)
#include "tst_mcp.moc"
