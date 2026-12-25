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
| **Same area on every floor** (default on) | The selected area is open to the AI on all floors, so that it can build storeys and cellars. Off limits it to the floor of the selection. |
| **Protect special tiles** (default on) | Skips houses, spawns, creatures, numbered zones, and tiles with items that have action IDs, unique IDs, texts, teleport targets or contents. |

**Show before** on the map hides the proposal so that you can compare. A new
proposal replaces the one that is waiting. If you edit the same tiles while a
proposal waits, **Apply** refuses it instead of overwriting your work.

The AI can prepare a large map as a draft first. A draft is not shown on the map,
and it cannot be applied until the AI turns it into a proposal.

The AI cannot save, open or close maps, change the client files or edit houses,
spawns, zones, towns and waypoints.

## Tools

| Tool | Purpose |
|---|---|
| `get_map_info` | Map name and size, visible area, permissions, state of the last proposal |
| `get_selection` | The selected area |
| `read_area` | Item stacks in up to 2500 tiles |
| `list_brushes` | Ground, wall, doodad, carpet and table brushes with their item IDs, the border pieces of ground brushes, and stairs, holes and ladders |
| `find_items` | Items by name or server ID |
| `view_items` | A picture of items with their IDs: chosen ones, a palette, or the variants of a doodad brush |
| `view_map` | A picture of up to 64 × 64 tiles, with or without the proposal, the floors below and light |
| `check_access` | Walks through the area on all floors and reports what cannot be reached |
| `propose_changes` | Ground, walls, doors, carpets, tables, doodads, items and clearing on up to 40000 tiles, on any number of floors |

### Ground and borders

`propose_changes` can paint ground by brush name. DME then picks each tile with
the chances of the brush, as when you paint by hand.

Borders are part of the proposal, so you see them before **Apply**. DME
recalculates them where the ground changed and on the tiles around it. Tiles where
the AI places or removes border pieces itself keep its version, and the AI can turn
automatic borders off for a proposal. Borders follow the same limits as other
changes: outside the selection and on protected tiles they stay as they were, and
the AI is told how many tiles that concerns. Floors inside buildings and storeys
can leave borders out while the ground outside keeps them. Rock that would show a
black strip beside such a floor still gets its edge, which painting by hand leaves
to you.

### Walls, doors, carpets and tables

Pieces placed by brush name join their neighbours of the same brush, also those
that were on the map before. A piece that already fits stays, so handmade variants
are kept. Pieces that the AI places by item ID stay as they are. `add_door` turns
the wall on a tile into a door or window of the same wall brush. Where the brush
has none for that piece, the wall stays and the AI is told what fits. The same goes
for tables and carpets that have no piece for a place.

### Plans and floors

A `plan` operation draws a floor as rows of text with a legend, for example `#` for
a floor with a wall. One proposal can hold plans for several floors.

When stairs, holes or ladders change, DME checks where they lead and tells the AI
about blocked arrivals and missing ways back. `check_access` then walks from a start
tile through all floors, with doors open, and lists areas that cannot be reached,
large bare squares, long straight borders between grounds, land that ends at nothing
in a straight line, paths and beaches one tile wide, single tiles that stick out of a
floor and dark places underground. It also lists parts of the start
floor that are open only from another floor, which often means a blocked entrance,
and answers whether one tile can be reached from another. If the client profile does not say
which items lead to another floor, DME uses the IDs that classic clients share.

For hills, `above` with `inset` lays rock on the rock below and leaves a ledge around
it, and `add_ramp` looks for a fitting place between two ledges, builds the ramp on
both floors and keeps the way to it free.

`draft` keeps a proposal hidden from you, and `extend` adds to the draft or the
waiting proposal. If you edit tiles under it in the meantime, your version stays.
A `seed` repeats the same random trees and ground.

### Natural terrain

Changes can follow a natural shape instead of a rectangle: `blob` for lakes, hills,
caves and patches of ground, and `path` for paths, rivers and tunnels. DME draws
the shape, so the AI does not have to place every tile of a shore. `groves` gathers
scattered trees and plants with clearings between them, `on` limits a change to
some grounds, and `above` keeps each floor of a mountain on the rock below. Rocks
and shores of new ground are placed before anything is scattered, and boulders that
would block stairs are left out. Nothing is scattered on stairs and holes or where
they lead. `keep_clear` keeps paths, tunnels and entrances open in the same way and
takes boulders away.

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
- **DME picks ground items and borders, not the AI.** They come from the same brush
  rules as painting by hand, and the AI does not have to calculate them.

- **Drafts are kept in DME.** The AI corrects small parts of a large map without
  sending it again, and you see only finished proposals.
- **The access check runs on the proposal,** with the same rules for stairs as the
  in-game preview, so mistakes are found before **Apply**.

One DME window at a time can use the connection.

## Problems

| Message | Solution |
|---|---|
| "DME is not answering" in the AI app | Open DME with a map and turn the connection on. |
| "Another DME window is using the AI connection" | Turn it off in the other window. |
| The AI app does not list the DME tools | Restart it after adding the entry, and check that the path to `dme-mcp` exists. |
