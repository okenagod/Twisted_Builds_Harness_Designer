// SPDX-License-Identifier: GPL-3.0-or-later
#include "mcp/McpServer.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>

#include <cstdio>
#include <iostream>
#include <string>

#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#endif

namespace tbh::mcp {

using namespace Qt::StringLiterals;

namespace {

// Revisions with the initialize handshake and the same tool messages. Newest first.
const QStringList kProtocolVersions{u"2025-11-25"_s, u"2025-06-18"_s, u"2025-03-26"_s, u"2024-11-05"_s};

QByteArray line(const QJsonObject &message)
{
    return QJsonDocument(message).toJson(QJsonDocument::Compact);
}

QByteArray errorLine(const QJsonValue &id, int code, const QString &message)
{
    return line({{u"jsonrpc"_s, u"2.0"_s},
                 {u"id"_s, id.isUndefined() ? QJsonValue(QJsonValue::Null) : id},
                 {u"error"_s, QJsonObject{{u"code"_s, code}, {u"message"_s, message}}}});
}

} // namespace

QByteArray Server::handle(const QByteArray &message)
{
    QJsonParseError parse;
    const QJsonDocument doc = QJsonDocument::fromJson(message, &parse);
    if (parse.error != QJsonParseError::NoError)
        return errorLine({}, -32700, u"Not valid JSON: "_s + parse.errorString());
    const QJsonObject request = doc.object();
    const QJsonValue id = request.value(u"id");
    if (!doc.isObject() || !request.value(u"method").isString()) {
        if (request.contains(u"result") || request.contains(u"error"))
            return {}; // an answer; this server asks nothing
        return errorLine(id, -32600, u"Not a JSON-RPC request."_s);
    }
    if (!request.contains(u"id"))
        return {}; // a notification
    const QString method = request.value(u"method").toString();
    const QJsonObject params = request.value(u"params").toObject();

    QJsonObject result;
    if (method == u"initialize") {
        const QString asked = params.value(u"protocolVersion").toString();
        result = {{u"protocolVersion"_s, kProtocolVersions.contains(asked) ? asked : kProtocolVersions.front()},
                  {u"capabilities"_s, QJsonObject{{u"tools"_s, QJsonObject{}}}},
                  {u"serverInfo"_s, QJsonObject{{u"name"_s, u"twisted-harness-designer"_s},
                                                {u"version"_s, QStringLiteral(TBH_APP_VERSION)}}},
                  {u"instructions"_s, HarnessTools::instructions()}};
    } else if (method == u"ping") {
        // An empty result.
    } else if (method == u"tools/list") {
        result = {{u"tools"_s, HarnessTools::definitions()}};
    } else if (method == u"tools/call") {
        const QString name = params.value(u"name").toString();
        if (!HarnessTools::has(name))
            return errorLine(id, -32602, u"Unknown tool: "_s + name);
        QString text;
        bool failed = false;
        try {
            text = QString::fromUtf8(
                QJsonDocument(m_tools.call(name, params.value(u"arguments").toObject())).toJson(QJsonDocument::Compact));
        } catch (const ToolError &e) {
            text = e.message; // for the assistant to read and correct
            failed = true;
        }
        result = {{u"content"_s, QJsonArray{QJsonObject{{u"type"_s, u"text"_s}, {u"text"_s, text}}}},
                  {u"isError"_s, failed}};
    } else {
        return errorLine(id, -32601, u"Unknown method: "_s + method);
    }
    return line({{u"jsonrpc"_s, u"2.0"_s}, {u"id"_s, id}, {u"result"_s, result}});
}

int runStdio(const QStringList &folders)
{
#ifdef Q_OS_WIN
    // As bytes: no line end conversion, and Ctrl+Z is not the end of input.
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    QStringList usable;
    for (const QString &folder : folders) {
        const QString path = QFileInfo(folder).canonicalFilePath();
        if (path.isEmpty() || !QFileInfo(path).isDir()) {
            std::fprintf(stderr, "Folder not found: %s\n", qPrintable(folder));
            return 2;
        }
        usable << path;
    }
    if (usable.isEmpty()) {
        std::fprintf(stderr, "Usage: twisted-harness-designer --mcp <folder with harness files> [more folders]\n");
        return 2;
    }
    Server server{HarnessTools(usable)};
    std::string input;
    while (std::getline(std::cin, input)) {
        const QByteArray message = QByteArray::fromStdString(input).trimmed();
        if (message.isEmpty())
            continue;
        const QByteArray answer = server.handle(message);
        if (answer.isEmpty())
            continue;
        std::cout << answer.toStdString() << '\n' << std::flush;
        if (!std::cout)
            return 1; // nobody is listening any more
    }
    return 0;
}

} // namespace tbh::mcp
