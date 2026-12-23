# AI connection

DME can work with AI apps that support the
[Model Context Protocol](https://modelcontextprotocol.io) (MCP). The AI reads the
open map, looks at pictures of it and proposes changes. You decide what goes on
the map.

## Setting it up

1. Open a map and choose **Tools → AI Connection…**.
2. Turn on **Let AI apps on this computer work with the open map**.
3. Pick your app and copy the text into it. This is needed once per app:
   - **Claude Code** and **Codex**: run the command in a terminal.
   - **Claude Desktop**: open **Settings → Developer → Edit Config**, add the
     entry and restart the app. If the file already has `mcpServers`, add only the
     `dme` part inside it.
   - Other apps: use the same entry as a local (stdio) MCP server.
4. Select an area on the map and ask, for example: "Build a small cave with two
   rooms in my selection".

To select an area, choose the selection tool, hold `Shift` and drag. For the AI,
the box also counts where the map is still empty.

## What the AI may do

| Setting | Effect |
|---|---|
| **Read only** | The AI can look but not propose anything. |
| **Ask me first** (default) | Each proposal waits on the map for **Apply** or **Reject**. |
| **Apply at once** | Proposals go on the map without asking, each as one Undo step. |
| **Only inside my selection** (default on) | Changes outside the selection are skipped. |
| **Protect special tiles** (default on) | Skips houses, spawns, creatures, numbered zones, and tiles with items that have action IDs, unique IDs, texts, teleport targets or contents. |

**Show before** on the map hides the proposal so that you can compare. A new
proposal replaces the one that is waiting. If you edit the same tiles while a
proposal waits, **Apply** refuses it instead of overwriting your work.

The AI cannot save, open or close maps, change the client files or edit houses,
spawns, zones, towns and waypoints.

## Tools

| Tool | Purpose |
|---|---|
| `get_map_info` | Map name and size, visible area, permissions, state of the last proposal |
| `get_selection` | The selected area |
| `read_area` | Item stacks in up to 2500 tiles |
| `list_brushes` | Ground, wall and doodad brushes with their item IDs |
| `find_items` | Items by name or server ID |
| `view_map` | A picture of up to 64 × 64 tiles on one floor, with or without the proposal |
| `propose_changes` | Ground, items and clearing on up to 10000 tiles |

Borders are not added automatically yet. Use **Borderize Selection** after
applying a proposal.

## Privacy

The connection is off until you turn it on, and **Turn off** closes it. It opens
no network port and contacts no AI service itself. What the AI reads through the
tools is sent to the company that runs it, under your agreement with that company.

## How it works

The AI app starts `dme-mcp`, a small program next to `DME.exe`, and talks to it
over standard input and output. `dme-mcp` passes tool calls to the open editor
over a local socket that only your user account can open.

Design decisions:

- **A separate program instead of an HTTP server in DME.** Every MCP app can
  start a local program, while Claude Desktop does not accept localhost
  addresses. It also needs no port, token or firewall rule.
- **`dme-mcp` holds no map data.** It answers the protocol itself, so the AI app
  can start before DME and still see the tools.
- **Permissions are checked in DME,** not in `dme-mcp` or in the instructions for
  the AI.
- **Both protocol generations are supported:** the `initialize` handshake
  (2024-11-05 to 2025-11-25) and the stateless 2026-07-28 revision.
- **Proposals are staged on copies of the current tiles,** so attributes of items
  that stay are kept. They use the same preview as the Lua generators.

One DME window at a time can use the connection.

## Problems

| Message | Solution |
|---|---|
| "DME is not answering" in the AI app | Open DME with a map and turn the connection on. |
| "Another DME window is using the AI connection" | Turn it off in the other window. |
| The AI app does not list the DME tools | Restart it after adding the entry, and check that the path to `dme-mcp` exists. |
