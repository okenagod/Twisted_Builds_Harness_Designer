# MCP server: working on harnesses with an AI assistant

The program can act as an [MCP](https://modelcontextprotocol.io) server, so an assistant on the
same computer (Claude Desktop, Claude Code and others) can read your harness files and, when you
ask, change them. It is off unless you set it up as below.

The assistant starts the program with `--mcp`; no window opens. The two talk over standard input
and output: **no network, no open port**, and requirement R1 (works fully offline) still holds.
The assistant itself is another matter: what it reads from a harness goes to the AI service it
uses. Give it only folders whose designs may be shared with that service.

## Set it up

Name one or more folders. The server reads and writes `.tbh` files in them (and their
subfolders) and nothing else.

**Claude Desktop:** *Settings > Developer > Edit Config* opens `claude_desktop_config.json`. Add
the server, save, then quit and restart Claude Desktop. In JSON every `\` is written `\\`:

```json
{
  "mcpServers": {
    "harness-designer": {
      "command": "C:\\Users\\me\\AppData\\Local\\Programs\\Twisted Builds Harness Designer\\bin\\twisted-harness-designer.exe",
      "args": ["--mcp", "C:\\Users\\me\\Documents\\Harnesses"]
    }
  }
}
```

**Claude Code:**

```sh
claude mcp add harness-designer -- /path/to/twisted-harness-designer --mcp /path/to/harnesses
```

The command is the program's own file: on macOS
`/Applications/Twisted Harness Designer.app/Contents/MacOS/twisted-harness-designer`, on Linux
the `.AppImage`.

## Tools

Answers are in English with a decimal point, whatever language the program's window uses.

| Tool | What it does |
|---|---|
| `list_harnesses` | The `.tbh` files in the folders |
| `get_harness` | Connectors and pins, wires, splices, free ends, cables, layout, notes |
| `get_bom` | The bill of materials with the cut list, as the BOM tab calculates it |
| `get_wire_lengths` | Each wire's cut length and how it was reached |
| `get_problems` | What the Problems panel lists |
| `search_parts` | Your parts libraries |
| `create_harness` | A new, empty file; never replaces one |
| `edit_harness` | Adds, changes and removes items (`HarnessEditor::operationsHelp()` lists the operations) |

Not covered yet: schematic sheets, splice coverings, protection layers, layout labels and ties,
cutting a wire, pre-made parts, shield wires and changes to the parts library. Use the program
for those; `edit_harness` leaves them as they are.

## What protects your files

- **All or nothing.** If one operation of an edit fails, nothing is saved. The result must pass
  the checks made when a file is opened.
- **A backup first.** The file as it was is copied to `mcp-backups` beside it, named with the
  date and time. Backups are not cleaned up; delete old ones when you like.
- **No edit on an old reading.** Every reading gives the file's version, an edit must name it, and
  is refused if the file changed since.
- **Open in the program at the same time:** the window does not reload by itself. Open the file
  again to see the assistant's change. If you save first, the program warns that the file was
  changed and asks before replacing it.
- Links that lead out of the folders are not followed.

## For developers

`src/app/mcp/`: `McpServer` (JSON-RPC messages, one per line), `HarnessTools` (the tools and the
folder check), `HarnessEditor` (the operations, through the same `EditOps` undo commands as the
editors), `ToolArgs` (strict argument reading). Nothing is written to standard output except
messages. It speaks the revisions with the `initialize` handshake, 2024-11-05 to 2025-11-25;
clients of the 2026-07-28 revision fall back to that. Tests: `tests/app/tst_mcp.cpp`.
