pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import Tibia 1.0
import "../style"
import "../components"
import "../themes/fluent/Colors.js" as Colors

DmeDialog {
    id: dialog
    required property var mapCtrl
    property string clientKey: ""
    property var profile: freshProfile()
    property string activeRole: "background"
    property int selectedId: 0
    property var targetDocument: null
    property string targetClient: ""
    property bool awaitingResult: false
    property bool resultInvalidated: false
    property bool error: false
    property string status: "Choose a ground brush for Background and Rooms and corridors to begin."
    property string executionLog: ""
    readonly property var advancedDefaults: ({
            roomWidth: 7,
            roomHeight: 7,
            roomSpacing: 8,
            corridorWidth: 3,
            secondaryDensity: 15,
            connectionMode: "chain",
            extraConnections: 0,
            cavePaths: "winding"
        })
    readonly property var groundRoles: ["background", "floor", "secondary"]
    readonly property var groundRoleLabels: ["Background", "Rooms and corridors", "Secondary floor"]
    readonly property var groundBorders: profile.groundBorders || []
    readonly property int borderSetIndex: category.currentIndex - 4
    readonly property var categoryLabels: ["Floors", "Walls · 4 slots", "Borders · default floor", "Decorations"].concat(groundBorders.map(set => "Borders · " + borderSetDisplayName(set)))
    readonly property var brushNames: {
        const revision = Backend.brushStore.revision;
        return category.currentIndex === 1 ? Backend.brushStore.wallBrushNames() : Backend.brushStore.groundBrushNames();
    }
    readonly property var wallLabels: ["Horizontal", "Vertical", "Small junction", "Corner"]
    readonly property var borderLabels: ["South", "West", "North", "East", "Outer SE", "Outer SW", "Outer NE", "Outer NW", "Inner SW", "Inner SE", "Inner NW", "Inner NE"]
    readonly property var shownSlots: {
        if (category.currentIndex === 1)
            return wallLabels.map((label, i) => ({
                        role: "wall" + (i + 1),
                        label: label
                    }));
        if (category.currentIndex === 2 || category.currentIndex >= 4)
            return borderLabels.map((label, i) => ({
                        role: "border" + (i + 1),
                        label: label
                    }));
        if (category.currentIndex === 3)
            return [
                {
                    role: "decorations",
                    label: "Decorations"
                }
            ];
        return [
            {
                role: "background",
                label: "Background · required"
            },
            {
                role: "floor",
                label: "Rooms and corridors · required"
            },
            {
                role: "secondary",
                label: "Secondary floor · optional"
            }
        ];
    }
    title: "Custom Map Generator"
    modal: false
    dim: false
    width: Math.max(760, Math.min(1120, (Overlay.overlay ? Overlay.overlay.width : 1152) - 32))
    height: Math.max(570, Math.min(720, (Overlay.overlay ? Overlay.overlay.height : 752) - 32))
    function freshProfile() {
        return Object.assign({
            version: 1,
            name: "Midhem — jaskinia",
            kind: "dungeon",
            clientKey: clientKey,
            width: 70,
            height: 70,
            rooms: 8,
            seed: 123,
            density: 8,
            x: 1000,
            y: 1000,
            z: mapCtrl ? mapCtrl.floor : 7,
            wallsEnabled: false,
            bordersEnabled: false,
            materials: {},
            groundBorders: []
        }, advancedDefaults);
    }
    function advancedValue(field) {
        return profile[field] === undefined ? advancedDefaults[field] : profile[field];
    }
    function resetAdvanced() {
        invalidate();
        profile = Object.assign({}, profile, advancedDefaults);
    }
    function invalidate() {
        mapCtrl.clearLuaPreview();
        if (awaitingResult) {
            resultInvalidated = true;
            Backend.luaScripts.cancel();
        }
    }
    function edit(field, value) {
        if (profile[field] === value)
            return;
        invalidate();
        const copy = Object.assign({}, profile);
        copy[field] = value;
        profile = copy;
    }
    function editMaterials(role, values) {
        invalidate();
        const copy = Object.assign({}, profile);
        if (borderSetIndex >= 0 && role.indexOf("border") === 0) {
            copy.groundBorders = groundBorders.slice();
            const set = Object.assign({}, copy.groundBorders[borderSetIndex]);
            set.materials = Object.assign({}, set.materials);
            set.materials[role] = values;
            copy.groundBorders[borderSetIndex] = set;
            profile = copy;
            return;
        }
        copy.materials = Object.assign({}, profile.materials);
        copy.materials[role] = values;
        profile = copy;
        if (groundRoles.indexOf(role) >= 0) {
            let ids = [];
            for (const key of groundRoles)
                ids = ids.concat((copy.materials[key] || []).map(entry => entry.id));
            copy.groundBorders = groundBorders.map(set => Object.assign({}, set, {
                    groundIds: set.groundIds.filter(id => ids.indexOf(id) >= 0)
                })).filter(set => set.groundIds.length > 0);
            profile = Object.assign({}, copy);
            if (category.currentIndex >= categoryLabels.length)
                category.currentIndex = 0;
        }
    }
    function slotEntries(role) {
        const materials = role.indexOf("border") === 0 && borderSetIndex >= 0 && groundBorders[borderSetIndex] ? groundBorders[borderSetIndex].materials : profile.materials;
        return materials[role] || [];
    }
    function slotSummary(role) {
        const entries = slotEntries(role);
        if (!entries.length)
            return "";
        const ids = entries.map(entry => entry.id);
        const names = [];
        if (groundRoles.indexOf(role) >= 0) {
            for (const set of groundBorders) {
                if (set.brush && set.groundIds.some(id => ids.indexOf(id) >= 0) && names.indexOf(set.brush) < 0)
                    names.push(set.brush);
            }
        }
        return (names.length ? names.join(", ") + " · " : "") + entries.length + (entries.length === 1 ? " item" : " items");
    }
    function chooseBrush(index) {
        if (Backend.luaScripts.busy || index <= 0 || index > brushNames.length)
            return;
        const name = brushNames[index - 1];
        if (category.currentIndex === 1)
            loadWallBrush(name);
        else if (category.currentIndex === 0)
            loadGroundBrush(activeRole, name);
    }
    onActiveRoleChanged: brushPicker.reset()
    function validEntries(role, entries) {
        const probe = {
            materials: {}
        };
        probe.materials[role] = entries;
        const metadata = mapCtrl.luaGeneratorItemInfo(probe);
        const groundRole = groundRoles.indexOf(role) >= 0;
        for (const entry of entries) {
            const item = metadata[String(entry.id)] || {};
            if (!item.valid || item.ground !== groundRole || ((role === "floor" || role === "secondary") && item.blocked)) {
                error = true;
                status = "Item #" + entry.id + " does not fit this category. Floors must be walkable ground items.";
                return false;
            }
        }
        return true;
    }
    function weightedEntries(values) {
        const active = values.filter(entry => entry.chance > 0);
        const maximum = Math.max(100, ...active.map(entry => entry.chance));
        return active.map(entry => ({
                    id: entry.id,
                    weight: Math.max(1, Math.round(entry.chance * 100 / maximum))
                }));
    }
    function borderTargetLabel(target) {
        return target === "*" ? "any other ground" : target || "no neighboring ground";
    }
    function borderSetLabel(name, align, target) {
        return name + " · " + align + " → " + borderTargetLabel(target);
    }
    function borderSetDisplayName(set) {
        const legacyName = set.brush + " · " + set.align + " → " + (set.to === "*" ? "any ground" : set.to || "empty");
        return set.brush && set.name === legacyName ? borderSetLabel(set.brush, set.align, set.to) : set.name;
    }
    function loadGroundBrush(role, name) {
        const brush = Backend.brushStore.groundBrushEdit(name);
        const entries = weightedEntries(brush.items || []);
        if (!entries.length) {
            error = true;
            status = "This ground brush has no active ground items.";
            return;
        }
        if (!validEntries(role, entries))
            return;
        // BrushStore uses N/E/S/W/CNW/CNE/CSW/CSE/DNW/DNE/DSE/DSW.
        const alignment = [3, 4, 1, 2, 8, 7, 6, 5, 12, 11, 9, 10];
        const sets = [];
        for (const block of brush.borders || []) {
            const materials = {};
            for (let i = 0; i < 12; ++i) {
                const variants = weightedEntries(block.tiles[alignment[i]] || []);
                if (!validEntries("border" + (i + 1), variants))
                    return;
                materials["border" + (i + 1)] = variants;
            }
            if (!Object.keys(materials).some(key => materials[key].length))
                continue;
            const target = block.to || "";
            sets.push({
                name: borderSetLabel(name, block.align, target),
                brush: name,
                groundIds: entries.map(entry => entry.id),
                align: block.align,
                to: target,
                toGroundIds: target && target !== "*" ? (Backend.brushStore.groundBrushEdit(target).items || []).map(entry => entry.id) : [],
                zorder: brush.zorder || 0,
                materials: materials
            });
        }
        invalidate();
        const copy = Object.assign({}, profile);
        copy.materials = Object.assign({}, profile.materials);
        const ids = entries.map(entry => entry.id);
        copy.materials[role] = (copy.materials[role] || []).filter(entry => ids.indexOf(entry.id) < 0).concat(entries);
        copy.groundBorders = groundBorders.map(set => Object.assign({}, set, {
                groundIds: set.groundIds.filter(id => ids.indexOf(id) < 0)
            })).filter(set => set.groundIds.length).concat(sets.length ? sets : [
            {
                name: name,
                brush: name,
                groundIds: ids,
                align: "outer",
                to: "*",
                toGroundIds: [],
                zorder: brush.zorder || 0,
                materials: {}
            }
        ]);
        if (sets.length)
            copy.bordersEnabled = true;
        profile = copy;
        error = false;
        status = "Loaded " + name + ": " + entries.length + " ground variants and " + sets.length + " border sets into " + groundRoleLabels[groundRoles.indexOf(role)] + ".";
    }
    function loadWallBrush(name) {
        const brush = Backend.brushStore.advancedBrushEdit("walls", name);
        const alignment = [6, 9, 0, 3];
        const materials = Object.assign({}, profile.materials);
        for (let i = 0; i < 4; ++i) {
            const entries = weightedEntries(((brush.items || {})[String(alignment[i])] || []).map(pair => ({
                        id: pair[0],
                        chance: pair[1]
                    })));
            if (!validEntries("wall" + (i + 1), entries))
                return;
            materials["wall" + (i + 1)] = entries;
        }
        invalidate();
        profile = Object.assign({}, profile, {
            materials: materials,
            wallsEnabled: true
        });
        error = false;
        status = "Loaded wall brush " + name + ". Check all four wall slots before generating.";
    }
    function addItem(role, id) {
        id = id || selectedId;
        if (id <= 0) {
            error = true;
            status = "Select an item on the left first.";
            return;
        }
        if (!validEntries(role, [
            {
                id: id,
                weight: 1
            }
        ]))
            return;
        const entries = slotEntries(role).slice();
        if (entries.some(entry => entry.id === id))
            return;
        entries.push({
            id: id,
            weight: 1
        });
        editMaterials(role, entries);
        if (groundRoles.indexOf(role) >= 0 && !groundBorders.some(set => set.groundIds.indexOf(id) >= 0)) {
            edit("groundBorders", groundBorders.concat([
                {
                    name: "Ground #" + id,
                    groundIds: [id],
                    align: "outer",
                    to: "*",
                    toGroundIds: [],
                    zorder: 0,
                    materials: {}
                }
            ]));
        }
        error = false;
        status = "Added #" + id + " to " + role + ". Weight controls variant frequency.";
    }
    function report(result) {
        error = result.success !== true;
        status = error ? result.error : "Profile saved.";
    }
    function adopt(value) {
        invalidate();
        category.currentIndex = 0;
        activeRole = "background";
        brushPicker.reset();
        profile = value;
        error = false;
        status = "Profile loaded. Check materials before generating.";
    }
    onOpened: targetDocument = Backend.otbmReader
    onClosed: {
        advancedDialog.close();
        invalidate();
        if (awaitingResult)
            Backend.luaScripts.cancel();
    }
    onClientKeyChanged: {
        if (!mapCtrl)
            return;
        invalidate();
        selectedId = 0;
        if (awaitingResult)
            status = "Client changed. Generate again with matching materials.";
    }
    Connections {
        target: Backend
        function onOtbmReaderChanged() {
            dialog.invalidate();
            dialog.status = "Map changed. Generate again for this map.";
        }
    }
    Connections {
        target: Backend.otbReader
        function onLoadedChanged() {
            dialog.invalidate();
        }
        function onItemCountChanged() {
            dialog.invalidate();
        }
    }
    Connections {
        target: Backend.luaScripts
        function onFinished(result) {
            if (!dialog.awaitingResult)
                return;
            dialog.awaitingResult = false;
            dialog.executionLog = (result.log || "") + (result.error ? "\n" + result.error : "");
            if (!dialog.opened || dialog.resultInvalidated || dialog.targetDocument !== Backend.otbmReader || dialog.targetClient !== dialog.clientKey) {
                dialog.status = "Generation discarded because its map, client or settings changed.";
                return;
            }
            if (result.success !== true) {
                dialog.report(result);
                return;
            }
            const preview = dialog.mapCtrl.setLuaPreview(result, dialog.profile.x, dialog.profile.y, dialog.profile.z);
            dialog.report(preview);
            if (preview.success) {
                dialog.mapCtrl.floor = dialog.profile.z;
                dialog.status = "Preview: " + result.tileCount + " tiles, " + result.itemCount + " items. Apply to keep it, Cancel to discard.";
                dialog.mapCtrl.centerOnTile(dialog.profile.x + Math.floor(dialog.profile.width / 2), dialog.profile.y + Math.floor(dialog.profile.height / 2));
            }
        }
    }
    FileDialog {
        id: importPicker
        title: "Import generator profile"
        nameFilters: ["Generator profiles (*.json)"]
        onAccepted: {
            const result = Backend.generatorProfiles.importProfile(selectedFile);
            dialog.report(result);
            if (result.success)
                dialog.adopt(result.profile);
        }
    }
    FileDialog {
        id: exportPicker
        title: "Export generator profile"
        fileMode: FileDialog.SaveFile
        nameFilters: ["Generator profiles (*.json)"]
        defaultSuffix: "json"
        onAccepted: {
            const result = Backend.generatorProfiles.exportProfile(dialog.profile, selectedFile);
            dialog.report(result);
            if (result.success)
                dialog.status = "Generator profile exported.";
        }
    }
    PaletteFilter {
        id: picker
        sourceModel: Backend.otbReader
        sprReader: Backend.sprReader
        searchText: search.text
        mode: "all"
    }
    contentItem: Item {
        id: body
        Column {
            id: profileBar
            width: parent.width
            spacing: 8
            Row {
                width: parent.width
                spacing: 6
                DmeComboBox {
                    id: profiles
                    width: body.width - 370
                    currentIndex: 0
                    model: ["New profile"].concat(Backend.generatorProfiles.profiles.map(p => p.name))
                    enabled: !Backend.luaScripts.busy
                    onActivated: index => {
                        if (index === 0)
                            dialog.adopt(dialog.freshProfile());
                        else
                            dialog.adopt(Backend.generatorProfiles.load(Backend.generatorProfiles.profiles[index - 1].id));
                    }
                }
                Binding {
                    target: profiles
                    property: "currentIndex"
                    value: dialog.profile.id ? Backend.generatorProfiles.profiles.findIndex(p => p.id === dialog.profile.id) + 1 : 0
                }
                DmeButton {
                    text: "Save"
                    width: 64
                    enabled: !Backend.luaScripts.busy
                    onClicked: {
                        const result = Backend.generatorProfiles.save(dialog.profile, dialog.profile.id || "");
                        dialog.report(result);
                        if (result.success)
                            dialog.profile = result.profile;
                    }
                }
                DmeButton {
                    text: "Duplicate"
                    width: 84
                    enabled: !Backend.luaScripts.busy
                    onClicked: {
                        const copy = Object.assign({}, dialog.profile);
                        delete copy.id;
                        copy.name += " copy";
                        copy.clientKey = dialog.clientKey;
                        const result = Backend.generatorProfiles.save(copy);
                        dialog.report(result);
                        if (result.success)
                            dialog.adopt(result.profile);
                    }
                }
                DmeButton {
                    text: "Delete"
                    width: 64
                    enabled: !!dialog.profile.id && !Backend.luaScripts.busy
                    onClicked: {
                        const result = Backend.generatorProfiles.remove(dialog.profile.id);
                        dialog.report(result);
                        if (result.success)
                            dialog.adopt(dialog.freshProfile());
                    }
                }
                DmeButton {
                    objectName: "importGeneratorProfile"
                    text: "Import"
                    width: 64
                    enabled: !Backend.luaScripts.busy
                    onClicked: importPicker.open()
                    ToolTip.visible: importHover.hovered
                    ToolTip.delay: 500
                    ToolTip.text: "Import a generator profile from JSON.\nIncludes materials, weights, borders and settings.\nAdds it to your saved profiles."
                    HoverHandler {
                        id: importHover
                    }
                }
                DmeButton {
                    objectName: "exportGeneratorProfile"
                    text: "Export"
                    width: 64
                    enabled: !Backend.luaScripts.busy
                    onClicked: exportPicker.open()
                    ToolTip.visible: exportHover.hovered
                    ToolTip.delay: 500
                    ToolTip.text: "Export the current generator profile to JSON.\nIncludes unsaved materials, weights, borders and settings.\nSave the generated map separately as OTBM."
                    HoverHandler {
                        id: exportHover
                    }
                }
            }
            DmeTextField {
                id: nameInput
                objectName: "customGeneratorName"
                width: parent.width
                placeholderText: "Profile name"
                enabled: !Backend.luaScripts.busy
                onTextChanged: {
                    if (dialog.profile && text !== dialog.profile.name)
                        dialog.edit("name", text);
                }
            }
            Binding {
                target: nameInput
                property: "text"
                value: dialog.profile.name
            }
        }
        Row {
            id: columns
            anchors.top: profileBar.bottom
            anchors.topMargin: 12
            anchors.bottom: footer.top
            anchors.bottomMargin: 12
            width: parent.width
            spacing: 12
            Rectangle {
                id: itemsPanel
                objectName: "customGeneratorItemsPanel"
                width: 4 * 54 + 20
                height: columns.height
                radius: 6
                color: Colors.c("surface")
                border.color: Colors.c("border")
                Column {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 8
                    Text {
                        font.family: Colors.family()
                        text: "Available items"
                        color: Colors.c("text")
                        font.bold: true
                    }
                    DmeTextField {
                        id: search
                        width: parent.width
                        placeholderText: "Search name or ID…"
                    }
                    GridView {
                        id: itemGrid
                        objectName: "customGeneratorItemsGrid"
                        width: parent.width
                        height: parent.height - 108
                        clip: true
                        cellWidth: 54
                        cellHeight: 54
                        model: picker
                        ScrollBar.vertical: ScrollBar {}
                        delegate: Rectangle {
                            id: cell
                            objectName: "customGeneratorItem_" + serverId
                            required property int serverId
                            required property var spriteIds
                            required property int itemWidth
                            required property int itemHeight
                            required property int layers
                            width: 50
                            height: 50
                            radius: 4
                            color: mouse.containsMouse ? Colors.c("hover") : Colors.c("base")
                            border.color: dialog.selectedId === serverId ? Colors.c("accent") : Colors.c("border")
                            Image {
                                id: image
                                anchors.centerIn: parent
                                width: 38
                                height: 38
                                smooth: false
                                fillMode: Image.PreserveAspectFit
                                source: cell.spriteIds.length ? Backend.sprReader.itemImageSource(cell.spriteIds, cell.itemWidth, cell.itemHeight, cell.layers) : ""
                            }
                            Text {
                                font.family: Colors.family()
                                anchors.bottom: parent.bottom
                                anchors.right: parent.right
                                text: cell.serverId
                                color: Colors.c("text")
                                font.pixelSize: 9
                            }
                            MouseArea {
                                id: mouse
                                anchors.fill: parent
                                hoverEnabled: true
                                enabled: !Backend.luaScripts.busy
                                drag.target: ghost
                                onPressed: event => {
                                    dialog.selectedId = cell.serverId;
                                    ghost.sid = cell.serverId;
                                    ghost.source = image.source;
                                    const point = mapToItem(body, event.x, event.y);
                                    ghost.x = point.x - 16;
                                    ghost.y = point.y - 16;
                                }
                                drag.onActiveChanged: ghost.visible = drag.active
                                onReleased: {
                                    if (ghost.visible)
                                        ghost.Drag.drop();
                                    ghost.visible = false;
                                }
                                onDoubleClicked: dialog.addItem(dialog.activeRole, cell.serverId)
                            }
                        }
                    }
                    DmeButton {
                        width: parent.width
                        text: "Add selected → " + dialog.activeRole
                        enabled: dialog.selectedId > 0 && !Backend.luaScripts.busy
                        onClicked: dialog.addItem(dialog.activeRole, dialog.selectedId)
                    }
                }
            }
            Column {
                id: materialsColumn
                width: Math.floor((columns.width - itemsPanel.width - 24) * 0.56)
                height: columns.height
                spacing: 8
                DmeComboBox {
                    id: category
                    objectName: "customGeneratorCategory"
                    width: parent.width
                    model: dialog.categoryLabels
                    currentIndex: 0
                    onCurrentIndexChanged: dialog.activeRole = dialog.shownSlots[0].role
                }
                Column {
                    id: brushControls
                    width: parent.width
                    spacing: 6
                    visible: category.currentIndex === 0 || category.currentIndex === 1
                    enabled: !Backend.luaScripts.busy
                    DmeComboBox {
                        id: groundTarget
                        objectName: "customGeneratorGroundTarget"
                        width: parent.width
                        visible: category.currentIndex === 0
                        model: dialog.groundRoleLabels
                        onActivated: index => dialog.activeRole = dialog.groundRoles[index]
                    }
                    Binding {
                        target: groundTarget
                        property: "currentIndex"
                        value: Math.max(0, dialog.groundRoles.indexOf(dialog.activeRole))
                    }
                    DmeComboBox {
                        id: brushPicker
                        objectName: "customGeneratorBrushPicker"
                        width: parent.width
                        property bool pendingChoice: false
                        function reset() {
                            pendingChoice = false;
                            currentIndex = 0;
                        }
                        model: [category.currentIndex === 1 ? "Choose wall brush…" : "Choose ground brush…"].concat(dialog.brushNames)
                        currentIndex: 0
                        onModelChanged: reset()
                        onActivated: index => {
                            // Type-ahead activates matches while the menu is open. Add only the final choice.
                            if (open)
                                pendingChoice = true;
                            else
                                dialog.chooseBrush(index);
                        }
                        onOpenChanged: {
                            if (!open && pendingChoice) {
                                pendingChoice = false;
                                dialog.chooseBrush(currentIndex);
                            }
                        }
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.WordWrap
                        text: category.currentIndex === 1 ? "Choosing a brush fills the four wall slots." : "Choosing a brush adds it to " + dialog.groundRoleLabels[groundTarget.currentIndex] + ". You can add multiple brushes."
                        color: Colors.c("muted")
                        font.family: Colors.family()
                        font.pixelSize: 11
                    }
                }
                Text {
                    id: borderHint
                    objectName: "customGeneratorBorderHint"
                    width: parent.width
                    visible: category.currentIndex === 2 || dialog.borderSetIndex >= 0
                    text: {
                        if (dialog.borderSetIndex >= 0 && dialog.groundBorders[dialog.borderSetIndex]) {
                            const set = dialog.groundBorders[dialog.borderSetIndex];
                            return ("Ground IDs: " + set.groundIds.join(", ") + " · " + set.align + "\nBorder target: " + dialog.borderTargetLabel(set.to) + ". This describes the neighboring ground, not whether the border slots are filled.");
                        }
                        return "Used for room floor tiles without their own border set. Load a ground brush or add a ground item to edit its borders separately.";
                    }
                    wrapMode: Text.WordWrap
                    color: Colors.c("muted")
                    font.family: Colors.family()
                    font.pixelSize: 11
                }
                Text {
                    font.family: Colors.family()
                    text: "Variant weights: 1–100"
                    color: Colors.c("muted")
                    font.pixelSize: 11
                }
                ScrollView {
                    id: slotScroll
                    width: parent.width
                    height: parent.height - 56 - (brushControls.visible ? brushControls.height + 8 : 0) - (borderHint.visible ? borderHint.height + 8 : 0)
                    clip: true
                    Column {
                        width: slotScroll.availableWidth
                        spacing: 8
                        Repeater {
                            model: dialog.shownSlots
                            delegate: GeneratorMaterialSlot {
                                required property var modelData
                                roleKey: modelData.role
                                label: modelData.label
                                entries: dialog.slotEntries(roleKey)
                                summary: dialog.slotSummary(roleKey)
                                emptyHint: dialog.groundRoles.indexOf(roleKey) >= 0 ? "Choose a ground brush above, or drop ground items here." : "Drop items here"
                                selected: dialog.activeRole === roleKey
                                editable: !Backend.luaScripts.busy
                                onActivated: dialog.activeRole = roleKey
                                onAddRequested: id => dialog.addItem(roleKey, id)
                                onRemoveRequested: index => {
                                    const values = entries.slice();
                                    values.splice(index, 1);
                                    dialog.editMaterials(roleKey, values);
                                }
                                onWeightChanged: (index, weight) => {
                                    const values = entries.slice();
                                    values[index] = {
                                        id: values[index].id,
                                        weight: weight
                                    };
                                    dialog.editMaterials(roleKey, values);
                                }
                            }
                        }
                    }
                }
            }
            Rectangle {
                width: columns.width - columns.children[0].width - columns.children[1].width - 24
                height: columns.height
                radius: 6
                color: Colors.c("surface")
                border.color: Colors.c("border")
                ScrollView {
                    id: optionsScroll
                    anchors.fill: parent
                    anchors.margins: 10
                    clip: true
                    Column {
                        width: optionsScroll.availableWidth
                        spacing: 8
                        enabled: !Backend.luaScripts.busy
                        Text {
                            font.family: Colors.family()
                            text: "Generation settings"
                            color: Colors.c("text")
                            font.bold: true
                        }
                        DmeComboBox {
                            id: kindPicker
                            objectName: "customGeneratorKind"
                            width: parent.width
                            model: ["Dungeon", "Cave"]
                            onActivated: index => dialog.edit("kind", index === 1 ? "cave" : "dungeon")
                        }
                        Binding {
                            target: kindPicker
                            property: "currentIndex"
                            value: dialog.profile.kind === "cave" ? 1 : 0
                        }
                        Repeater {
                            model: [
                                {
                                    key: "width",
                                    label: "Width",
                                    min: 24,
                                    max: 200
                                },
                                {
                                    key: "height",
                                    label: "Height",
                                    min: 24,
                                    max: 200
                                },
                                {
                                    key: "rooms",
                                    label: "Rooms",
                                    min: 2,
                                    max: 64
                                },
                                {
                                    key: "seed",
                                    label: "Seed",
                                    min: 1,
                                    max: 2147483647
                                },
                                {
                                    key: "density",
                                    label: "Decorations (%)",
                                    min: 0,
                                    max: 30
                                }
                            ]
                            delegate: Column {
                                id: settingField
                                required property var modelData
                                width: parent.width
                                spacing: 4
                                Text {
                                    font.family: Colors.family()
                                    text: parent.modelData.label
                                    color: Colors.c("muted")
                                    font.pixelSize: 11
                                }
                                DmeSpinBox {
                                    id: settingInput
                                    objectName: "customGenerator_" + settingField.modelData.key
                                    width: parent.width
                                    from: settingField.modelData.min
                                    to: settingField.modelData.max
                                    onValueModified: dialog.edit(settingField.modelData.key, value)
                                }
                                Binding {
                                    target: settingInput
                                    property: "value"
                                    value: dialog.profile[settingField.modelData.key]
                                }
                            }
                        }
                        Text {
                            text: "Destination"
                            font.family: Colors.family()
                            color: Colors.c("muted")
                            font.pixelSize: 11
                        }
                        Row {
                            objectName: "customGeneratorDestinationRow"
                            width: parent.width
                            spacing: 6
                            Repeater {
                                model: [
                                    {
                                        key: "x",
                                        label: "X",
                                        max: 65535
                                    },
                                    {
                                        key: "y",
                                        label: "Y",
                                        max: 65535
                                    },
                                    {
                                        key: "z",
                                        label: "Z / floor",
                                        max: 15
                                    }
                                ]
                                delegate: Column {
                                    id: coordinateField
                                    required property var modelData
                                    width: modelData.key === "z" ? 52 : (parent.width - 64) / 2
                                    spacing: 4
                                    Text {
                                        text: coordinateField.modelData.label
                                        font.family: Colors.family()
                                        color: Colors.c("muted")
                                        font.pixelSize: 11
                                    }
                                    DmeSpinBox {
                                        id: coordinateInput
                                        objectName: "customGenerator_" + coordinateField.modelData.key
                                        width: parent.width
                                        from: 0
                                        to: coordinateField.modelData.max
                                        onValueModified: dialog.edit(coordinateField.modelData.key, value)
                                    }
                                    Binding {
                                        target: coordinateInput
                                        property: "value"
                                        value: dialog.profile[coordinateField.modelData.key]
                                    }
                                }
                            }
                        }
                        DmeCheckBox {
                            text: "Generate walls"
                            checked: dialog.profile.wallsEnabled
                            onClicked: dialog.edit("wallsEnabled", !dialog.profile.wallsEnabled)
                        }
                        DmeCheckBox {
                            text: "Generate borders"
                            checked: dialog.profile.bordersEnabled
                            onClicked: dialog.edit("bordersEnabled", !dialog.profile.bordersEnabled)
                        }
                        DmeButton {
                            objectName: "customGeneratorAdvancedButton"
                            text: "Advanced settings…"
                            width: parent.width
                            onClicked: advancedDialog.open()
                        }
                    }
                }
            }
        }
        Column {
            id: footer
            anchors.bottom: parent.bottom
            width: parent.width
            spacing: 8
            Text {
                font.family: Colors.family()
                width: parent.width
                text: dialog.status
                color: dialog.error ? "#f85149" : Colors.c("text")
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                elide: Text.ElideRight
            }
            Row {
                spacing: 8
                DmeButton {
                    objectName: "generateCustomMap"
                    text: dialog.awaitingResult ? "Cancel generation" : "Generate preview"
                    width: 160
                    enabled: dialog.awaitingResult || !Backend.luaScripts.busy
                    onClicked: {
                        if (dialog.awaitingResult) {
                            dialog.invalidate();
                            return;
                        }
                        dialog.invalidate();
                        dialog.error = false;
                        if (dialog.profile.clientKey && dialog.profile.clientKey !== dialog.clientKey) {
                            dialog.error = true;
                            dialog.status = "This profile belongs to another client. Duplicate it for this client and check the materials.";
                            return;
                        }
                        const missing = ["background", "floor"].filter(role => !dialog.slotEntries(role).length);
                        if (missing.length) {
                            dialog.error = true;
                            category.currentIndex = 0;
                            dialog.activeRole = missing[0];
                            dialog.status = "Add ground materials to " + missing.map(role => dialog.groundRoleLabels[dialog.groundRoles.indexOf(role)]).join(" and ") + ". Choose a brush above or add ground items to the highlighted slot.";
                            return;
                        }
                        dialog.targetDocument = Backend.otbmReader;
                        dialog.targetClient = dialog.clientKey;
                        dialog.resultInvalidated = false;
                        dialog.awaitingResult = true;
                        dialog.status = "Generating…";
                        Backend.luaScripts.runProfile(dialog.profile, dialog.mapCtrl.luaGeneratorItemInfo(dialog.profile));
                    }
                }
                DmeButton {
                    objectName: "applyCustomMap"
                    text: "Apply"
                    width: 80
                    variant: "primary"
                    enabled: dialog.mapCtrl.luaPreviewActive && !Backend.luaScripts.busy
                    onClicked: {
                        if (dialog.targetDocument !== Backend.otbmReader || dialog.targetClient !== dialog.clientKey) {
                            dialog.invalidate();
                            return;
                        }
                        const result = dialog.mapCtrl.applyLuaPreview();
                        dialog.report(result);
                        if (result.success)
                            dialog.status = "Applied. Undo reverts the entire generated map.";
                    }
                }
                DmeButton {
                    text: "Cancel preview"
                    width: 130
                    onClicked: {
                        dialog.invalidate();
                        dialog.status = "Preview discarded.";
                    }
                }
                DmeButton {
                    text: "Execution log"
                    width: 105
                    onClicked: logDialog.open()
                }
                DmeButton {
                    text: "Close"
                    width: 80
                    onClicked: dialog.close()
                }
            }
        }
        Image {
            id: ghost
            width: 32
            height: 32
            visible: false
            z: 100
            smooth: false
            opacity: 0.85
            property int sid: 0
            Drag.active: visible
            Drag.source: ghost
            Drag.hotSpot.x: 16
            Drag.hotSpot.y: 16
        }
    }
    DmeDialog {
        id: logDialog
        title: "Generator log"
        width: 640
        height: 400
        contentItem: ScrollView {
            clip: true
            TextArea {
                readOnly: true
                selectByMouse: true
                text: dialog.executionLog
                wrapMode: TextEdit.Wrap
                color: Colors.c("text")
            }
        }
    }
    component AdvancedNumber: Column {
        id: field
        required property string key
        required property string label
        required property int minimum
        required property int maximum
        property string help: ""
        spacing: 4
        Text {
            text: field.label
            font.family: Colors.family()
            color: Colors.c("text")
            font.pixelSize: 12
        }
        DmeSpinBox {
            id: input
            objectName: "customGenerator_" + field.key
            width: parent.width
            from: field.minimum
            to: field.maximum
            onValueModified: dialog.edit(field.key, value)
        }
        Binding {
            target: input
            property: "value"
            value: dialog.advancedValue(field.key)
        }
        Text {
            visible: field.help.length > 0
            text: field.help
            width: parent.width
            wrapMode: Text.WordWrap
            font.family: Colors.family()
            color: Colors.c("muted")
            font.pixelSize: 11
        }
    }
    DmeDialog {
        id: advancedDialog
        objectName: "customGeneratorAdvancedDialog"
        parent: Overlay.overlay
        title: "Advanced generation settings"
        modal: true
        dim: false
        width: 480
        height: Math.min(640, (Overlay.overlay ? Overlay.overlay.height : 720) - 48)
        contentItem: Item {
            ScrollView {
                id: advancedScroll
                anchors.top: parent.top
                anchors.bottom: advancedFooter.top
                anchors.bottomMargin: 12
                width: parent.width
                clip: true
                Column {
                    width: advancedScroll.availableWidth
                    spacing: 12
                    enabled: !Backend.luaScripts.busy
                    Row {
                        width: parent.width
                        spacing: 8
                        AdvancedNumber {
                            key: "roomWidth"
                            label: "Room width (tiles)"
                            minimum: 5
                            maximum: 21
                            width: (parent.width - 8) / 2
                        }
                        AdvancedNumber {
                            key: "roomHeight"
                            label: "Room height (tiles)"
                            minimum: 5
                            maximum: 21
                            width: (parent.width - 8) / 2
                        }
                    }
                    Text {
                        text: dialog.profile.kind === "cave" ? "Cave chambers vary around these approximate dimensions." : "Dungeon rooms use these dimensions."
                        width: parent.width
                        wrapMode: Text.WordWrap
                        font.family: Colors.family()
                        color: Colors.c("muted")
                        font.pixelSize: 11
                    }
                    AdvancedNumber {
                        key: "roomSpacing"
                        label: "Room center spacing (tiles)"
                        minimum: 6
                        maximum: 40
                        width: parent.width
                        help: "Larger spacing spreads rooms out and reduces how many fit in the map. Large rooms can overlap."
                    }
                    AdvancedNumber {
                        key: "corridorWidth"
                        label: "Corridor width (tiles)"
                        minimum: 3
                        maximum: 5
                        width: parent.width
                        help: "Width of the paths joining rooms."
                    }
                    Column {
                        width: parent.width
                        spacing: 4
                        Text {
                            text: "Room connections"
                            font.family: Colors.family()
                            color: Colors.c("text")
                            font.pixelSize: 12
                        }
                        DmeComboBox {
                            id: connectionPicker
                            objectName: "customGeneratorConnectionMode"
                            width: parent.width
                            model: ["Chain", "Nearest network"]
                            onActivated: index => dialog.edit("connectionMode", index === 1 ? "nearest" : "chain")
                        }
                        Binding {
                            target: connectionPicker
                            property: "currentIndex"
                            value: dialog.advancedValue("connectionMode") === "nearest" ? 1 : 0
                        }
                        Text {
                            text: "Chain links rooms in random order. Nearest network joins the closest unconnected room to the existing network."
                            width: parent.width
                            wrapMode: Text.WordWrap
                            font.family: Colors.family()
                            color: Colors.c("muted")
                            font.pixelSize: 11
                        }
                    }
                    AdvancedNumber {
                        key: "extraConnections"
                        label: "Extra room connections"
                        minimum: 0
                        maximum: 16
                        width: parent.width
                        help: "Adds up to this many extra links between rooms, creating more routes through the map."
                    }
                    Column {
                        width: parent.width
                        spacing: 4
                        enabled: dialog.profile.kind === "cave"
                        opacity: enabled ? 1 : 0.5
                        Text {
                            text: "Cave tunnels"
                            font.family: Colors.family()
                            color: Colors.c("text")
                            font.pixelSize: 12
                        }
                        DmeComboBox {
                            id: cavePathPicker
                            objectName: "customGeneratorCavePaths"
                            width: parent.width
                            model: ["Winding", "Direct"]
                            onActivated: index => dialog.edit("cavePaths", index === 1 ? "direct" : "winding")
                        }
                        Binding {
                            target: cavePathPicker
                            property: "currentIndex"
                            value: dialog.advancedValue("cavePaths") === "direct" ? 1 : 0
                        }
                        Text {
                            text: "Winding tunnels add bends between rooms. Applies to Cave generation."
                            width: parent.width
                            wrapMode: Text.WordWrap
                            font.family: Colors.family()
                            color: Colors.c("muted")
                            font.pixelSize: 11
                        }
                    }
                    AdvancedNumber {
                        key: "secondaryDensity"
                        label: "Secondary floor (%)"
                        minimum: 0
                        maximum: 100
                        width: parent.width
                        enabled: dialog.slotEntries("secondary").length > 0
                        opacity: enabled ? 1 : 0.5
                        help: "Chance of replacing a room or corridor tile with Secondary floor. Requires materials in that slot."
                    }
                }
            }
            Row {
                id: advancedFooter
                anchors.bottom: parent.bottom
                width: parent.width
                spacing: 8
                DmeButton {
                    objectName: "resetCustomGeneratorAdvanced"
                    text: "Reset advanced defaults"
                    width: 180
                    enabled: !Backend.luaScripts.busy
                    onClicked: dialog.resetAdvanced()
                }
                DmeButton {
                    text: "Done"
                    width: 80
                    onClicked: advancedDialog.close()
                }
            }
        }
    }
}
