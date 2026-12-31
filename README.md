# Dewral Map Editor

Dewral Map Editor (DME) is a desktop map editor for OpenTibia OTBM maps. The
interface is written in Qt 6 Quick (QML) and the map view is drawn with Qt's
QRhi graphics API. Release builds and CI target Windows x64 only.

> Client assets are not included. You need your own client files (see
> [Client profiles](#client-profiles)). Tibia client files are copyrighted by
> CipSoft and must not be committed to this repository or included in a release.

![Dewral Map Editor with an OTBM map open](docs/screenshots/screen1.png)

## Supported formats

### Maps (OTBM)

- Reads OTBM header versions 1 to 6 (raw values 0 to 5). Higher versions are
  rejected with an error.
- Saves in the version the map was loaded with. New maps use OTBM 3, or OTBM 5
  when the active profile is a Canary profile.
- House and spawn XML files are optional. If they are missing, the map still
  opens. Canary maps also read and write their NPC and zone XML files.
- Numbered zones (the RME-ZONES extension) are saved only when enabled for the
  map. See [numbered zones](docs/numbered-zones.md).

### Client profiles

Built-in profiles exist for these client versions:

7.40, 7.60, 7.72, 7.80, 7.92, 8.00, 8.10, 8.20, 8.40, 8.50, 8.54, 8.60, 8.70,
9.10, 9.20, 9.46, 9.54, 9.60, 9.70, 9.86, 10.10, 10.20, 10.21, 10.30, 10.31,
10.35, 10.41, 10.77, 10.98, 10.100, 12.71, 12.81, 12.85, 12.86, 12.87, 12.90,
13.10, 13.20, 13.30 and 15.11.

Each profile has its own editor data folder under `data/<version>`
(`brushes.json`, `tilesets.json`, `items.xml`, `creatures.xml`). You can also
create custom profiles with their own name, base version and data folder.

A classic profile needs:

| File | Required |
|---|---|
| `Tibia.dat` | yes |
| `Tibia.spr` | yes |
| `items.otb` | yes |
| `items.xml` | no; falls back to the profile's data folder |
| `Tibia.otfi` | no; when present, it can point to the DAT and SPR files |

A Canary profile (15.11, or any profile with **Canary (appearances, LZMA sprites
and OTBM 5)** enabled) needs a Tibia assets folder with `catalog-content.json`,
the appearances file and the LZMA sprite sheets.

Profiles are managed under **Map → Client profile → Manage clients…** or from the
start window. See [client profiles](docs/client-profiles.md).

### Exports

- **File → Export Minimap…**: one PNG per non-empty floor.
- Palette item context menu: **Export sprite…** (PNG) and **Export item as
  OBD…** (ObjectBuilder v2, using the loaded client version).
- Tileset & Brush Manager: **Export PNG…** for one ground or wall brush, and
  **Export all PNGs (ZIP)…** for all saved brushes of that type.

## Features

Menu paths below refer to the editor's main menu.

### Editing

- Ground, wall, carpet, table, door and doodad brushes with automatic borders
  (**Edit → Border Options**). Doodads can have weighted random variants.
- Creature, spawn, house, town (**Map → Edit Towns**) and waypoint
  (**Map → Edit Waypoints**) editing.
- Selection on the current, lower or all visible floors (**Select → Selection
  Mode**), cut, copy, paste, rotate, moving items between floors, item
  properties, and undo/redo.
- Find and replace items (**Edit → Find Item…**, **Edit → Replace Items…**,
  **Select** menu), and **Search → Find Unique IDs / Action IDs / Containers /
  Writable Items / Everything**, which lists results in a sidebar.
- **Map → Cleanup…**, **Map → Map Analyzer…** and **Map → Map properties…**.
- Palettes for terrain, doodads, items, doors, RAW, creatures, houses and user
  collections. A map selection can be saved as a collection with
  **Create Collection…** in the map context menu.
- Item search in palettes accepts names, ID prefixes and ID ranges
  (`11858-11908` or `11858+50`).
- **Tools → Tileset & Brush Manager…** creates and edits brushes and tilesets
  stored in the profile's data folder.

![Creating and editing a brush in the Tileset & Brush Manager](docs/screenshots/brush-editor.png)

### Viewing

- Multiple visible floors, lighting, animations, grid, client box, minimap,
  creatures, spawns, houses and zones can be toggled in the **View** menu.
- **View → In-game preview window** shows the map as seen in the client. It can
  float or dock to the left or right of the editor; walk with W/A/S/D.
- **View → Weather settings…** adds an optional weather overlay. See
  [weather preview](docs/weather-preview.md).
- **Tools → Effects & Missiles…** previews client effect and missile sprites.
  See [effects and missile preview](docs/animation-preview.md).
- Overlay colors and opacity: see [zone display](docs/zone-display.md).

### Generators

All generators show a preview first and apply the result as one undo step.

| Menu entry | What it does | Notes |
|---|---|---|
| **Tools → Custom Map Generator…** | Single-floor dungeons and caves from materials in a JSON profile | Runs in the embedded Lua 5.1.5. [Guide](docs/custom-map-generator.md) |
| **Tools → Lua Scripts & otMapGen…** | Runs custom Lua scripts or an external [otMapGenPublic](https://github.com/abecek/otMapGenPublic) checkout | [Lua API](docs/lua-api.md) |
| **Tools → Dungeon Generator…** | Rooms and corridors, or organic caves, in a selection | |
| **Tools → Terrain Generator…** | Terrain in a selection; can learn a style profile from an existing OTBM | |
| **Tools → Ground Prefab Generator…** | Irregular ground clusters that follow the cursor, or a set of saved prefab variants | |
| **Tools → Tile Map Generator…** | Calls an external TileMapGenerator install | Shown only when one is found; see below. [Guide](docs/tile-map-generator.md) |
| **Generate Path from Prefabs…** (map context menu) | Builds a road from saved straight, corner and end prefabs | |

The Tile Map Generator entry appears when the folder in the
`TILEMAPGEN_DIRECTORY` environment variable (default
`C:\github2\TileMapGenerator`) contains `dist\TileMapGen\TileMapGen.exe`,
`TileMapGen.exe`, or `.venv\Scripts\python.exe` together with
`src\tilemapgen\cli.py`.

There is also an example-based procedural brush; see
[procedural brush](docs/procedural-brush.md).

### AI Map Assistant (experimental)

**Edit → AI Map Assistant…** (enabled with a selection) sends the selected tile
coordinates, their current ground brush names and the list of available ground
brushes to the OpenAI Responses API, and returns a ground plan of up to 1024
tiles. The map changes only after you press **Apply**.

The API key is read from the `OPENAI_API_KEY` environment variable. The model is
taken from `OPENAI_MODEL`, or `gpt-5.6-luna` if that is not set. Nothing is sent
unless you run the assistant.

### AI connection (experimental)

**Tools → AI Connection…** lets an AI app on your computer, such as Claude Code,
Claude Desktop or Codex, read the open map and propose changes to it. A proposal
appears on the map as a preview, and you press **Apply** or **Reject**. By
default the AI can change only the area you selected, and tiles with houses,
spawns, numbered zones or action IDs stay as they are.

The connection is off until you turn it on. The parts of the map that the AI
reads go to the company that runs it. See
[AI connection](docs/ai-connection.md).

![A proposal from an AI app shown on the map](docs/screenshots/ai-connection.png)

### Map and Objects side by side

**Map**, **Split** and **Objects** in the toolbar choose the visible editors.
**Split** shows the map and the object editor together; drag the divider to
resize them and double-click it to restore the default width. **Edit Object** in
the map context menu opens the item under the cursor in the object editor.
Shortcuts such as undo and save go to the half used last, marked with a blue line
at the top. The map shows object changes after **Compile client**.

![Map and object editor in split view](docs/screenshots/split-view.png)

### AI Sprite Studio (experimental)

In Objects mode, **Object tools → Generate sprite with AI…** (or **Generate
Sprite with AI...** in the map context menu) asks
[AI Sprite Studio](https://aispritestudio.com/) for new sprites for the selected
object. The description is prefilled from the item name, flags and sprite
colours, because the service accepts text only. Each option is a paid
generation; the chosen one replaces the sprite as a normal, undoable texture
edit. The API key is read from `AISPRITESTUDIO_API_KEY` or saved in Windows
Credential Manager. See [AI Sprite Studio](docs/ai-sprite-studio.md).

### Interface

- Two themes: **Fluent Dark** and **Tibia-UI** (**File → Preferences… →
  Interface → Theme**). Interface colors can be changed in **UI Colorize**; see
  [UI Colorize](docs/ui-colorize.md).
- Interface scale: 75%, 80%, 90%, 100%, 110%, 125% or 150% (applied after a
  restart).
- In Fluent Dark, the palette panel can be docked left or right, floated inside
  the window, resized and locked. See
  [palette docking](docs/palette-docking-and-otbm.md).
- Keyboard shortcuts can be changed in **File → Preferences… → Hotkeys**.
- The minimum editor window size is 720 × 480.

## Default controls

| Action | Control |
|---|---|
| Toggle draw/select tool | `Alt` |
| Floor up / down | `+` / `-`, or `Ctrl` + mouse wheel |
| Zoom | Mouse wheel; `Ctrl++` / `Ctrl+-` |
| Reset zoom to 100% at the pointer | `Ctrl` + middle click |
| Brush size | `Alt` + mouse wheel |
| Pan | Hold `Space`, middle mouse button, or arrow keys |
| Fast pan | `Shift` + arrow keys |
| Undo / redo | `Ctrl+Z` / `Ctrl+Shift+Z` or `Ctrl+Y` |
| Copy / cut / paste | `Ctrl+C` / `Ctrl+X` / `Ctrl+V` |
| Delete selected top items | `Del` |
| Rotate selection or prefab | `Z` |
| Next doodad variant | `R` |
| Go to position | `Ctrl+G` |
| Find item | `Ctrl+F` |

The complete list, including fixed controls, is in **File → Preferences… →
Hotkeys**.

## Download and run

1. Download `DewralMapEditor-windows-x64.zip` from
   [GitHub Releases](https://github.com/dewral/DewralMapEditor/releases).
2. Extract the whole archive. `DME.exe` needs the DLLs and the `qml` folder next
   to it.
3. Run `DME.exe`, choose a client version or create a custom profile, and point
   it at your client files.
4. Open an OTBM map.

![DME start window with a configured custom client profile](docs/screenshots/startup-client-profile.png)

On Windows, DME uses the OpenGL QRhi backend unless the `QSG_RHI_BACKEND`
environment variable is set. The Direct3D 11 backend could lose its device when
the first map frame was presented, which left the window black.

### Release archives

Each release has:

- `DewralMapEditor-windows-x64.zip`: `DME.exe`, `DMEUpdater.exe`, the Qt
  runtime, the `data` folder, `LICENSE`, `NOTICE`, `README.md` and the README
  screenshots.
- `DewralMapEditor-source.zip`: the source tree without build output, client
  files or local custom profiles.
- `SHA256SUMS.txt` and `update-manifest.json`.

### Updates

The start window checks the release manifest each time it opens. When a newer
version exists, **Download & install** downloads the Windows ZIP, checks its
SHA-256 digest and starts `DMEUpdater.exe` to replace the application files.
Unsaved maps must be saved first.

The updater copies the new files over the installation and does not delete
anything else. Settings, profile definitions, generator profiles and recovery
files are stored outside the application folder. Brushes, tilesets and
creatures edited in DME are saved in `data/<profile>` inside the application
folder: a custom profile's folder is left alone, but the built-in
`data/<version>` folders are replaced by the update. Back up edited built-in
profiles before updating.

Settings are stored in the per-user Qt settings store; on Windows this is
`HKEY_CURRENT_USER\Software\Dewral\DewralMapEditor`.

## Building from source

### Requirements

- Windows x64
- [Git](https://git-scm.com/download/win)
- [CMake](https://cmake.org/download/) 3.24 or newer
- Visual Studio 2022 or Build Tools 2022 with **Desktop development with C++**
- Internet access for the first dependency build

### With vcpkg (no Qt SDK needed)

```powershell
.\build-release.bat
```

This runs `scripts\build-release.ps1`, which:

1. checks for Git, CMake 3.24+ and the MSVC toolchain;
2. clones vcpkg `2026.03.18` into `.tools\vcpkg` and pins it to the baseline in
   `vcpkg.json`;
3. configures the `windows-vcpkg` preset, which installs Qt 6.10.2 from
   `vcpkg.json` (triplet `x64-windows-release`);
4. builds the `package_all` target in Release.

The first run compiles Qt and takes a long time. Built packages are cached in
`.cache\vcpkg`. Output goes to `release\`:

```text
release/
|-- DewralMapEditor-windows-x64/
|-- DewralMapEditor-windows-x64.zip
|-- DewralMapEditor-source/
|-- DewralMapEditor-source.zip
|-- SHA256SUMS.txt
`-- update-manifest.json
```

The equivalent manual commands, after vcpkg is bootstrapped:

```powershell
$env:VCPKG_ROOT = "$PWD\.tools\vcpkg"
cmake --preset windows-vcpkg
cmake --build --preset windows-release
```

### With an existing Qt SDK

Qt 6.10 or newer is required, with the Shader Tools module and the GuiPrivate
headers. The GitHub release workflow uses Qt 6.10.2 for MSVC 2022. Use the
compiler that matches your Qt build, for example:

```powershell
cmake -S . -B build/local-release -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_PREFIX_PATH=C:/Qt/6.10.2/mingw_64

cmake --build build/local-release --target package_release --parallel
```

Build and deploy with the same Qt version: QRhi does not guarantee compatibility
across Qt minor versions. See [QRhi rendering](docs/qrhi-rendering.md).

### Tests

Most test targets in `CMakeLists.txt` are `EXCLUDE_FROM_ALL`; build the target
you need before running `ctest`, or all of them with `dme_tests`. Some need
client files or a desktop session. CI builds them all and skips only the ones
listed in [.github/workflows/release.yml](.github/workflows/release.yml), which
need OpenGL 3.3 or a larger desktop than the build machine has.

### Release workflow

Every push to `main` runs the **Windows stable release** workflow, which builds,
tests and uploads the archives to the `1.0` GitHub release, then uploads
`update-manifest.json` last. Installed copies only see an update if the
`project(... VERSION ...)` in `CMakeLists.txt` is higher than the published
manifest version, so the workflow stops before building when it is not. Raise it
in every change that goes to `main`.

## Updating the built-in RME material data

The built-in brushes, doodads, item groups and tilesets are converted from the
XML material files of [OTAcademy/RME](https://github.com/OTAcademy/RME) and
[RME Redux](https://github.com/Open-Tibia-Tools/remeres-map-editor-redux).
No client files are copied.

```powershell
python scripts/import-rme-data.py --rme C:\path\to\RME --materials-only
```

refreshes `brushes.json` and `tilesets.json` for 7.40 to 13.30 and keeps local DME
prefabs. Omit `--materials-only` to refresh `items.xml` and `creatures.xml` as
well. RME has no separate material sets for 7.72, 7.80 and 7.92, so
those use the 7.60 set.

```powershell
python scripts/import-rme-redux.py --rme C:\path\to\remeres-map-editor-redux --exclude 1525-CrystalServer
```

imports the Redux material folders. It validates every profile before writing,
backs up replaced files to `build/rme-import-backups`, and records the source
and warnings in `data/rme-redux-import.json`. RME automagic rules that DME does
not support are listed in that report.

For a custom server with its own material folder:

```powershell
python scripts/import-rme-profile.py --materials C:\path\to\760 --destination C:\path\to\DME\data\MyServer --dry-run
python scripts/import-rme-profile.py --materials C:\path\to\760 --destination C:\path\to\DME\data\MyServer
```

Close DME before importing. The script backs up the files it replaces and writes
`material-import-report.json`. Use `--items-xml <path>` to take item names from
a server `items.xml` outside the material folder. Then create a custom client
profile with the same name as the data folder (`MyServer` here) and select it
before opening the map.

## Project structure

```text
DewralMapEditor/
|-- CMakeLists.txt        application, test and package targets
|-- CMakePresets.json     windows-vcpkg / windows-release presets
|-- vcpkg.json            Qt dependencies and vcpkg baseline
|-- build-release.bat     starts scripts/build-release.ps1
|-- cmake/                Qt deployment, release, source and checksum packaging
|-- data/                 built-in profile data (brushes, tilesets, items, creatures)
|-- docs/                 feature guides and screenshots
|-- editor/
|   |-- core/             application services, settings, generators, updater client
|   |-- map/              map view, editing, chunk cache, QRhi renderer
|   |-- preview/          in-game preview
|   |-- qml/              windows, dialogs, components and controllers
|   |-- ui/               textures and icons
|   `-- updater/          DMEUpdater.exe
|-- libs/
|   |-- otformats/        DAT, SPR, OTB, OTFI, appearances, items.xml and OTBM I/O, OBD export
|   |-- lua/              Lua 5.1.5
|   `-- lzma/             LZMA decoder/encoder
|-- scripts/              build and RME import scripts
|-- tests/                C++ and QML tests
`-- activity/             optional DME Activity server (see activity/README.md)
```

Code layout and dependencies are described in [ARCHITECTURE.md](ARCHITECTURE.md).

## Troubleshooting

**Visual Studio C++ tools were not found.** In Visual Studio Installer, add the
**Desktop development with C++** workload to Visual Studio 2022 or Build Tools
2022.

**CMake cannot find the vcpkg toolchain.** Use `build-release.bat`, or set
`VCPKG_ROOT` before `cmake --preset windows-vcpkg`.

**The first build seems stuck.** vcpkg is compiling Qt. Check CPU and disk
activity before stopping it.

**The window is black after opening a map.** Make sure `QSG_RHI_BACKEND` is not
set to `d3d11`.

## Credits

- DME follows many conventions of
  [Remere's Map Editor](https://github.com/hampusborgos/rme).
- Earlier binary-format I/O and lighting code came from
  [Tibia ImGui Map Editor](https://github.com/Open-Tibia-Tools/tibia-imgui-map-editor)
  (AGPL-3.0). The identified DAT metadata, binary stream and light sampling
  code has since been replaced; attribution remains in [NOTICE](NOTICE).
- Brush, border, tileset and creature definitions are derived from RME data.
- Tibia is a trademark of CipSoft GmbH.

## License

GNU Affero General Public License v3.0; see [LICENSE](LICENSE) and
[NOTICE](NOTICE). Release binaries must be accompanied by the corresponding
source code. Tibia client files and artwork are not part of this project.
