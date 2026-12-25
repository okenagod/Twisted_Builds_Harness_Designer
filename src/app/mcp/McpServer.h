// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// MCP (Model Context Protocol) server: lets an AI assistant on this computer read and edit
// harness files. The assistant starts the program with --mcp and talks to it over standard
// input and output, one JSON-RPC message per line. No network (docs/MCP.md).
//
// Texts here are read by the assistant, not shown in the program: English, not tr().

#include "mcp/HarnessTools.h"

#include <QByteArray>

namespace tbh::mcp {

class Server
{
public:
    explicit Server(HarnessTools tools)
        : m_tools(std::move(tools))
    {
    }

    // The answer to one message (one line of compact JSON, without the line end); empty when
    // it needs none (a notification).
    QByteArray handle(const QByteArray &message);

private:
    HarnessTools m_tools;
};

// Runs the server on standard input and output until input ends. `folders` are the folders
// whose harness files it may use. Returns the process exit code.
int runStdio(const QStringList &folders);

} // namespace tbh::mcp
