// SPDX-License-Identifier: GPL-3.0-or-later
#include "mcp/ToolArgs.h"

namespace tbh::mcp {

using namespace Qt::StringLiterals;

ToolArgs::ToolArgs(QJsonObject object, QString where)
    : m_object(std::move(object))
    , m_where(std::move(where))
{
}

QJsonValue ToolArgs::value(const char *key) const
{
    const QString name = QString::fromLatin1(key);
    m_known.insert(name);
    return m_object.value(name);
}

bool ToolArgs::has(const char *key) const
{
    return !value(key).isUndefined();
}

QString ToolArgs::text(const char *key, const QString &fallback) const
{
    const QJsonValue v = value(key);
    if (v.isUndefined())
        return fallback;
    if (!v.isString())
        fail(u"\"%1\" must be text."_s.arg(QLatin1StringView(key)));
    return v.toString().trimmed();
}

QString ToolArgs::requiredText(const char *key) const
{
    const QString t = text(key);
    if (t.isEmpty())
        fail(u"\"%1\" is required."_s.arg(QLatin1StringView(key)));
    return t;
}

bool ToolArgs::flag(const char *key, bool fallback) const
{
    const QJsonValue v = value(key);
    if (v.isUndefined())
        return fallback;
    if (!v.isBool())
        fail(u"\"%1\" must be true or false."_s.arg(QLatin1StringView(key)));
    return v.toBool();
}

std::optional<double> ToolArgs::number(const char *key, double min, double max) const
{
    const QJsonValue v = value(key);
    if (v.isUndefined() || v.isNull())
        return std::nullopt;
    if (!v.isDouble() || v.toDouble() < min || v.toDouble() > max)
        fail(u"\"%1\" must be a number from %2 to %3."_s.arg(QLatin1StringView(key)).arg(min).arg(max));
    return v.toDouble();
}

QStringList ToolArgs::texts(const char *key) const
{
    QStringList list;
    for (const QJsonValue &v : array(key)) {
        if (!v.isString())
            fail(u"\"%1\" must be a list of texts."_s.arg(QLatin1StringView(key)));
        list << v.toString().trimmed();
    }
    return list;
}

QJsonArray ToolArgs::array(const char *key) const
{
    const QJsonValue v = value(key);
    if (!v.isUndefined() && !v.isArray())
        fail(u"\"%1\" must be a list."_s.arg(QLatin1StringView(key)));
    return v.toArray();
}

void ToolArgs::finish() const
{
    for (auto it = m_object.begin(); it != m_object.end(); ++it) {
        if (!m_known.contains(it.key())) {
            QStringList known(m_known.begin(), m_known.end());
            known.sort();
            fail(u"Unknown argument \"%1\". Known: %2."_s.arg(it.key(), known.join(u", "_s)));
        }
    }
}

void ToolArgs::fail(const QString &message) const
{
    throw ToolError{m_where + u": "_s + message};
}

} // namespace tbh::mcp
