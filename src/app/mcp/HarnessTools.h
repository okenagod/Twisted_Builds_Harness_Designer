// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "mcp/ToolArgs.h"

namespace tbh::mcp {

// The tools of the MCP server (docs/MCP.md). Every call reads the file afresh and nothing is
// kept between calls. Files outside the given folders cannot be reached.
class HarnessTools
{
public:
    // `folders`: canonical paths of existing folders.
    explicit HarnessTools(QStringList folders)
        : m_folders(std::move(folders))
    {
    }

    static QString instructions(); // for the assistant, on connecting
    static QJsonArray definitions(); // the tools/list answer
    static bool has(const QString &tool);

    // Throws ToolError.
    QJsonObject call(const QString &tool, const QJsonObject &arguments) const;

private:
    using Handler = QJsonObject (HarnessTools::*)(const ToolArgs &) const;
    struct Tool;
    static const std::vector<Tool> &tools();

    QJsonObject listHarnesses(const ToolArgs &args) const;
    QJsonObject getHarness(const ToolArgs &args) const;
    QJsonObject getBom(const ToolArgs &args) const;
    QJsonObject getWireLengths(const ToolArgs &args) const;
    QJsonObject getProblems(const ToolArgs &args) const;
    QJsonObject searchParts(const ToolArgs &args) const;
    QJsonObject createHarness(const ToolArgs &args) const;
    QJsonObject editHarness(const ToolArgs &args) const;

    bool isInside(const QString &canonicalPath) const;
    // The canonical path of an existing harness file; relative names are looked up in each
    // folder.
    QString existingFile(const ToolArgs &args, const QString &name) const;
    // The path for a new harness file in an existing folder.
    QString newFile(const ToolArgs &args, const QString &name) const;

    QStringList m_folders;
};

} // namespace tbh::mcp
