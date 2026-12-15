pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Layouts
import Tibia 1.0
import "../style"
import "../themes/tibia" as TibiaSkin
import "../themes/fluent/Colors.js" as Colors

DmeDialog {
    id: dialog
    objectName: "animationPreviewDialog"
    title: "Object Editor"
    modal: false
    dim: false
    width: Math.min(1000, Controls.Overlay.overlay ? Controls.Overlay.overlay.width - 24 : 1000)
    height: Math.min(760, Controls.Overlay.overlay ? Controls.Overlay.overlay.height - 24 : 760)

    property var datReader: Backend.datReader
    property var sprReader: Backend.sprReader
    readonly property bool ready: datReader.loaded && sprReader.loaded
    property var otbReader: Backend.otbReader
    property int category: 0
    readonly property bool missile: category === 1
    readonly property bool itemMode: category === 2
    property var itemRows: []
    property int selectedItemRow: -1
    property int itemFrame: 0
    property int patternX: 0
    property int patternY: 0
    property int patternZ: 0
    readonly property var libraryRows: itemMode ? itemRows : assetIds
    readonly property int selection: itemMode ? selectedItemRow : selectedId
    readonly property int selectionIndex: libraryRows.indexOf(selection)
    readonly property var itemDetails: ready && itemMode && catalogRevision > 0
        ? datReader.detailsAt(selectedItemRow) : ({})
    readonly property var serverMappings: itemDetails.clientId && otbReader.loaded
        ? otbReader.findItems({mode: "client", clientId: itemDetails.clientId}).results : []
    readonly property string itemName: itemDetails.clientId
        ? otbReader.assetItemName(itemDetails.clientId) : ""
    property int catalogRevision: 0
    property var assetIds: []
    property var groundIds: []
    property int selectedId: 1
    property int groundId: 0
    property int direction: 2
    property int distance: 5
    property int travelMs: 600
    property bool playing: true
    property real elapsedMs: 0
    property real lastTick: 0
    readonly property var preview: ready && catalogRevision > 0
        ? (itemMode ? datReader.itemAssetPreview(selectedItemRow, itemFrame, patternX, patternY, patternZ)
                    : datReader.animationPreview(missile, selectedId, elapsedMs, direction, -1))
        : ({})
    readonly property var directionX: [0, 1, 1, 1, 0, -1, -1, -1]
    readonly property var directionY: [-1, -1, 0, 1, 1, 1, 0, -1]
    readonly property real flight: (elapsedMs % (travelMs + 400)) / travelMs
    readonly property bool clockRunning: visible && !itemMode && playing && ready && assetIds.length > 0
                                              && (!viewport.Window.window || viewport.Window.window.active)

    function imageSource(info) {
        return ready && info.ids ? sprReader.itemImageSource(info.ids, info.width, info.height, info.layers) : "";
    }
    function restart() {
        elapsedMs = 0;
        lastTick = Date.now();
    }
    function refreshCatalog() {
        assetIds = ready && category !== 2 ? datReader.animationIds(category === 1) : [];
        if (category === 2) refreshItems();
        groundIds = ready ? datReader.previewGroundIds() : [];
        if (assetIds.indexOf(selectedId) < 0) selectedId = assetIds.length ? assetIds[0] : 1;
        if (groundIds.indexOf(groundId) < 0) groundId = groundIds.length ? groundIds[0] : 0;
        ++catalogRevision;
        resetItemPreview();
        restart();
    }
    function refreshItems() {
        itemRows = ready ? otbReader.assetItemRows(itemSearch.text) : [];
        if (itemRows.indexOf(selectedItemRow) === -1)
            selectedItemRow = itemRows.length ? itemRows[0] : -1;
    }
    function selectAsset(value) {
        if (itemMode)
            selectedItemRow = value;
        else
            selectedId = value;
    }
    function selectAdjacent(delta) {
        if (!libraryRows.length) return;
        const index = Math.max(0, Math.min(libraryRows.length - 1, selectionIndex + delta));
        selectAsset(libraryRows[index]);
        revealSelection();
    }
    function revealSelection() {
        Qt.callLater(function() {
            const index = dialog.selectionIndex;
            if (index >= 0 && index < assets.count) {
                assets.forceLayout();
                assets.positionViewAtIndex(index, GridView.Contain);
            }
        });
    }
    function assetLabel(value) {
        if (!itemMode) return "ID " + value;
        const id = datReader.itemIdAt(value);
        const name = otbReader.assetItemName(id);
        return name ? name + "\nClient ID " + id : "Client ID " + id;
    }
    function thumbnail(value) {
        return itemMode ? datReader.itemAssetPreview(value, 0, 0, 0, 0)
                        : datReader.animationPreview(missile, value, 0, direction, 0);
    }
    function resetItemPreview() {
        itemFrame = 0;
        patternX = 0;
        patternY = 0;
        patternZ = 0;
    }
    function stepFrame() {
        if (itemMode) {
            itemFrame = (itemFrame + 1) % Math.max(1, preview.frames || 1);
            return;
        }
        playing = false;
        const next = ((preview.frame || 0) + 1) % Math.max(1, preview.frames || 1);
        elapsedMs = datReader.animationPreview(missile, selectedId, 0, direction, next).frameStartMs || 0;
    }
    onSelectedIdChanged: restart()
    onOpened: revealSelection()
    onSelectionIndexChanged: revealSelection()
    onCategoryChanged: refreshCatalog()
    onSelectedItemRowChanged: resetItemPreview()
    Connections {
        target: dialog.otbReader
        function onLoadedChanged() { if (dialog.itemMode) dialog.refreshCatalog(); }
    }
    Timer {
        id: itemFilter
        interval: 180
        onTriggered: { if (dialog.itemMode) dialog.refreshItems(); }
    }
    onDirectionChanged: restart()
    onDistanceChanged: restart()
    onTravelMsChanged: restart()
    onReadyChanged: refreshCatalog()
    Component.onCompleted: refreshCatalog()
    Connections {
        target: dialog.datReader
        function onLoadedChanged() { dialog.refreshCatalog(); }
    }
    Connections {
        target: dialog.sprReader
        function onLoadedChanged() { dialog.refreshCatalog(); }
    }
    Timer {
        interval: 16
        repeat: true
        running: dialog.clockRunning
        onRunningChanged: dialog.lastTick = Date.now()
        onTriggered: {
            const now = Date.now();
            dialog.elapsedMs += Math.max(0, now - dialog.lastTick);
            dialog.lastTick = now;
        }
    }

    contentItem: ColumnLayout {
        spacing: 10
        RowLayout {
            Layout.fillWidth: true
            DmeComboBox {
                id: categoryPicker
                objectName: "objectCategoryPicker"
                model: ["Effects", "Missiles", "Items"]
                paletteCategories: dialog.tibiaTheme
                Layout.preferredWidth: 156
                Layout.preferredHeight: 28
                currentIndex: dialog.category
                onActivated: index => {
                    dialog.category = index;
                    categoryPicker.currentIndex = Qt.binding(() => dialog.category);
                }
            }
            DmeTextField {
                id: itemSearch
                objectName: "objectItemSearch"
                visible: dialog.itemMode
                Layout.fillWidth: true
                placeholderText: "Search name, Client ID or Server ID"
                onTextChanged: itemFilter.restart()
            }
            Text { visible: !dialog.itemMode; text: "Client ID"; color: Colors.c("muted") }
            DmeSpinBox {
                objectName: "animationId"
                visible: !dialog.itemMode
                from: 1; to: dialog.assetIds.length ? dialog.assetIds[dialog.assetIds.length - 1] : 1
                value: dialog.selectedId
                enabled: dialog.assetIds.length > 0
                onValueModified: dialog.selectedId = value
            }
            Text { text: dialog.libraryRows.length + " available"; color: Colors.c("muted"); Layout.fillWidth: !dialog.itemMode }
            DmeButton { text: "Previous"; enabled: dialog.libraryRows.length > 0; onClicked: dialog.selectAdjacent(-1) }
            DmeButton { text: "Next"; enabled: dialog.libraryRows.length > 0; onClicked: dialog.selectAdjacent(1) }
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 10
            Item {
                Layout.preferredWidth: dialog.itemMode ? Math.min(235, dialog.width * 0.28) : 158
                Layout.fillHeight: true

                GridView {
                    id: assets
                    objectName: "animationAssets"
                    anchors { left: parent.left; top: parent.top; bottom: parent.bottom; right: catalogScroll.left; rightMargin: 2 }
                    readonly property int columns: Math.max(1, Math.floor(width / 64))
                    cellWidth: Math.floor(width / columns)
                    cellHeight: cellWidth
                    clip: true
                    reuseItems: true
                    model: dialog.libraryRows
                    currentIndex: dialog.selectionIndex
                    keyNavigationEnabled: false
                    onCountChanged: dialog.revealSelection()
                    onCellWidthChanged: dialog.revealSelection()
                    Keys.onLeftPressed: dialog.selectAdjacent(-1)
                    Keys.onRightPressed: dialog.selectAdjacent(1)
                    Keys.onUpPressed: dialog.selectAdjacent(-columns)
                    Keys.onDownPressed: dialog.selectAdjacent(columns)

                    delegate: Rectangle {
                        id: slot
                        required property int modelData
                        readonly property bool selected: dialog.selection === modelData
                        width: assets.cellWidth - 2
                        height: assets.cellHeight - 2
                        radius: 1
                        clip: true
                        color: selected ? Colors.c("selectedCell")
                                        : slotMouse.containsMouse ? "#303030" : Colors.c("cell")
                        border.color: selected ? Colors.c("selectedBorder") : Colors.c("cellBorder")
                        border.width: selected ? 2 : 1

                        Loader {
                            anchors.fill: parent
                            active: dialog.tibiaTheme
                            sourceComponent: TibiaSkin.TibiaSlot {
                                selected: slot.selected
                                hovered: slotMouse.containsMouse
                            }
                        }
                        Image {
                            id: icon
                            anchors.centerIn: parent
                            width: Math.max(1, Math.min(slot.width - 6, implicitWidth * slot.width / 64))
                            height: Math.max(1, Math.min(slot.height - 6, implicitHeight * slot.height / 64))
                            fillMode: Image.PreserveAspectFit
                            smooth: false
                            asynchronous: true
                            source: dialog.ready && dialog.catalogRevision > 0
                                ? dialog.imageSource(dialog.thumbnail(slot.modelData)) : ""
                        }
                        Text {
                            visible: !dialog.itemMode
                            anchors { right: parent.right; bottom: parent.bottom; margins: 4 }
                            text: slot.modelData
                            color: Colors.c("text")
                            font.pixelSize: 10
                            style: Text.Outline
                            styleColor: "#181818"
                        }
                        MouseArea {
                            id: slotMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: {
                                dialog.selectAsset(slot.modelData);
                                assets.forceActiveFocus();
                            }
                        }
                        DmeToolTip {
                            targetItem: slotMouse
                            targetHovered: slotMouse.containsMouse
                            message: slotMouse.containsMouse && dialog.catalogRevision > 0
                                ? dialog.assetLabel(slot.modelData) : ""
                        }
                    }
                }
                DmeScrollBar {
                    id: catalogScroll
                    objectName: "objectCatalogScrollBar"
                    anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
                    flickable: assets
                }
            }
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: Colors.c("field")
                border.color: Colors.c("border")
                Flickable {
                    id: viewport
                    objectName: "animationViewport"
                    anchors.fill: parent; anchors.margins: 1
                    clip: true
                    contentWidth: Math.max(width, board.width)
                    contentHeight: Math.max(height, board.height)
                    Controls.ScrollBar.horizontal: Controls.ScrollBar {}
                    Controls.ScrollBar.vertical: Controls.ScrollBar {}
                    Item {
                        id: board
                        readonly property int tileSize: 32 * (zoom.currentIndex + 1)
                        readonly property int columns: dialog.itemMode ? (dialog.preview.width || 1) * 2 + 3 : Math.max(13, 2 * (dialog.preview.width || 1) + 8)
                        readonly property int rows: dialog.itemMode ? (dialog.preview.height || 1) * 2 + 3 : Math.max(11, 2 * (dialog.preview.height || 1) + 8)
                        readonly property real centerX: Math.floor(columns / 2)
                        readonly property real centerY: Math.floor(rows / 2)
                        readonly property real startX: centerX - (dialog.missile ? dialog.directionX[dialog.direction] * Math.floor(dialog.distance / 2) : 0)
                        readonly property real startY: centerY - (dialog.missile ? dialog.directionY[dialog.direction] * Math.floor(dialog.distance / 2) : 0)
                        width: columns * tileSize; height: rows * tileSize
                        x: Math.max(0, (viewport.width - width) / 2)
                        y: Math.max(0, (viewport.height - height) / 2)
                        Repeater {
                            model: board.columns * board.rows
                            delegate: Rectangle {
                                id: ground
                                required property int index
                                readonly property int tileX: index % board.columns
                                readonly property int tileY: Math.floor(index / board.columns)
                                x: tileX * board.tileSize; y: tileY * board.tileSize
                                width: board.tileSize; height: board.tileSize
                                color: (tileX + tileY) % 2 ? "#444950" : "#383d44"
                                Image {
                                    anchors.fill: parent
                                    smooth: false
                                    source: dialog.ready && dialog.catalogRevision > 0 && !dialog.itemMode && dialog.groundId ? dialog.imageSource(dialog.datReader.groundTilePreview(dialog.groundId, ground.tileX, ground.tileY)) : ""
                                }
                                Rectangle { anchors.fill: parent; color: "transparent"; border.color: "#40000000"; visible: grid.checked }
                            }
                        }
                        Rectangle {
                            x: board.startX * board.tileSize; y: board.startY * board.tileSize
                            width: board.tileSize; height: board.tileSize
                            color: "transparent"; border.color: "#ffe07a"; border.width: 2
                        }
                        Rectangle {
                            visible: dialog.missile
                            x: (board.startX + dialog.directionX[dialog.direction] * dialog.distance) * board.tileSize
                            y: (board.startY + dialog.directionY[dialog.direction] * dialog.distance) * board.tileSize
                            width: board.tileSize; height: board.tileSize
                            color: "transparent"; border.color: "#82e5c4"; border.width: 2
                        }
                        Image {
                            objectName: "animationSprite"
                            visible: !!dialog.preview.ids && (!dialog.missile || dialog.flight <= 1)
                            readonly property real progress: dialog.missile ? Math.min(1, dialog.flight) : 0
                            x: (board.startX + dialog.directionX[dialog.direction] * dialog.distance * progress + 1 - (dialog.preview.width || 1)) * board.tileSize - (dialog.preview.offsetX || 0) * board.tileSize / 32
                            y: (board.startY + dialog.directionY[dialog.direction] * dialog.distance * progress + 1 - (dialog.preview.height || 1)) * board.tileSize - (dialog.preview.offsetY || 0) * board.tileSize / 32
                            width: (dialog.preview.width || 1) * board.tileSize
                            height: (dialog.preview.height || 1) * board.tileSize
                            smooth: false
                            source: dialog.imageSource(dialog.preview)
                        }
                    }
                    Text {
                        visible: !dialog.ready || !dialog.preview.ids
                        anchors.centerIn: parent
                        text: !dialog.ready ? "Load a client profile to preview its assets."
                            : dialog.itemMode && dialog.selectedItemRow < 0 ? "No matching items." : "No sprites available for this ID."
                        color: "#ffffff"
                        style: Text.Outline; styleColor: "#000000"
                    }
                }
            }
            DmePanel {
                objectName: "objectItemInspector"
                visible: dialog.itemMode
                Layout.preferredWidth: Math.max(175, Math.min(245, dialog.width * 0.25))
                Layout.fillHeight: true

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 8
                    Text {
                        Layout.fillWidth: true
                        text: "Item properties"
                        color: Colors.c("heading")
                        font.bold: true
                    }
                    Text {
                        Layout.fillWidth: true
                        visible: dialog.itemName.length > 0
                        text: dialog.itemName
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: Colors.c("text")
                    }
                    Controls.ScrollView {
                        id: inspectorScroll
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        contentWidth: availableWidth
                        Controls.ScrollBar.horizontal.policy: Controls.ScrollBar.AlwaysOff

                        Column {
                            width: inspectorScroll.availableWidth
                            spacing: 7
                            Repeater {
                                model: dialog.itemDetails.rows || []
                                delegate: Text {
                                    required property var modelData
                                    width: parent.width
                                    text: modelData.name + "   " + modelData.value
                                    textFormat: Text.PlainText
                                    wrapMode: Text.Wrap
                                    color: Colors.c("text")
                                }
                            }
                            Text {
                                visible: !!dialog.itemDetails.clientId
                                text: "Server mapping"
                                color: Colors.c("heading")
                                font.bold: true
                            }
                            Text {
                                width: parent.width
                                visible: !!dialog.itemDetails.clientId && dialog.serverMappings.length === 0
                                text: "No Server ID in this profile"
                                color: Colors.c("muted")
                                wrapMode: Text.Wrap
                            }
                            Repeater {
                                model: dialog.serverMappings
                                delegate: Text {
                                    required property var modelData
                                    width: parent.width
                                    text: "Server ID " + modelData.serverId + " · " + modelData.group
                                    textFormat: Text.PlainText
                                    wrapMode: Text.Wrap
                                    color: Colors.c("text")
                                }
                            }
                        }
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Text { visible: !dialog.itemMode; text: "Ground"; color: Colors.c("muted") }
            DmeComboBox {
                objectName: "animationGround"
                visible: !dialog.itemMode
                Layout.preferredWidth: 180
                model: dialog.groundIds.map(id => "Client ID " + id)
                currentIndex: dialog.groundIds.indexOf(dialog.groundId)
                enabled: dialog.groundIds.length > 0
                onActivated: index => dialog.groundId = dialog.groundIds[index]
            }
            DmeCheckBox { id: grid; text: "Tile grid"; checked: true; onClicked: checked = !checked }
            Item { Layout.fillWidth: true }
            Text { text: "Zoom"; color: Colors.c("muted") }
            DmeComboBox { id: zoom; model: ["100%", "200%", "300%", "400%"]; currentIndex: 0; Layout.preferredWidth: 100 }
        }
        RowLayout {
            visible: dialog.itemMode && !!dialog.preview.ids
            Layout.fillWidth: true
            Repeater {
                model: [
                    {label: "Frame", maximum: dialog.itemDetails.frames, key: "itemFrame"},
                    {label: "X", maximum: dialog.itemDetails.patternX, key: "patternX"},
                    {label: "Y", maximum: dialog.itemDetails.patternY, key: "patternY"},
                    {label: "Z", maximum: dialog.itemDetails.patternZ, key: "patternZ"}
                ]
                delegate: RowLayout {
                    id: variant
                    required property var modelData
                    visible: modelData.maximum > 1
                    Text { text: variant.modelData.label; color: Colors.c("muted") }
                    DmeSpinBox {
                        objectName: variant.modelData.key
                        from: 1
                        to: Math.max(1, variant.modelData.maximum || 1)
                        value: dialog[variant.modelData.key] + 1
                        onValueModified: dialog[variant.modelData.key] = value - 1
                    }
                }
            }
            Item { Layout.fillWidth: true }
        }
        RowLayout {
            visible: dialog.missile
            Layout.fillWidth: true
            Text { text: "Direction"; color: Colors.c("muted") }
            DmeComboBox {
                objectName: "missileDirection"
                model: ["North", "North-east", "East", "South-east", "South", "South-west", "West", "North-west"]
                currentIndex: dialog.direction
                onActivated: index => dialog.direction = index
                Layout.preferredWidth: 140
            }
            Text { text: "Tiles"; color: Colors.c("muted") }
            DmeSpinBox { from: 1; to: 6; value: dialog.distance; onValueModified: dialog.distance = value }
            Text { text: "Flight ms"; color: Colors.c("muted") }
            DmeSpinBox { from: 100; to: 5000; stepSize: 100; value: dialog.travelMs; onValueModified: dialog.travelMs = value }
            Item { Layout.fillWidth: true }
        }
        RowLayout {
            Layout.fillWidth: true
            DmeButton {
                objectName: "animationPlayPause"
                visible: !dialog.itemMode
                text: dialog.playing ? "Pause" : "Play"
                enabled: !!dialog.preview.ids
                onClicked: {
                    dialog.playing = !dialog.playing;
                }
            }
            DmeButton { objectName: "animationRestart"; text: "Restart"; onClicked: dialog.itemMode ? dialog.resetItemPreview() : dialog.restart() }
            DmeButton { objectName: "animationStep"; text: "Next frame"; enabled: !!dialog.preview.ids && dialog.preview.frames > 1; onClicked: dialog.stepFrame() }
            Text {
                text: dialog.preview.ids ? "Frame " + (dialog.preview.frame + 1) + "/" + dialog.preview.frames + "  ·  " + dialog.preview.width + " × " + dialog.preview.height + " tiles" : ""
                color: Colors.c("muted"); Layout.fillWidth: true
            }
            DmeButton { text: "Close"; onClicked: dialog.close() }
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: Colors.c("muted")
            visible: !dialog.itemMode
            text: "1 tile = 32 pixels. Yellow: origin; green: missile target. Preview only; maps are unchanged.\n"
                  + (dialog.missile ? "Flight time is illustrative and adjustable; assets define the directional sprites, not the travel speed."
                                    : "Playback repeats for inspection. DAT timing uses duration midpoints; older assets use 100 ms per frame.")
        }
    }
}
