import QtQuick
import "../themes/tibia" as TibiaSkin
import QtQuick.Controls
import QtQuick.Dialogs as FileDialogs
import QtCore
import Tibia 1.0
import "../style"

DmeDialog {
    id: root
    modal: false
    dim: false
    closePolicy: Popup.NoAutoClose
    property var mapCtrl: null
    property alias wallEditor: inlineWallEditor
    AdvancedBrushEditor {
        id: advancedEditor
        editorHost: root
        mapCtrl: root.mapCtrl
    }

    title: "Tileset & Brush Manager"

    property string tab: "tilesets"
    property string curGround: ""
    property string groundSaveError: ""
    property string curDoodad: ""
    property int selectedServerId: 0
    property var selectedServerIds: []
    property int pickerSelectionAnchor: -1
    property int pickerCellSize: 52

    readonly property color textColor: (((("#F0F6FC"))))
    readonly property color mutedColor: (((("#8B949E"))))
    readonly property color panelColor: (((("#0D1117"))))
    readonly property color cellColor: (((("#161B22"))))
    readonly property color borderColor: (((("#30363D"))))
    readonly property color accentColor: (((("#2EA043"))))
    readonly property color membershipColor: "#58A6FF"
    readonly property color membershipTextColor: "#0D1117"

    property var tilesetCategoryCodes: ["terrain", "doodad", "item", "raw", "collection", "door"]
    property var tilesetCategoryLabels: ["Terrain", "Doodads", "Items", "RAW", "Collections", "Doors"]
    property string tilesetCategory: "terrain"
    property var tilesetNames: []
    property var tilesetItems: []
    property string curTileset: ""
    property var selectedTilesetItems: []
    property int tilesetSelectionAnchor: -1

    // Cache memberships for the current tileset revision.
    readonly property var pickerTilesetsByItem: {
        var revision = Backend.tilesetStore.revision;
        var memberships = {};
        for (var categoryIndex = 0; categoryIndex < tilesetCategoryCodes.length; ++categoryIndex) {
            var category = tilesetCategoryCodes[categoryIndex];
            var names = Backend.tilesetStore.namesFor(category);
            for (var nameIndex = 0; nameIndex < names.length; ++nameIndex) {
                var label = tilesetCategoryLabels[categoryIndex] + " / " + names[nameIndex];
                var ids = Backend.tilesetStore.itemsFor(category, names[nameIndex]);
                for (var itemIndex = 0; itemIndex < ids.length; ++itemIndex) {
                    var sid = Number(ids[itemIndex]);
                    var labels = memberships[sid] || [];
                    if (labels.indexOf(label) < 0)
                        labels.push(label);
                    memberships[sid] = labels;
                }
            }
        }
        return memberships;
    }

    property var doodadPaletteNames: []
    property var doodadNames: []
    property bool doodadRandomMode: true
    property string doodadSaveError: ""
    property alias doodadItems: dItems
    readonly property int doodadTotalWeight: {
        var total = 0;
        for (var i = 0; i < dItems.count; ++i)
            total += dItems.get(i).chance;
        return total;
    }
    ListModel {
        id: dItems
    }
    property int doodadWidth: 2
    property int doodadHeight: 2
    property var doodadCellItems: [[], [], [], []]
    property var doodadFloors: [0]
    property int doodadFloor: 0
    property var doodadHiddenFloorCells: ({})
    property string pendingDeleteCategory: ""
    property string pendingDeleteTileset: ""

    property var borderSets: ({
            "inner|": [[], [], [], [], [], [], [], [], [], [], [], [], []]
        })
    property string borderTarget: ""
    property string borderAlign: "outer"
    property bool optionalBorderMode: false
    property var optionalBorderIds: [[], [], [], [], [], [], [], [], [], [], [], [], []]
    property int selectedBorderType: 1

    readonly property string borderSlotKey: borderAlign + "|" + borderTarget
    readonly property var borderSlots: optionalBorderMode ? optionalBorderIds : (borderSets[borderSlotKey] || [[], [], [], [], [], [], [], [], [], [], [], [], []])
    readonly property var borderVariants: borderSlots[selectedBorderType] || []

    function emptyBorderSlots() {
        return [[], [], [], [], [], [], [], [], [], [], [], [], []];
    }

    function borderPrimaryId(bt) {
        var variants = borderSlots[bt] || [];
        return variants.length > 0 ? Number(variants[0].id) : 0;
    }

    function groundExportCells(items, slots) {
        if (items === undefined) {
            items = [];
            for (var i = 0; i < gItems.count; ++i)
                items.push({
                    id: gItems.get(i).sid
                });
        }
        if (slots === undefined)
            slots = borderSlots;
        // 8x8 stepped outline: -1 is empty, 0 is ground, 1..12 are border slots.
        // Borders face inward; outer stair caps use C* and adjacent positions use D*.
        var layout = [[-1, -1, 8, 3, 3, 7, -1, -1], [-1, 8, 11, 0, 0, 12, 7, -1], [8, 11, 0, 0, 0, 0, 12, 7], [2, 0, 0, 0, 0, 0, 0, 4], [2, 0, 0, 0, 0, 0, 0, 4], [6, 10, 0, 0, 0, 0, 9, 5], [-1, 6, 10, 0, 0, 9, 5, -1], [-1, -1, 6, 1, 1, 5, -1, -1]];
        var used = {};
        var groundIndex = 0;
        var cells = [];
        for (var y = 0; y < 8; ++y) {
            for (var x = 0; x < 8; ++x) {
                var bt = layout[y][x];
                if (bt < 0) {
                    cells.push(0);
                } else if (bt === 0) {
                    cells.push(items.length > 0 ? Number(items[groundIndex % items.length].id) : 0);
                    ++groundIndex;
                } else {
                    var variants = slots[bt] || [];
                    var index = used[bt] || 0;
                    cells.push(variants.length > 0 ? Number(variants[index % variants.length].id) : 0);
                    used[bt] = index + 1;
                }
            }
        }
        return cells;
    }

    function groundExportBrushes() {
        return Backend.brushStore.groundBrushNames().map(function (name) {
            var brush = Backend.brushStore.groundBrushEdit(name);
            // Match the default border set shown when loading this brush.
            var borders = brush.borders || [];
            var border = borders.find(block => block.to === "" && block.align === "outer") || borders.find(block => block.to === "" && block.align === "inner");
            return {
                name: name,
                cells: groundExportCells(brush.items || [], border ? border.tiles : [])
            };
        });
    }

    FileDialogs.FileDialog {
        id: groundExportDialog
        property var cells: []
        title: "Export ground brush as PNG"
        fileMode: FileDialogs.FileDialog.SaveFile
        nameFilters: ["PNG images (*.png)"]
        defaultSuffix: "png"
        onAccepted: {
            var error = Backend.exportGroundBrush(cells, selectedFile);
            if (error !== "") {
                groundExportError.text = error;
                groundExportError.open();
            }
        }
    }

    FileDialogs.MessageDialog {
        id: groundExportError
        objectName: "groundBrushExportError"
        title: "Brush export failed"
        buttons: FileDialogs.MessageDialog.Ok
    }

    FileDialogs.FileDialog {
        id: groundArchiveDialog
        objectName: "groundBrushArchiveDialog"
        property var brushes: []
        title: "Export all ground brushes as PNGs in a ZIP"
        fileMode: FileDialogs.FileDialog.SaveFile
        nameFilters: ["ZIP archives (*.zip)"]
        defaultSuffix: "zip"
        onAccepted: {
            var error = Backend.exportGroundBrushes(brushes, selectedFile);
            if (error !== "") {
                groundExportError.text = error;
                groundExportError.open();
            }
        }
    }

    function addBorderVariant(bt, sid) {
        if (sid <= 0)
            return;
        var slots = JSON.parse(JSON.stringify(borderSlots));
        while (slots.length < 13)
            slots.push([]);
        var variants = slots[bt] || [];
        for (var i = 0; i < variants.length; ++i) {
            if (Number(variants[i].id) === Number(sid)) {
                selectedBorderType = bt;
                return;
            }
        }
        variants.push({
            id: Number(sid),
            chance: 100
        });
        slots[bt] = variants;
        selectedBorderType = bt;
        setCurrentBorderSlots(slots);
        selectNextEmptyBorderSlot(bt);
    }

    function selectNextEmptyBorderSlot(bt) {
        // Follow the border type order, wrapping and skipping occupied slots.
        for (var offset = 1; offset < 12; ++offset) {
            var next = (bt - 1 + offset) % 12 + 1;
            if ((borderSlots[next] || []).length === 0) {
                selectedBorderType = next;
                break;
            }
        }
    }

    function removeBorderVariant(bt, index) {
        var slots = JSON.parse(JSON.stringify(borderSlots));
        if (!slots[bt] || index < 0 || index >= slots[bt].length)
            return;
        slots[bt].splice(index, 1);
        setCurrentBorderSlots(slots);
    }

    function setBorderVariantChance(bt, index, chance) {
        var slots = JSON.parse(JSON.stringify(borderSlots));
        if (!slots[bt] || index < 0 || index >= slots[bt].length)
            return;
        slots[bt][index].chance = Math.max(1, Number(chance));
        setCurrentBorderSlots(slots);
    }

    function setCurrentBorderSlots(slots) {
        if (optionalBorderMode) {
            optionalBorderIds = slots;
            return;
        }
        var sets = JSON.parse(JSON.stringify(borderSets));
        sets[borderSlotKey] = slots;
        borderSets = sets;
    }

    function clearBorderSlot(bt) {
        var slots = JSON.parse(JSON.stringify(borderSlots));
        slots[bt] = [];
        setCurrentBorderSlots(slots);
    }

    function borderTargetKeys() {
        var keys = ["", "*"];
        var names = Backend.brushStore.groundBrushNames();
        for (var i = 0; i < names.length; ++i)
            if (names[i] !== groundNameField.text.trim())
                keys.push(names[i]);
        return keys;
    }
    function borderTargetLabel(key) {
        if (key === "")
            return "Empty (no neighbor)";
        if (key === "*")
            return "Any other brush";
        return key;
    }

    function iconSrc(id) {
        if (id <= 0)
            return "";
        var row = Backend.otbReader.rowForServerId(id);
        if (row < 0)
            return "";
        var d = Backend.otbReader.detailsAt(row);
        return Backend.sprReader.itemImageSource(d.spriteIds, d.itemWidth, d.itemHeight, d.layers);
    }

    function itemName(id) {
        var row = Backend.otbReader.rowForServerId(id);
        if (row < 0)
            return "Unknown item";
        var details = Backend.otbReader.detailsAt(row);
        return details.name || "Unnamed item";
    }

    function refreshTilesets(preferredName) {
        var names = Backend.tilesetStore.namesFor(tilesetCategory);
        tilesetNames = names;
        var wanted = preferredName === undefined ? curTileset : preferredName;
        var index = names.indexOf(wanted);
        if (index < 0 && names.length > 0)
            index = 0;
        tilesetCombo.currentIndex = index;
        loadTileset(index >= 0 ? names[index] : "");
    }

    function loadTileset(name) {
        curTileset = name || "";
        tilesetNameField.text = curTileset;
        tilesetItems = curTileset === "" ? [] : Backend.tilesetStore.itemsFor(tilesetCategory, curTileset);
        selectedTilesetItems = [];
        tilesetSelectionAnchor = -1;
    }

    function saveTilesetName() {
        var name = tilesetNameField.text.trim();
        if (name === "")
            return;
        if (curTileset === "") {
            if (Backend.tilesetStore.newTileset(tilesetCategory, name))
                refreshTilesets(name);
        } else if (Backend.tilesetStore.renameTileset(tilesetCategory, curTileset, name)) {
            if (tilesetCategory === "doodad")
                Backend.brushStore.renamePrefabPalette(curTileset, name);
            refreshTilesets(name);
        }
    }

    function addSelectedToTileset() {
        if (curTileset === "" || selectedServerIds.length === 0)
            return;
        if (Backend.tilesetStore.addItems(tilesetCategory, curTileset, selectedServerIds))
            loadTileset(curTileset);
    }

    function pickerItemSelected(serverId) {
        return selectedServerIds.indexOf(serverId) >= 0;
    }

    function revealPickerItem(serverId) {
        var sid = Number(serverId);
        if (sid <= 0 || Backend.otbReader.rowForServerId(sid) < 0)
            return false;

        var row = pf.rowForServerId(sid);
        if (row < 0 && pf.hideInvisibleSprites && !pf.itemHasVisibleSprite(sid)) {
            pf.hideInvisibleSprites = false;
            row = pf.rowForServerId(sid);
        }
        if (row < 0) {
            pickerSearch.text = "";
            row = pf.rowForServerId(sid);
        }
        if (row < 0)
            return false;

        selectPickerItem(sid, row, Qt.NoModifier);
        pickerGrid.currentIndex = row;
        pickerGrid.forceLayout();
        pickerGrid.positionViewAtIndex(row, GridView.Center);
        pickerGrid.forceActiveFocus();
        return true;
    }

    function selectPickerItem(serverId, row, modifiers) {
        if (serverId <= 0)
            return;
        var ctrl = (modifiers & Qt.ControlModifier) !== 0;
        var shift = (modifiers & Qt.ShiftModifier) !== 0;
        var selection = (ctrl || shift) ? selectedServerIds.slice() : [];

        if (shift && pickerSelectionAnchor >= 0) {
            if (!ctrl)
                selection = [];
            var first = Math.min(pickerSelectionAnchor, row);
            var last = Math.max(pickerSelectionAnchor, row);
            for (var i = first; i <= last; ++i) {
                var rangeId = pf.serverIdAtRow(i);
                if (rangeId > 0 && selection.indexOf(rangeId) < 0)
                    selection.push(rangeId);
            }
        } else if (ctrl) {
            var existing = selection.indexOf(serverId);
            if (existing >= 0)
                selection.splice(existing, 1);
            else
                selection.push(serverId);
            pickerSelectionAnchor = row;
        } else {
            selection = [serverId];
            pickerSelectionAnchor = row;
        }

        selectedServerIds = selection;
        selectedServerId = selection.indexOf(serverId) >= 0 ? serverId : (selection.length > 0 ? selection[selection.length - 1] : 0);
    }

    function selectTilesetItem(index, modifiers) {
        if (index < 0 || index >= tilesetItems.length)
            return;
        var serverId = Number(tilesetItems[index]);
        var ctrl = (modifiers & Qt.ControlModifier) !== 0;
        var shift = (modifiers & Qt.ShiftModifier) !== 0;
        var selection = ctrl ? selectedTilesetItems.slice() : [];

        if (shift && tilesetSelectionAnchor >= 0 && tilesetSelectionAnchor < tilesetItems.length) {
            var first = Math.min(tilesetSelectionAnchor, index);
            var last = Math.max(tilesetSelectionAnchor, index);
            for (var i = first; i <= last; ++i) {
                var rangeId = Number(tilesetItems[i]);
                if (selection.indexOf(rangeId) < 0)
                    selection.push(rangeId);
            }
        } else if (ctrl) {
            var existing = selection.indexOf(serverId);
            if (existing >= 0)
                selection.splice(existing, 1);
            else
                selection.push(serverId);
            tilesetSelectionAnchor = index;
        } else {
            selection = [serverId];
            tilesetSelectionAnchor = index;
        }

        selectedTilesetItems = selection;
    }

    function removeSelectedFromTileset() {
        if (curTileset === "" || selectedTilesetItems.length === 0)
            return;
        // Each removal emits tilesetsChanged and clears the grid selection.
        var selection = selectedTilesetItems.slice();
        var category = tilesetCategory;
        var name = curTileset;
        for (var i = 0; i < selection.length; ++i) {
            if (!Backend.tilesetStore.removeItem(category, name, selection[i]))
                break;
        }
    }

    /** Refreshes the palette and doodad lists and leaves the unsaved form alone. */
    function refreshDoodadLists(preferredPalette) {
        var palettes = Backend.tilesetStore.namesFor("doodad");
        doodadPaletteNames = palettes;
        var paletteIndex = palettes.indexOf(preferredPalette || doodadPaletteCombo.currentText);
        if (paletteIndex < 0 && palettes.length > 0)
            paletteIndex = 0;
        doodadPaletteCombo.currentIndex = paletteIndex;
        var palette = paletteIndex >= 0 ? palettes[paletteIndex] : "";
        var entries = palette === "" ? [] : Backend.brushStore.prefabsForPalette(palette);
        var names = [];
        for (var i = 0; i < entries.length; ++i)
            names.push(entries[i].name);
        doodadNames = names;
        doodadCombo.currentIndex = names.indexOf(curDoodad);
    }

    /** Refreshes the lists and replaces the form with the named doodad, or with an empty one. */
    function refreshDoodads(preferredPalette, preferredName) {
        refreshDoodadLists(preferredPalette);
        var nameIndex = doodadNames.indexOf(preferredName || curDoodad);
        doodadCombo.currentIndex = nameIndex;
        if (nameIndex >= 0)
            loadDoodad(doodadNames[nameIndex]);
        else
            newDoodad();
    }

    /** Follows changes made elsewhere; a doodad removed meanwhile stays in the form as a new one. */
    function followDoodadChanges() {
        if (curDoodad !== "" && !Backend.brushStore.isPrefab(curDoodad))
            curDoodad = "";
        refreshDoodadLists(curDoodad === "" ? "" : Backend.brushStore.prefabEdit(curDoodad).palette);
    }

    function resizeDoodadGrid(widthValue, heightValue) {
        var width = Math.max(1, Math.min(12, widthValue));
        var height = Math.max(1, Math.min(12, heightValue));
        var oldWidth = doodadWidth;
        var oldHeight = doodadHeight;
        function resized(oldCells) {
            var next = [];
            for (var y = 0; y < height; ++y) {
                for (var x = 0; x < width; ++x) {
                    var oldIndex = y * oldWidth + x;
                    next.push(x < oldWidth && y < oldHeight && oldCells[oldIndex] ? oldCells[oldIndex].slice() : []);
                }
            }
            return next;
        }
        var hidden = {};
        for (var floor in doodadHiddenFloorCells)
            hidden[floor] = resized(doodadHiddenFloorCells[floor]);
        doodadHiddenFloorCells = hidden;
        doodadCellItems = resized(doodadCellItems);
        doodadWidth = width;
        doodadHeight = height;
        doodadWidthField.value = width;
        doodadHeightField.value = height;
    }

    function doodadFloorLabel(floor) {
        var depth = floor - doodadFloors[0];
        return depth === 0 ? "Top floor" : depth + (depth === 1 ? " floor below" : " floors below");
    }

    function selectDoodadFloor(floor) {
        if (floor === doodadFloor)
            return;
        var hidden = Object.assign({}, doodadHiddenFloorCells);
        hidden[doodadFloor] = doodadCellItems;
        var cells = hidden[floor];
        delete hidden[floor];
        doodadHiddenFloorCells = hidden;
        doodadFloor = floor;
        doodadCellItems = cells;
    }

    function setDoodadCell(index, serverId, append) {
        if (index < 0 || index >= doodadWidth * doodadHeight)
            return;
        var cells = [];
        for (var i = 0; i < doodadCellItems.length; ++i)
            cells.push(doodadCellItems[i] ? doodadCellItems[i].slice() : []);
        if (serverId <= 0) {
            cells[index] = [];
        } else if (append) {
            if (cells[index].indexOf(serverId) < 0)
                cells[index].push(serverId);
        } else {
            cells[index] = [serverId];
        }
        doodadCellItems = cells;
    }

    function addDoodadItem(sid) {
        if (sid <= 0)
            return;
        for (var i = 0; i < dItems.count; ++i)
            if (dItems.get(i).sid === Number(sid))
                return;
        dItems.append({
            sid: Number(sid),
            chance: 100
        });
        doodadSaveError = "";
    }

    function doodadChance(chance) {
        return (doodadTotalWeight > 0 ? 100 * chance / doodadTotalWeight : 0).toFixed(1) + "%";
    }

    function newDoodad() {
        curDoodad = "";
        doodadRandomMode = true;
        doodadSaveError = "";
        dItems.clear();
        doodadCombo.currentIndex = -1;
        doodadNameField.text = "";
        doodadWidth = 2;
        doodadHeight = 2;
        doodadWidthField.value = 2;
        doodadHeightField.value = 2;
        doodadHiddenFloorCells = {};
        doodadFloors = [0];
        doodadFloor = 0;
        doodadCellItems = [[], [], [], []];
    }

    function loadDoodad(name) {
        var data = Backend.brushStore.prefabEdit(name);
        curDoodad = name;
        doodadNameField.text = name;
        doodadRandomMode = data.mode === "random";
        doodadSaveError = "";
        dItems.clear();
        var choices = data.items || [];
        for (var c = 0; c < choices.length; ++c)
            dItems.append({
                sid: Number(choices[c].id),
                chance: Number(choices[c].chance)
            });
        var width = Math.max(1, Number(data.width || 1));
        var height = Math.max(1, Number(data.height || 1));
        doodadWidth = width;
        doodadHeight = height;
        doodadWidthField.value = width;
        doodadHeightField.value = height;
        var tiles = data.tiles || [];
        var floors = Array.from(new Set(tiles.map(tile => Number(tile.dz || 0)))).sort((a, b) => a - b);
        if (floors.length === 0)
            floors.push(0);
        var cellsByFloor = {};
        for (var floor of floors)
            cellsByFloor[floor] = Array.from({length: width * height}, () => []);
        for (var t = 0; t < tiles.length; ++t) {
            var index = Number(tiles[t].dy) * width + Number(tiles[t].dx);
            if (index >= 0 && index < width * height)
                cellsByFloor[Number(tiles[t].dz || 0)][index] = (tiles[t].items || []).slice();
        }
        doodadFloors = floors;
        doodadFloor = floors[0];
        doodadCellItems = cellsByFloor[doodadFloor];
        delete cellsByFloor[doodadFloor];
        doodadHiddenFloorCells = cellsByFloor;
    }

    function saveDoodad() {
        var name = doodadNameField.text.trim();
        var palette = doodadPaletteCombo.currentText;
        doodadSaveError = "";
        if (name === "" || palette === "") {
            doodadSaveError = "Enter a name and choose a doodad palette.";
            return false;
        }
        if (doodadRandomMode) {
            var choices = [];
            for (var c = 0; c < dItems.count; ++c)
                choices.push({
                    id: dItems.get(c).sid,
                    chance: dItems.get(c).chance
                });
            var result = Backend.brushStore.saveRandomDoodad(name, palette, choices, curDoodad);
            if (!result.success) {
                doodadSaveError = result.error || "Could not save the doodad. Your changes have been kept.";
                return false;
            }
            refreshDoodads(palette, name);
            return true;
        }
        var tiles = [];
        var originX = Math.floor(doodadWidth / 2);
        var originY = Math.floor(doodadHeight / 2);
        for (var floor of doodadFloors) {
            var cells = floor === doodadFloor ? doodadCellItems : doodadHiddenFloorCells[floor];
            for (var y = 0; y < doodadHeight; ++y) {
                for (var x = 0; x < doodadWidth; ++x) {
                    var items = cells[y * doodadWidth + x] || [];
                    if (items.length > 0)
                        tiles.push({
                            dx: x - originX,
                            dy: y - originY,
                            dz: floor,
                            items: items.slice()
                        });
                }
            }
        }
        if (tiles.length === 0) {
            doodadSaveError = "Add at least one item to the grid.";
            return false;
        }
        if (Backend.brushStore.savePrefab(name, palette, tiles, curDoodad)) {
            refreshDoodads(palette, name);
            return true;
        }
        doodadSaveError = (Backend.brushStore.errorString() || "Could not save the doodad.") + " Your changes have been kept.";
        return false;
    }

    function loadGround(name) {
        curGround = name;
        groundSaveError = "";
        var d = Backend.brushStore.groundBrushEdit(name);
        zorderField.value = d.zorder;
        gItems.clear();
        for (var i = 0; i < d.items.length; ++i)
            gItems.append({
                sid: d.items[i].id,
                chance: d.items[i].chance
            });

        var sets = {
            "inner|": emptyBorderSlots()
        };
        for (var b = 0; b < d.borders.length; ++b)
            sets[d.borders[b].align + "|" + d.borders[b].to] = d.borders[b].tiles.slice();
        borderSets = sets;
        optionalBorderIds = (d.optionalTiles || emptyBorderSlots()).slice();
        optionalBorderMode = false;
        selectedBorderType = 1;
        borderTarget = "";
        borderAlign = sets["outer|"] ? "outer" : "inner";
        groundNameField.text = name;
        groundCombo.currentIndex = groundCombo.model.indexOf(name);
        alignCombo.syncFromApp();
        targetCombo.syncFromApp();
    }
    function newGround() {
        curGround = "";
        groundSaveError = "";
        groundNameField.text = "";
        zorderField.value = 3500;
        gItems.clear();
        borderSets = ({
                "inner|": emptyBorderSlots()
            });
        optionalBorderIds = emptyBorderSlots();
        optionalBorderMode = false;
        selectedBorderType = 1;
        borderTarget = "";
        borderAlign = "outer";
        alignCombo.syncFromApp();
        targetCombo.syncFromApp();
    }
    function saveGround() {
        var name = groundNameField.text.trim();
        groundSaveError = "";
        if (name === "" || gItems.count === 0) {
            groundSaveError = "Enter a name and add at least one ground item.";
            return false;
        }
        if (name !== curGround && Backend.brushStore.groundBrushNames().indexOf(name) >= 0) {
            groundSaveError = "A ground brush named \"" + name + "\" already exists. Choose another name.";
            return false;
        }
        var items = [];
        for (var i = 0; i < gItems.count; ++i)
            items.push({
                id: gItems.get(i).sid,
                chance: gItems.get(i).chance
            });

        var blocks = [];
        for (var key in borderSets) {
            var separator = key.indexOf("|");
            if (separator < 0)
                continue;
            blocks.push({
                align: key.substring(0, separator),
                to: key.substring(separator + 1),
                tiles: borderSets[key]
            });
        }
        if (Backend.brushStore.saveGroundBrush(name, zorderField.value, items, blocks, optionalBorderIds, curGround)) {
            loadGround(name);
            return true;
        }
        groundSaveError = (Backend.brushStore.errorString() || "Could not save the ground brush.") + " Your changes have been kept.";
        return false;
    }

    function requestClose() {
        inlineWallEditor.guarded(function () {
            inlineWallEditor.reset();
            root.close();
        });
    }

    Connections {
        target: Backend.brushStore
        function onBrushesChanged() {
            groundCombo.model = Backend.brushStore.groundBrushNames();
            root.followDoodadChanges();
        }
    }
    Connections {
        target: Backend.tilesetStore
        function onTilesetsChanged() {
            root.refreshTilesets(root.curTileset);
            root.followDoodadChanges();
        }
    }
    onOpened: {
        groundCombo.model = Backend.brushStore.groundBrushNames();
        newGround();
        inlineWallEditor.refreshNames();
        refreshTilesets("");
        refreshDoodads("", "");
        selectedServerIds = [];
        selectedServerId = 0;
        pickerSelectionAnchor = -1;
    }

    DmeDialog {
        id: newDoodadPaletteDialog
        title: "New Doodad Palette"
        contentItem: Column {
            width: 320
            spacing: 10
            Text {
                width: parent.width
                text: "Create a category for your custom doodads and multi-tile compositions."
                color: root.mutedColor
                font.pixelSize: 11
                wrapMode: Text.WordWrap
            }
            DmeTextField {
                id: newDoodadPaletteName
                width: parent.width
                placeholderText: "Palette name"
                onAccepted: createPaletteButton.clicked()
            }
            Text {
                id: newDoodadPaletteError
                width: parent.width
                color: "#F85149"
                font.pixelSize: 11
                wrapMode: Text.WordWrap
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 8
                DmeButton {
                    id: createPaletteButton
                    text: "Create"
                    width: 90
                    onClicked: {
                        var name = newDoodadPaletteName.text.trim();
                        if (name === "")
                            return;
                        if (!Backend.tilesetStore.newTileset("doodad", name)) {
                            newDoodadPaletteError.text = Backend.tilesetStore.errorString || "Could not create this palette.";
                            return;
                        }
                        newDoodadPaletteError.text = "";
                        newDoodadPaletteDialog.close();
                        if (root.curDoodad === "")
                            root.refreshDoodadLists(name);
                    }
                }
                DmeButton {
                    text: "Cancel"
                    width: 90
                    onClicked: newDoodadPaletteDialog.close()
                }
            }
        }
        onOpened: {
            newDoodadPaletteName.text = "";
            newDoodadPaletteError.text = "";
        }
    }

    DmeConfirmDialog {
        id: deleteTilesetDialog
        title: "Delete tileset"
        message: root.pendingDeleteCategory === "doodad" ? "Delete '" + root.pendingDeleteTileset + "' and all custom doodads stored in this palette?" : "Delete tileset '" + root.pendingDeleteTileset + "'? The source items are not deleted."
        onAccepted: {
            var category = root.pendingDeleteCategory;
            var name = root.pendingDeleteTileset;
            var emptied = category !== "doodad" || Backend.brushStore.deletePrefabsForPalette(name);
            if (emptied && Backend.tilesetStore.deleteTileset(category, name)) {
                root.curTileset = "";
                root.refreshTilesets("");
            }
            root.pendingDeleteCategory = "";
            root.pendingDeleteTileset = "";
        }
    }

    PaletteFilter {
        id: pf
        sourceModel: Backend.otbReader
        brushStore: Backend.brushStore
        sprReader: Backend.sprReader
        useDoodadPreviews: false // The picker displays individual item sprites.
        mode: "all"
        onHideInvisibleSpritesChanged: root.pickerSelectionAnchor = -1
    }

    footer: Item {
        implicitHeight: closeButton.implicitHeight + root.bottomPadding

        DmeButton {
            id: closeButton
            objectName: "brushManagerCloseButton"
            anchors {
                right: parent.right
                rightMargin: root.rightPadding
                top: parent.top
            }
            text: "Close"
            width: 90
            onClicked: root.requestClose()
        }
    }

    contentItem: Item {
        id: body
        implicitWidth: 1010
        implicitHeight: 650
        focus: true
        Keys.onEscapePressed: event => {
            event.accepted = true;
            root.requestClose();
        }

        Column {
            id: pickerCol
            width: 248
            anchors {
                left: parent.left
                top: parent.top
                bottom: parent.bottom
            }
            spacing: 6

            DmeTextField {
                id: pickerSearch
                objectName: "brushManagerPickerSearch"
                width: parent.width
                placeholderText: "Name, ID or range (12000+50)..."
                onTextChanged: {
                    pf.searchText = text;
                    root.pickerSelectionAnchor = -1;
                }
            }

            DmeCheckBox {
                id: hideInvisibleCheckBox
                objectName: "brushManagerHideInvisibleSprites"
                text: "Hide invisible sprites"
                checked: pf.hideInvisibleSprites
                onClicked: pf.hideInvisibleSprites = !checked
            }

            Row {
                id: membershipLegend
                objectName: "brushManagerMembershipLegend"
                visible: root.tab === "tilesets"
                height: 14
                spacing: 6
                Rectangle {
                    width: 14
                    height: 14
                    radius: 3
                    color: root.membershipColor
                    Text {
                        anchors.centerIn: parent
                        text: "\u2713"
                        color: root.membershipTextColor
                        font.pixelSize: 11
                        font.bold: true
                    }
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "In a tileset (hover for details)"
                    color: root.mutedColor
                    font.pixelSize: 10
                }
            }

            DmePanel {
                id: pickerPanel
                width: parent.width
                height: Math.max(140, pickerCol.height - pickerSearch.height - hideInvisibleCheckBox.height - pickerSizeRow.height - pickerCol.spacing * 3 - (membershipLegend.visible ? membershipLegend.height + pickerCol.spacing : 0))

                GridView {
                    id: pickerGrid
                    objectName: "brushManagerPickerGrid"
                    anchors.fill: parent
                    anchors.margins: 3
                    clip: true
                    cellWidth: root.pickerCellSize
                    cellHeight: root.pickerCellSize
                    model: pf

                    delegate: Rectangle {
                        id: pickerCell
                        readonly property int sid: typeof serverId !== "undefined" ? serverId : 0
                        readonly property bool selected: root.pickerItemSelected(sid)
                        readonly property var tilesetMemberships: root.pickerTilesetsByItem[sid] || []
                        readonly property bool inTileset: root.tab === "tilesets" && tilesetMemberships.length > 0
                        readonly property string itemTooltip: {
                            var aliases = Backend.brushStore.searchAliasesForServerId(sid);
                            var text = root.itemName(sid) + " (sid " + sid + ")";
                            if (aliases.length > 0)
                                text += "\nBrush: " + aliases.join(", ");
                            if (inTileset)
                                text += "\nTilesets:\n" + tilesetMemberships.join("\n");
                            return text;
                        }
                        width: root.pickerCellSize - 4
                        height: root.pickerCellSize - 4
                        color: cellMa.containsMouse ? Qt.lighter(root.cellColor, 1.18) : root.cellColor
                        border.color: selected ? root.accentColor : root.borderColor
                        border.width: selected ? 2 : 1
                        radius: 4

                        Image {
                            anchors.centerIn: parent
                            width: Math.max(32, parent.width - 10)
                            height: Math.max(32, parent.height - 10)
                            fillMode: Image.PreserveAspectFit
                            smooth: false
                            cache: false
                            source: (typeof spriteIds !== "undefined" && spriteIds.length > 0) ? Backend.sprReader.itemImageSource(spriteIds, typeof itemWidth !== "undefined" ? itemWidth : 1, typeof itemHeight !== "undefined" ? itemHeight : 1, typeof layers !== "undefined" ? layers : 1) : ""
                        }
                        Rectangle {
                            anchors {
                                right: parent.right
                                bottom: parent.bottom
                                margins: 2
                            }
                            width: idLabel.implicitWidth + 6
                            height: idLabel.implicitHeight + 2
                            radius: 2
                            color: "#CC0D1117"
                            Text {
                                id: idLabel
                                anchors.centerIn: parent
                                text: typeof serverId !== "undefined" ? serverId : ""
                                color: root.textColor
                                font.pixelSize: 9
                            }
                        }

                        Rectangle {
                            objectName: "brushManagerMembershipBadge"
                            visible: pickerCell.inTileset
                            anchors.top: parent.top
                            anchors.right: parent.right
                            anchors.margins: 3
                            width: 14
                            height: 14
                            radius: 3
                            color: root.membershipColor
                            Text {
                                anchors.centerIn: parent
                                text: "\u2713"
                                color: root.membershipTextColor
                                font.pixelSize: 11
                                font.bold: true
                            }
                        }

                        MouseArea {
                            id: cellMa
                            anchors.fill: parent
                            hoverEnabled: true
                            drag.target: dragGhost
                            onPressed: mouse => {
                                pickerGrid.forceActiveFocus();
                                root.selectPickerItem(parent.sid, index, mouse.modifiers);
                                dragGhost.sid = parent.sid;
                                dragGhost.source = parent.children[0].source;
                                var p = mapToItem(body, mouse.x, mouse.y);
                                dragGhost.x = p.x - 16;
                                dragGhost.y = p.y - 16;
                            }
                            drag.onActiveChanged: dragGhost.visible = drag.active
                            onReleased: {
                                if (dragGhost.visible)
                                    dragGhost.Drag.drop();
                                dragGhost.visible = false;
                            }
                            onClicked: mouse => {
                                if (root.tab === "wall" && !(mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)))
                                    inlineWallEditor.addPickerIds([parent.sid]);
                                else if (root.tab === "doodad" && root.doodadRandomMode && !(mouse.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)))
                                    root.addDoodadItem(parent.sid);
                            }
                            onDoubleClicked: {
                                if (root.tab === "tilesets")
                                    root.addSelectedToTileset();
                                else if (root.tab === "ground")
                                    root.addBorderVariant(root.selectedBorderType, parent.sid);
                            }
                            ToolTip.visible: containsMouse
                            ToolTip.delay: 450
                            ToolTip.text: pickerCell.itemTooltip
                        }
                    }
                }
                DmeScrollBar {
                    anchors {
                        right: parent.right
                        top: parent.top
                        bottom: parent.bottom
                    }
                    anchors.margins: 2
                    flickable: pickerGrid
                }
            }

            Row {
                id: pickerSizeRow
                width: parent.width
                height: 32
                spacing: 7

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Size"
                    color: root.mutedColor
                    font.pixelSize: 11
                }
                Slider {
                    id: pickerScaleSlider
                    anchors.verticalCenter: parent.verticalCenter
                    width: 135
                    from: 40
                    to: 76
                    stepSize: 4
                    value: root.pickerCellSize
                    snapMode: Slider.SnapAlways
                    onMoved: root.pickerCellSize = Math.round(value)
                    background: Rectangle {
                        x: pickerScaleSlider.leftPadding
                        y: pickerScaleSlider.topPadding + pickerScaleSlider.availableHeight / 2 - height / 2
                        width: pickerScaleSlider.availableWidth
                        height: 4
                        radius: 2
                        color: root.borderColor
                        Rectangle {
                            width: pickerScaleSlider.visualPosition * parent.width
                            height: parent.height
                            radius: 2
                            color: root.accentColor
                        }
                    }
                    handle: Rectangle {
                        x: pickerScaleSlider.leftPadding + pickerScaleSlider.visualPosition * (pickerScaleSlider.availableWidth - width)
                        y: pickerScaleSlider.topPadding + pickerScaleSlider.availableHeight / 2 - height / 2
                        width: 14
                        height: 14
                        radius: 7
                        color: root.textColor
                        border.width: 2
                        border.color: root.accentColor
                    }
                    TibiaSkin.TibiaSliderSkin {
                        control: pickerScaleSlider
                    }
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.selectedServerIds.length > 1 ? root.selectedServerIds.length + " selected" : root.pickerCellSize + " px"
                    color: root.selectedServerIds.length > 1 ? root.accentColor : root.mutedColor
                    font.pixelSize: 10
                }
            }
        }

        Column {
            id: editorColumn
            anchors {
                left: pickerCol.right
                right: parent.right
                top: parent.top
            }
            anchors.leftMargin: 10
            spacing: 8

            Row {
                spacing: 6
                DmeButton {
                    text: "Tilesets"
                    width: 100
                    checked: root.tab === "tilesets"
                    opacity: root.tab === "tilesets" ? 1.0 : 0.65
                    onClicked: root.tab = "tilesets"
                }
                DmeButton {
                    text: "Ground brush"
                    width: 110
                    checked: root.tab === "ground"
                    opacity: root.tab === "ground" ? 1.0 : 0.65
                    onClicked: root.tab = "ground"
                }
                DmeButton {
                    text: "Wall brush"
                    objectName: "brushManagerWallTab"
                    width: 110
                    checked: root.tab === "wall"
                    opacity: root.tab === "wall" ? 1.0 : 0.65
                    onClicked: root.tab = "wall"
                }
                DmeButton {
                    text: "Doodad composer"
                    width: 130
                    checked: root.tab === "doodad"
                    opacity: root.tab === "doodad" ? 1.0 : 0.65
                    onClicked: root.tab = "doodad"
                }
                DmeButton {
                    text: root.tab === "wall" ? "Learn from map" : "Advanced / Learn"
                    width: 145
                    onClicked: {
                        if (root.tab === "wall")
                            inlineWallEditor.learnSelection();
                        else {
                            advancedEditor.kind = root.tab === "doodad" ? "doodads" : "carpets";
                            advancedEditor.open();
                        }
                    }
                }
            }

            DmeSeparator {
                width: parent.width
            }

            Text {
                text: "Double-click a preview sprite to find it in the picker on the left."
                color: root.mutedColor
                font.pixelSize: 11
            }

            Column {
                visible: root.tab === "tilesets"
                spacing: 10
                width: parent.width

                Text {
                    text: "Tileset Manager"
                    color: root.textColor
                    font {
                        pixelSize: 17
                        bold: true
                    }
                }
                Text {
                    width: parent.width
                    text: "Organize the categories shown in every palette. Use Ctrl to select individual items and Shift to select a range in either grid. Double-click picker items or use Add selected to add them; press Delete or use Remove selected to remove tileset items."
                    color: root.mutedColor
                    font.pixelSize: 11
                    wrapMode: Text.WordWrap
                }

                Row {
                    spacing: 8
                    Text {
                        text: "Palette"
                        color: root.mutedColor
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    DmeComboBox {
                        id: tilesetCategoryCombo
                        objectName: "brushManagerTilesetCategoryCombo"
                        width: 150
                        model: root.tilesetCategoryLabels
                        currentIndex: 0
                        onActivated: index => {
                            root.tilesetCategory = root.tilesetCategoryCodes[index];
                            root.curTileset = "";
                            root.refreshTilesets("");
                        }
                    }
                    Text {
                        text: "Tileset"
                        color: root.mutedColor
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    DmeComboBox {
                        id: tilesetCombo
                        objectName: "brushManagerTilesetCombo"
                        width: 220
                        model: root.tilesetNames
                        onActivated: index => root.loadTileset(index >= 0 ? root.tilesetNames[index] : "")
                    }
                    DmeButton {
                        text: "New"
                        objectName: "brushManagerNewTileset"
                        width: 70
                        height: tilesetCombo.height
                        onClicked: {
                            root.loadTileset("");
                            tilesetCombo.currentIndex = -1;
                            tilesetNameField.forceActiveFocus();
                        }
                    }
                }

                Row {
                    spacing: 8
                    Text {
                        text: root.curTileset === "" ? "New name" : "Name"
                        color: root.mutedColor
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    DmeTextField {
                        id: tilesetNameField
                        objectName: "brushManagerTilesetName"
                        width: 260
                        placeholderText: "Tileset name"
                        onAccepted: root.saveTilesetName()
                    }
                    DmeButton {
                        text: root.curTileset === "" ? "Create" : "Rename"
                        width: 90
                        height: tilesetNameField.height
                        enabled: tilesetNameField.text.trim() !== ""
                        onClicked: root.saveTilesetName()
                    }
                    DmeButton {
                        text: "Delete tileset"
                        width: 110
                        height: tilesetNameField.height
                        variant: "danger"
                        enabled: root.curTileset !== ""
                        onClicked: {
                            root.pendingDeleteCategory = root.tilesetCategory;
                            root.pendingDeleteTileset = root.curTileset;
                            deleteTilesetDialog.open();
                        }
                    }
                }

                DmePanel {
                    width: parent.width
                    height: 430

                    Item {
                        anchors.fill: parent
                        anchors.margins: 10

                        Text {
                            id: emptyTilesetText
                            anchors.centerIn: parent
                            visible: root.curTileset === "" || root.tilesetItems.length === 0
                            text: root.curTileset === "" ? "Create or select a tileset" : "This tileset is empty\nDrop or add items from the picker"
                            color: root.mutedColor
                            horizontalAlignment: Text.AlignHCenter
                        }

                        GridView {
                            id: tilesetGrid
                            objectName: "brushManagerTilesetGrid"
                            anchors.fill: parent
                            anchors.bottomMargin: 42
                            clip: true
                            cellWidth: 76
                            cellHeight: 82
                            model: root.tilesetItems
                            Keys.enabled: root.tab === "tilesets"
                            Keys.onDeletePressed: event => {
                                root.removeSelectedFromTileset();
                                event.accepted = true;
                            }

                            delegate: Rectangle {
                                required property var modelData
                                required property int index
                                readonly property bool selected: root.selectedTilesetItems.indexOf(Number(modelData)) >= 0
                                width: 70
                                height: 76
                                radius: 5
                                color: selected ? ("#163B2C") : root.cellColor
                                border.width: selected ? 2 : 1
                                border.color: selected ? root.accentColor : root.borderColor
                                Image {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    anchors.top: parent.top
                                    anchors.topMargin: 7
                                    width: 48
                                    height: 48
                                    fillMode: Image.PreserveAspectFit
                                    smooth: false
                                    cache: true
                                    source: root.iconSrc(Number(modelData))
                                }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    anchors.bottom: parent.bottom
                                    anchors.bottomMargin: 4
                                    text: Number(modelData)
                                    color: root.mutedColor
                                    font.pixelSize: 10
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: mouse => {
                                        tilesetGrid.forceActiveFocus();
                                        root.selectTilesetItem(index, mouse.modifiers);
                                    }
                                    onDoubleClicked: root.revealPickerItem(modelData)
                                    ToolTip.visible: containsMouse
                                    ToolTip.delay: 500
                                    ToolTip.text: root.itemName(Number(modelData)) + " (sid " + Number(modelData) + ")"
                                }
                            }
                        }

                        DropArea {
                            anchors.fill: tilesetGrid
                            onDropped: drop => {
                                if (root.curTileset !== "" && drop.source.sid > 0 && Backend.tilesetStore.addItem(root.tilesetCategory, root.curTileset, drop.source.sid))
                                    root.loadTileset(root.curTileset);
                            }
                        }

                        Row {
                            anchors.left: parent.left
                            anchors.bottom: parent.bottom
                            spacing: 8
                            DmeButton {
                                text: root.selectedServerIds.length > 1 ? "Add selected (" + root.selectedServerIds.length + ")" : "Add selected"
                                width: root.selectedServerIds.length > 1 ? 135 : 110
                                enabled: root.curTileset !== "" && root.selectedServerIds.length > 0
                                onClicked: root.addSelectedToTileset()
                            }
                            DmeButton {
                                objectName: "brushManagerRemoveSelected"
                                text: root.selectedTilesetItems.length > 1 ? "Remove selected (" + root.selectedTilesetItems.length + ")" : "Remove selected"
                                width: root.selectedTilesetItems.length > 1 ? 155 : 130
                                enabled: root.curTileset !== "" && root.selectedTilesetItems.length > 0
                                onClicked: root.removeSelectedFromTileset()
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: root.curTileset === "" ? "" : root.tilesetItems.length + " items"
                                color: root.mutedColor
                            }
                        }
                    }
                }
            }

            Column {
                visible: root.tab === "doodad"
                spacing: 10
                width: parent.width

                Text {
                    text: "Doodad Composer"
                    color: root.textColor
                    font {
                        pixelSize: 17
                        bold: true
                    }
                }
                Text {
                    width: parent.width
                    text: root.doodadRandomMode ? "Click items in the picker on the left to add choices. Each map placement picks one item using its weight. Equal weights give equal chances; weight 0 disables an item." : "Build a fixed multi-tile doodad. Set the footprint, then drop item pieces into the grid. Dropping several items on one cell creates a stack."
                    color: root.mutedColor
                    font.pixelSize: 11
                    wrapMode: Text.WordWrap
                }

                Row {
                    spacing: 8
                    Text {
                        text: "Doodad palette"
                        color: root.mutedColor
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    DmeComboBox {
                        id: doodadPaletteCombo
                        width: 210
                        model: root.doodadPaletteNames
                        onActivated: {
                            if (root.curDoodad === "")
                                root.refreshDoodadLists(currentText);
                            else
                                root.refreshDoodads(currentText, "");
                        }
                    }
                    DmeButton {
                        text: "New palette"
                        width: 100
                        onClicked: newDoodadPaletteDialog.open()
                    }
                    Text {
                        text: "Doodad"
                        color: root.mutedColor
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    DmeComboBox {
                        id: doodadCombo
                        width: 190
                        model: root.doodadNames
                        onActivated: index => {
                            if (index >= 0)
                                root.loadDoodad(root.doodadNames[index]);
                        }
                    }
                    DmeButton {
                        text: "New"
                        width: 64
                        onClicked: root.newDoodad()
                    }
                }

                Row {
                    spacing: 8
                    Text {
                        text: "Placement"
                        color: root.mutedColor
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    DmeComboBox {
                        objectName: "brushManagerDoodadMode"
                        width: 210
                        model: ["Random items", "Multi-tile grid"]
                        currentIndex: root.doodadRandomMode ? 0 : 1
                        onActivated: index => {
                            root.doodadRandomMode = index === 0;
                            currentIndex = Qt.binding(() => root.doodadRandomMode ? 0 : 1);
                            root.doodadSaveError = "";
                        }
                    }
                    DmeButton {
                        objectName: "brushManagerDoodadAddSelected"
                        visible: root.doodadRandomMode
                        text: "Add selected"
                        width: 110
                        enabled: root.selectedServerIds.length > 0
                        onClicked: {
                            for (var i = 0; i < root.selectedServerIds.length; ++i)
                                root.addDoodadItem(root.selectedServerIds[i]);
                        }
                    }
                    DmeComboBox {
                        objectName: "brushManagerDoodadFloor"
                        visible: !root.doodadRandomMode && root.doodadFloors.length > 1
                        width: 130
                        model: root.doodadFloors.map(floor => root.doodadFloorLabel(floor))
                        currentIndex: root.doodadFloors.indexOf(root.doodadFloor)
                        onActivated: index => {
                            root.selectDoodadFloor(root.doodadFloors[index]);
                            currentIndex = Qt.binding(() => root.doodadFloors.indexOf(root.doodadFloor));
                        }
                    }
                }

                Row {
                    spacing: 8
                    Text {
                        text: "Name"
                        color: root.mutedColor
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    DmeTextField {
                        id: doodadNameField
                        objectName: "brushManagerDoodadName"
                        width: 220
                        placeholderText: "Custom doodad name"
                    }
                    Text {
                        visible: !root.doodadRandomMode
                        text: "Width"
                        color: root.mutedColor
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    DmeSpinBox {
                        id: doodadWidthField
                        objectName: "brushManagerDoodadWidth"
                        visible: !root.doodadRandomMode
                        width: 72
                        from: 1
                        to: 12
                        value: 2
                        onValueModified: root.resizeDoodadGrid(value, root.doodadHeight)
                    }
                    Text {
                        visible: !root.doodadRandomMode
                        text: "Height"
                        color: root.mutedColor
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    DmeSpinBox {
                        id: doodadHeightField
                        objectName: "brushManagerDoodadHeight"
                        visible: !root.doodadRandomMode
                        width: 72
                        from: 1
                        to: 12
                        value: 2
                        onValueModified: root.resizeDoodadGrid(root.doodadWidth, value)
                    }
                    DmeButton {
                        text: root.doodadRandomMode ? "Clear items" : "Clear grid"
                        width: 90
                        onClicked: {
                            if (root.doodadRandomMode) {
                                dItems.clear();
                                return;
                            }
                            var cells = [];
                            for (var i = 0; i < root.doodadWidth * root.doodadHeight; ++i)
                                cells.push([]);
                            root.doodadCellItems = cells;
                        }
                    }
                }

                DmePanel {
                    visible: root.doodadRandomMode
                    width: parent.width
                    height: Math.max(160, body.height - 320 - (root.doodadSaveError !== "" ? 34 : 0))

                    Row {
                        id: doodadItemsHeader
                        x: 12
                        y: 8
                        spacing: 8
                        Text {
                            width: parent.parent.width - 324
                            text: "Item"
                            color: root.mutedColor
                        }
                        Text {
                            width: 100
                            text: "Weight"
                            color: root.mutedColor
                        }
                        Text {
                            width: 70
                            text: "Chance"
                            color: root.mutedColor
                        }
                    }
                    ListView {
                        id: doodadItemsList
                        objectName: "brushManagerDoodadItemsList"
                        anchors {
                            left: parent.left
                            right: parent.right
                            top: doodadItemsHeader.bottom
                            bottom: parent.bottom
                            margins: 8
                        }
                        clip: true
                        spacing: 4
                        model: dItems
                        ScrollBar.vertical: ScrollBar {}
                        delegate: Rectangle {
                            id: doodadChoice
                            required property int index
                            required property int sid
                            required property int chance
                            objectName: "brushManagerDoodadItem" + index
                            width: doodadItemsList.width - 12
                            height: 64
                            radius: 5
                            color: root.cellColor
                            border.color: root.borderColor
                            Row {
                                anchors {
                                    fill: parent
                                    margins: 6
                                }
                                spacing: 8
                                Item {
                                    width: 52
                                    height: 52
                                    Image {
                                        anchors.fill: parent
                                        source: root.iconSrc(doodadChoice.sid)
                                        fillMode: Image.PreserveAspectFit
                                        smooth: false
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        onDoubleClicked: root.revealPickerItem(doodadChoice.sid)
                                        ToolTip.visible: containsMouse
                                        ToolTip.text: "Double-click to find in the picker"
                                    }
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: doodadChoice.width - 358
                                    text: root.itemName(doodadChoice.sid) + " (" + doodadChoice.sid + ")"
                                    color: root.textColor
                                    elide: Text.ElideRight
                                }
                                DmeSpinBox {
                                    objectName: "brushManagerDoodadWeight" + doodadChoice.index
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 100
                                    from: 0
                                    to: 1000000
                                    value: doodadChoice.chance
                                    onValueModified: {
                                        dItems.setProperty(doodadChoice.index, "chance", value);
                                        root.doodadSaveError = "";
                                    }
                                }
                                Text {
                                    objectName: "brushManagerDoodadChance" + doodadChoice.index
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 70
                                    text: root.doodadChance(doodadChoice.chance)
                                    color: root.mutedColor
                                }
                                DmeButton {
                                    objectName: "brushManagerDoodadRemove" + doodadChoice.index
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 70
                                    text: "Remove"
                                    onClicked: dItems.remove(doodadChoice.index)
                                }
                            }
                        }
                        Text {
                            anchors.centerIn: parent
                            width: parent.width - 24
                            visible: dItems.count === 0
                            text: "Click an item in the left picker to add it here."
                            horizontalAlignment: Text.AlignHCenter
                            wrapMode: Text.WordWrap
                            color: root.mutedColor
                        }
                    }
                    DropArea {
                        anchors.fill: parent
                        onDropped: drop => {
                            if (drop.source)
                                root.addDoodadItem(drop.source.sid);
                        }
                    }
                }

                DmePanel {
                    visible: !root.doodadRandomMode
                    width: parent.width
                    height: Math.max(160, body.height - 320 - (root.doodadSaveError !== "" ? 34 : 0))

                    Flickable {
                        id: doodadFlick
                        anchors.fill: parent
                        anchors.margins: 12
                        clip: true
                        contentWidth: Math.max(width, doodadGrid.width)
                        contentHeight: Math.max(height, doodadGrid.height)

                        Grid {
                            id: doodadGrid
                            x: Math.max(0, (doodadFlick.width - width) / 2)
                            y: Math.max(0, (doodadFlick.height - height) / 2)
                            columns: root.doodadWidth
                            spacing: 5
                            width: root.doodadWidth * 70 + Math.max(0, root.doodadWidth - 1) * spacing
                            height: root.doodadHeight * 70 + Math.max(0, root.doodadHeight - 1) * spacing

                            Repeater {
                                model: root.doodadWidth * root.doodadHeight
                                delegate: Rectangle {
                                    required property int index
                                    objectName: "brushManagerDoodadCell" + index
                                    readonly property var ids: root.doodadCellItems[index] || []
                                    width: 70
                                    height: 70
                                    radius: 5
                                    clip: true
                                    color: doodadDrop.containsDrag ? ("#163B2C") : root.cellColor
                                    border.width: doodadDrop.containsDrag ? 2 : 1
                                    border.color: doodadDrop.containsDrag ? root.accentColor : root.borderColor

                                    Image {
                                        anchors.centerIn: parent
                                        width: 56
                                        height: 56
                                        fillMode: Image.PreserveAspectFit
                                        smooth: false
                                        cache: true
                                        source: parent.ids.length > 0 ? root.iconSrc(parent.ids[parent.ids.length - 1]) : ""
                                    }
                                    Text {
                                        anchors.centerIn: parent
                                        visible: parent.ids.length === 0
                                        text: (index % root.doodadWidth) + "," + Math.floor(index / root.doodadWidth)
                                        color: root.mutedColor
                                        font.pixelSize: 10
                                    }
                                    Rectangle {
                                        visible: parent.ids.length > 1
                                        anchors.right: parent.right
                                        anchors.top: parent.top
                                        anchors.margins: 4
                                        width: 20
                                        height: 18
                                        radius: 9
                                        color: root.accentColor
                                        Text {
                                            anchors.centerIn: parent
                                            text: parent.parent.ids.length
                                            color: "white"
                                            font {
                                                pixelSize: 10
                                                bold: true
                                            }
                                        }
                                    }
                                    DropArea {
                                        id: doodadDrop
                                        anchors.fill: parent
                                        onDropped: drop => root.setDoodadCell(index, drop.source.sid, true)
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                                        hoverEnabled: true
                                        onClicked: mouse => {
                                            if (mouse.button === Qt.RightButton)
                                                root.setDoodadCell(index, 0, false);
                                        }
                                        onDoubleClicked: mouse => {
                                            if (mouse.button === Qt.LeftButton && parent.ids.length > 0)
                                                root.revealPickerItem(parent.ids[parent.ids.length - 1]);
                                        }
                                        ToolTip.visible: containsMouse && parent.ids.length > 0
                                        ToolTip.delay: 500
                                        ToolTip.text: parent.ids.map(function (id) {
                                            return root.itemName(id) + " (" + id + ")";
                                        }).join("\n") + "\nRight-click to clear"
                                    }
                                }
                            }
                        }
                    }
                }

                Row {
                    spacing: 8
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: root.doodadRandomMode ? dItems.count + " item choices" : root.doodadWidth + " x " + root.doodadHeight + " tiles (" + (root.doodadWidth * 32) + " x " + (root.doodadHeight * 32) + " px)"
                        color: root.mutedColor
                    }
                    Item {
                        width: 12
                        height: 1
                    }
                    DmeButton {
                        objectName: "brushManagerDoodadSave"
                        text: root.curDoodad === "" ? "Create doodad" : "Save doodad"
                        width: 120
                        enabled: doodadNameField.text.trim() !== "" && doodadPaletteCombo.currentIndex >= 0 && (!root.doodadRandomMode || root.doodadTotalWeight > 0)
                        onClicked: root.saveDoodad()
                    }
                    DmeButton {
                        objectName: "brushManagerDoodadDelete"
                        text: "Delete"
                        width: 80
                        variant: "danger"
                        enabled: root.curDoodad !== ""
                        onClicked: {
                            var palette = doodadPaletteCombo.currentText;
                            if (Backend.brushStore.deletePrefab(root.curDoodad))
                                root.refreshDoodads(palette, "");
                            else
                                root.doodadSaveError = Backend.brushStore.errorString();
                        }
                    }
                }
                Text {
                    objectName: "brushManagerDoodadSaveError"
                    visible: root.doodadSaveError !== ""
                    text: root.doodadSaveError
                    width: parent.width
                    wrapMode: Text.WordWrap
                    color: "#F85149"
                    font.pixelSize: 11
                }
            }

            Column {
                visible: root.tab === "ground"
                spacing: 6
                width: parent.width

                Row {
                    spacing: 6
                    DmeComboBox {
                        id: groundCombo
                        objectName: "brushManagerGroundCombo"
                        width: 150
                        height: 23
                        onActivated: root.loadGround(model[currentIndex])
                    }
                    DmeButton {
                        text: "New"
                        width: 60
                        onClicked: root.newGround()
                    }
                    DmeButton {
                        text: "Remove"
                        width: 60
                        enabled: root.curGround !== ""
                        onClicked: {
                            if (Backend.brushStore.deleteGroundBrush(root.curGround))
                                root.newGround();
                            else
                                root.groundSaveError = Backend.brushStore.errorString();
                        }
                    }
                }
                Row {
                    spacing: 6
                    Text {
                        text: "Name"
                        color: root.mutedColor
                        font.pixelSize: 11
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    DmeTextField {
                        id: groundNameField
                        objectName: "brushManagerGroundName"
                        width: 150
                        height: 22
                    }
                    Text {
                        text: "Z-order"
                        color: root.mutedColor
                        font.pixelSize: 11
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    DmeSpinBox {
                        id: zorderField
                        width: 80
                        from: 0
                        to: 65535
                        value: 3500
                    }
                }

                Text {
                    text: "Ground items (drop an item; weight = chance)"
                    color: root.mutedColor
                    font.pixelSize: 11
                }
                Rectangle {
                    width: parent.width
                    height: 66
                    color: gDrop.containsDrag ? Qt.darker(root.accentColor, 2.3) : root.cellColor
                    border.color: gDrop.containsDrag ? root.accentColor : root.borderColor
                    border.width: 1

                    DropArea {
                        id: gDrop
                        anchors.fill: parent
                        onDropped: drop => {
                            var sid = drop.source.sid;
                            if (sid > 0)
                                gItems.append({
                                    sid: sid,
                                    chance: 10
                                });
                        }
                    }
                    ListView {
                        anchors.fill: parent
                        anchors.margins: 4
                        orientation: ListView.Horizontal
                        spacing: 4
                        clip: true
                        model: ListModel {
                            id: gItems
                            objectName: "brushManagerGroundItems"
                        }
                        delegate: Column {
                            spacing: 1
                            Image {
                                objectName: "brushManagerGroundItem" + index
                                width: 32
                                height: 32
                                smooth: false
                                cache: false
                                fillMode: Image.PreserveAspectFit
                                source: root.iconSrc(sid)
                                MouseArea {
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                                    ToolTip.visible: containsMouse
                                    ToolTip.delay: 450
                                    ToolTip.text: "Server ID: " + sid
                                    onClicked: mouse => {
                                        if (mouse.button === Qt.RightButton)
                                            gItems.remove(index);
                                    }
                                    onDoubleClicked: mouse => {
                                        if (mouse.button === Qt.LeftButton)
                                            root.revealPickerItem(sid);
                                    }
                                }
                            }
                            DmeSpinBox {
                                width: 44
                                height: 18
                                from: 1
                                to: 1000
                                value: chance
                                onValueModified: gItems.setProperty(index, "chance", value)
                            }
                        }
                    }
                }

                Text {
                    text: "Borders (drop tiles; right click clears a slot)"
                    color: root.mutedColor
                    font.pixelSize: 11
                }

                Row {
                    spacing: 6
                    Text {
                        text: "Alignment:"
                        color: root.mutedColor
                        font.pixelSize: 11
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    DmeComboBox {
                        id: alignCombo
                        width: 145
                        height: 23
                        model: ["Outside ground", "Inside ground", "Optional border"]
                        function syncFromApp() {
                            currentIndex = root.optionalBorderMode ? 2 : (root.borderAlign === "outer" ? 0 : 1);
                        }
                        onActivated: {
                            root.optionalBorderMode = currentIndex === 2;
                            if (!root.optionalBorderMode)
                                root.borderAlign = currentIndex === 0 ? "outer" : "inner";
                        }
                    }
                    Text {
                        text: "Border target:"
                        color: root.mutedColor
                        font.pixelSize: 11
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    DmeComboBox {
                        id: targetCombo
                        width: 190
                        height: 23
                        enabled: !root.optionalBorderMode
                        property var keys: []
                        function syncFromApp() {
                            keys = root.borderTargetKeys();
                            model = keys.map(function (k) {
                                return root.borderTargetLabel(k);
                            });
                            var idx = keys.indexOf(root.borderTarget);
                            currentIndex = idx >= 0 ? idx : 0;
                        }
                        onActivated: root.borderTarget = keys[currentIndex]
                    }
                }
                Text {
                    visible: root.optionalBorderMode
                    text: "Used by RME's Optional Border Tool on explicitly marked tiles."
                    color: root.mutedColor
                    font.pixelSize: 10
                }
                Row {
                    spacing: 14
                    height: 5 * 50 - 6

                    Item {
                        width: 5 * 50 - 6
                        height: 5 * 50 - 6

                        Rectangle {
                            objectName: "brushManagerGroundPreview"
                            x: 2 * 50
                            y: 2 * 50
                            width: 44
                            height: 44
                            color: root.panelColor
                            border.color: root.borderColor
                            border.width: 1
                            Image {
                                anchors.centerIn: parent
                                width: 32
                                height: 32
                                smooth: false
                                cache: false
                                fillMode: Image.PreserveAspectFit
                                source: gItems.count > 0 ? root.iconSrc(gItems.get(0).sid) : ""
                            }
                            Text {
                                anchors.centerIn: parent
                                visible: gItems.count === 0
                                text: "Ground"
                                color: root.mutedColor
                                font.pixelSize: 9
                            }
                            MouseArea {
                                anchors.fill: parent
                                hoverEnabled: true
                                ToolTip.visible: containsMouse && gItems.count > 0
                                ToolTip.delay: 450
                                ToolTip.text: gItems.count > 0 ? "Server ID: " + gItems.get(0).sid : ""
                                onDoubleClicked: {
                                    if (gItems.count > 0)
                                        root.revealPickerItem(gItems.get(0).sid);
                                }
                            }
                        }

                        Repeater {
                            // Labels describe preview positions; stored types point toward neighbouring ground.
                            // Keep the stored types and sprite mappings unchanged.
                            model: [
                                {
                                    bt: 9,
                                    lab: "DSE",
                                    cx: 4,
                                    cy: 4
                                },
                                {
                                    bt: 1,
                                    lab: "S",
                                    cx: 2,
                                    cy: 4
                                },
                                {
                                    bt: 10,
                                    lab: "DSW",
                                    cx: 0,
                                    cy: 4
                                },
                                {
                                    bt: 5,
                                    lab: "CSE",
                                    cx: 3,
                                    cy: 3
                                },
                                {
                                    bt: 6,
                                    lab: "CSW",
                                    cx: 1,
                                    cy: 3
                                },
                                {
                                    bt: 4,
                                    lab: "E",
                                    cx: 4,
                                    cy: 2
                                },
                                {
                                    bt: 2,
                                    lab: "W",
                                    cx: 0,
                                    cy: 2
                                },
                                {
                                    bt: 7,
                                    lab: "CNE",
                                    cx: 3,
                                    cy: 1
                                },
                                {
                                    bt: 8,
                                    lab: "CNW",
                                    cx: 1,
                                    cy: 1
                                },
                                {
                                    bt: 12,
                                    lab: "DNE",
                                    cx: 4,
                                    cy: 0
                                },
                                {
                                    bt: 3,
                                    lab: "N",
                                    cx: 2,
                                    cy: 0
                                },
                                {
                                    bt: 11,
                                    lab: "DNW",
                                    cx: 0,
                                    cy: 0
                                }
                            ]
                            delegate: Rectangle {
                                required property var modelData
                                objectName: "brushManagerBorderSlot" + modelData.bt
                                x: modelData.cx * 50
                                y: modelData.cy * 50
                                width: 44
                                height: 44
                                color: slotDrop.containsDrag ? Qt.darker(root.accentColor, 2.3) : root.cellColor
                                border.color: slotDrop.containsDrag || root.selectedBorderType === modelData.bt ? root.accentColor : root.borderColor
                                border.width: root.selectedBorderType === modelData.bt ? 2 : 1

                                Image {
                                    anchors.centerIn: parent
                                    width: 32
                                    height: 32
                                    smooth: false
                                    cache: false
                                    fillMode: Image.PreserveAspectFit
                                    source: root.iconSrc(root.borderPrimaryId(modelData.bt))
                                }
                                Text {
                                    anchors {
                                        left: parent.left
                                        top: parent.top
                                        margins: 1
                                    }
                                    text: modelData.lab
                                    color: root.mutedColor
                                    font.pixelSize: 8
                                }
                                Rectangle {
                                    anchors {
                                        right: parent.right
                                        top: parent.top
                                        margins: 2
                                    }
                                    visible: (root.borderSlots[modelData.bt] || []).length > 1
                                    width: 16
                                    height: 14
                                    radius: 7
                                    color: root.accentColor
                                    Text {
                                        anchors.centerIn: parent
                                        text: (root.borderSlots[modelData.bt] || []).length
                                        color: "white"
                                        font.pixelSize: 8
                                        font.bold: true
                                    }
                                }
                                DropArea {
                                    id: slotDrop
                                    anchors.fill: parent
                                    onDropped: drop => root.addBorderVariant(modelData.bt, drop.source.sid)
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                                    ToolTip.visible: containsMouse && root.borderPrimaryId(modelData.bt) > 0
                                    ToolTip.delay: 450
                                    ToolTip.text: "Server ID: " + root.borderPrimaryId(modelData.bt)
                                    onClicked: mouse => {
                                        root.selectedBorderType = modelData.bt;
                                        if (mouse.button === Qt.RightButton)
                                            root.clearBorderSlot(modelData.bt);
                                    }
                                    onDoubleClicked: mouse => {
                                        if (mouse.button === Qt.LeftButton)
                                            root.revealPickerItem(root.borderPrimaryId(modelData.bt));
                                    }
                                }
                            }
                        }
                    }

                    Column {
                        width: 330
                        height: parent.height
                        spacing: 6

                        Text {
                            text: "Variants for selected slot"
                            color: root.textColor
                            font.pixelSize: 12
                            font.bold: true
                        }
                        Text {
                            width: parent.width
                            text: "Drop items onto a border slot or double-click a picker item to add it to the selected slot. Weight controls how often each variant is used."
                            color: root.mutedColor
                            font.pixelSize: 10
                            wrapMode: Text.WordWrap
                        }
                        Rectangle {
                            width: parent.width
                            height: 142
                            color: root.cellColor
                            border.color: root.borderColor
                            border.width: 1

                            Text {
                                anchors.centerIn: parent
                                visible: root.borderVariants.length === 0
                                text: "No variants in this slot"
                                color: root.mutedColor
                                font.pixelSize: 10
                            }
                            ListView {
                                anchors.fill: parent
                                anchors.margins: 5
                                spacing: 4
                                clip: true
                                model: root.borderVariants
                                delegate: Row {
                                    required property var modelData
                                    required property int index
                                    spacing: 6
                                    height: 38
                                    Image {
                                        objectName: "brushManagerBorderVariant" + index
                                        width: 32
                                        height: 32
                                        smooth: false
                                        cache: false
                                        fillMode: Image.PreserveAspectFit
                                        source: root.iconSrc(Number(modelData.id))
                                        MouseArea {
                                            anchors.fill: parent
                                            hoverEnabled: true
                                            ToolTip.visible: containsMouse
                                            ToolTip.delay: 450
                                            ToolTip.text: "Server ID: " + Number(modelData.id)
                                            onDoubleClicked: root.revealPickerItem(modelData.id)
                                        }
                                    }
                                    Text {
                                        width: 76
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: "ID " + Number(modelData.id)
                                        color: root.textColor
                                        font.pixelSize: 10
                                    }
                                    Text {
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: "Weight"
                                        color: root.mutedColor
                                        font.pixelSize: 10
                                    }
                                    DmeSpinBox {
                                        width: 66
                                        height: 24
                                        anchors.verticalCenter: parent.verticalCenter
                                        from: 1
                                        to: 10000
                                        value: Number(modelData.chance || 100)
                                        onValueModified: root.setBorderVariantChance(root.selectedBorderType, index, value)
                                    }
                                    DmeButton {
                                        width: 26
                                        height: 24
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: "×"
                                        variant: "danger"
                                        onClicked: root.removeBorderVariant(root.selectedBorderType, index)
                                    }
                                }
                            }
                        }
                        Row {
                            spacing: 6
                            DmeButton {
                                objectName: "addSelectedBorderItems"
                                text: root.selectedServerIds.length > 1 ? "Add selected (" + root.selectedServerIds.length + ")" : "Add selected item"
                                width: 148
                                enabled: root.selectedServerIds.length > 0
                                onClicked: {
                                    var bt = root.selectedBorderType;
                                    var previousCount = root.borderVariants.length;
                                    for (var i = 0; i < root.selectedServerIds.length; ++i)
                                        root.addBorderVariant(bt, root.selectedServerIds[i]);
                                    if ((root.borderSlots[bt] || []).length > previousCount)
                                        root.selectNextEmptyBorderSlot(bt);
                                }
                            }
                            DmeButton {
                                text: "Clear slot"
                                width: 90
                                enabled: root.borderVariants.length > 0
                                onClicked: root.clearBorderSlot(root.selectedBorderType)
                            }
                        }
                    }
                }

                Row {
                    spacing: 6
                    DmeButton {
                        objectName: "brushManagerSaveGround"
                        text: "Save"
                        width: 90
                        onClicked: root.saveGround()
                    }
                    DmeButton {
                        objectName: "brushManagerExportGround"
                        text: "Export PNG…"
                        width: 110
                        enabled: gItems.count > 0
                        onClicked: {
                            groundExportDialog.cells = root.groundExportCells();
                            var name = groundNameField.text.trim().replace(/[^a-zA-Z0-9_-]/g, "_") || "ground-brush";
                            var folder = StandardPaths.writableLocation(StandardPaths.DownloadLocation);
                            groundExportDialog.currentFolder = folder;
                            groundExportDialog.selectedFile = folder + "/" + name + ".png";
                            groundExportDialog.open();
                        }
                    }
                    DmeButton {
                        objectName: "brushManagerExportAllGround"
                        text: "Export all PNGs (ZIP)…"
                        width: 165
                        enabled: groundCombo.model.length > 0
                        HoverHandler {
                            id: groundArchiveHover
                        }
                        ToolTip.visible: groundArchiveHover.hovered
                        ToolTip.text: "Download one PNG per saved ground brush in a ZIP archive."
                        onClicked: {
                            groundArchiveDialog.brushes = root.groundExportBrushes();
                            var folder = StandardPaths.writableLocation(StandardPaths.DownloadLocation);
                            groundArchiveDialog.currentFolder = folder;
                            groundArchiveDialog.selectedFile = folder + "/ground-brushes.zip";
                            groundArchiveDialog.open();
                        }
                    }
                    DmeButton {
                        text: root.optionalBorderMode ? "Use Optional Border Tool" : "Test on map"
                        width: 120
                        enabled: root.optionalBorderMode || (gItems.count > 0 && root.curGround !== "")
                        onClicked: {
                            if (!root.mapCtrl)
                                return;
                            var brushName = groundNameField.text.trim();
                            if (!root.saveGround())
                                return;
                            if (root.optionalBorderMode) {
                                root.mapCtrl.optionalBorderMode = true;
                            } else if (!root.mapCtrl.useGroundBrushName(brushName)) {
                                return;
                            }
                            root.close();
                        }
                    }
                }
                Text {
                    objectName: "brushManagerGroundSaveError"
                    visible: root.groundSaveError !== ""
                    text: root.groundSaveError
                    color: root.textColor
                    font.pixelSize: 11
                    width: parent.width
                    wrapMode: Text.WordWrap
                }
            }

            WallBrushEditor {
                id: inlineWallEditor
                objectName: "brushManagerWallEditor"
                visible: root.tab === "wall"
                width: parent.width
                height: Math.max(360, body.height - editorColumn.y - y)
                editorHost: root
                mapCtrl: root.mapCtrl
            }
        }

        Image {
            id: dragGhost
            width: 32
            height: 32
            visible: false
            z: 1000
            smooth: false
            cache: false
            fillMode: Image.PreserveAspectFit
            opacity: 0.85
            property int sid: 0
            Drag.active: visible
            Drag.source: dragGhost
            Drag.hotSpot.x: 16
            Drag.hotSpot.y: 16
        }
    }
}
