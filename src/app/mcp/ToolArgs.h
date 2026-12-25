// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include <optional>

namespace tbh::mcp {

// Why a tool call was refused, for the assistant. Thrown inside tools, caught by the server.
struct ToolError
{
    QString message;
};

// Reads a JSON object of arguments strictly: a wrong type or an unknown name is a ToolError,
// so a misspelled argument is never quietly ignored.
class ToolArgs
{
public:
    // `where` starts the error messages, e.g. "operations[2] (add_wire)".
    ToolArgs(QJsonObject object, QString where);

    bool has(const char *key) const;
    // `fallback` when absent. Trimmed.
    QString text(const char *key, const QString &fallback = {}) const;
    QString requiredText(const char *key) const; // not empty
    bool flag(const char *key, bool fallback = false) const;
    // nullopt when absent or null.
    std::optional<double> number(const char *key, double min, double max) const;
    QStringList texts(const char *key) const; // empty when absent
    QJsonArray array(const char *key) const;
    // Call after reading everything: refuses arguments nothing asked for.
    void finish() const;

    [[noreturn]] void fail(const QString &message) const;

private:
    QJsonValue value(const char *key) const;

    QJsonObject m_object;
    QString m_where;
    mutable QSet<QString> m_known;
};

} // namespace tbh::mcp
