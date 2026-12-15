import QtQuick
import "themes/tibia" as TibiaSkin
import QtQuick.Controls
import QtQuick.Dialogs as Dialogs
import QtCore
import Tibia 1.0
import "style"
import "components"
import "themes/fluent/Colors.js" as FluentColors

Rectangle {
    id: paletteRoot

    required property var app

    required property var mapCtrl
    readonly property bool tibiaUi: Backend.uiTheme.style === "tibia-ui"
    property bool floating: false
    property var brushDockSettings
    signal toolsDockDragStarted()
    signal brushDockDragStarted()
    signal brushDockDragMoved(real sceneX, real sceneY)
    signal brushDockDragFinished(real sceneX, real sceneY)
    signal brushDockDragCanceled()
    readonly property string currentKind: paletteCol.currentKind

    signal collapseRequested
    signal revealRequested
    property bool positionLocked: false
    signal lockRequested
    signal dragStarted(real sceneX, real sceneY)
    signal dragMoved(real sceneX, real sceneY)
    signal dragFinished
    signal dragCanceled

    function selectKind(kind) {
        paletteCol.selectKind(kind);
    }

    function profilePage(index) {
        clearPaletteSearch();
        paletteCol.selectKind("RAW Palette");
        grid.positionViewAtIndex(Math.max(0, Math.min(index, grid.count - 1)), GridView.Beginning);
    }

    function clearPaletteSearch() {
        palSearch.text = "";
        paletteCol.pendingSearchText = "";
        searchDebounce.stop();
        paletteFilter.searchText = "";
    }

    function positionItem(serverId) {
        Qt.callLater(function () {
            Qt.callLater(function () {
                // A queued selection may outlive the palette while a panel closes.
                if (!paletteCol || !grid)
                    return;
                if (paletteCol.currentKind === "Doodad Palette") {
                    const doodadRow = doodadGrid.rowForServerId(serverId);
                    if (doodadRow >= 0) {
                        doodadGrid.currentIndex = doodadRow;
                        doodadGrid.positionViewAtIndex(doodadRow, GridView.Center);
                    }
                    return;
                }
                const row = paletteFilter.rowForServerId(serverId);
                if (row >= 0) {
                    grid.currentIndex = row;
                    grid.positionViewAtIndex(row, GridView.Center);
                }
            });
        });
    }

    function showItemLocation(category, tileset, serverId) {
        revealRequested();
        // A previous palette selection overrides the active brush highlight,
        // even when navigation stays in the same category and tileset.
        grid.clearSelection();
        doodadGrid.clearSelection();
        clearPaletteSearch();
        if (tileset && tileset.length > 0) {
            paletteCol.selectCategoryTileset(category, tileset);
        } else {
            paletteCol.selectKind("RAW Palette");
            Qt.callLater(function () { paletteCol.selectSubIndex(paletteCol.subNames.indexOf("Others")); });
        }
        positionItem(serverId);
    }

    function selectRaw(serverId) {
        mapCtrl.houseBrush = 0;
        mapCtrl.eraseMode = false;
        mapCtrl.lassoMode = false;
        const tileset = Backend.tilesetStore.tilesetForItem("raw", serverId);
        showItemLocation("raw", tileset || "Others", serverId);
        mapCtrl.brushServerId = serverId;
    }

    function selectContextBrush(option) {
        if (!option)
            return;
        // Validate against current definitions before changing the palette.
        if (option.kind !== "raw"
                && mapCtrl.typedBrushName(option.kind, option.serverId) !== option.name)
            return;
        showItemLocation(option.category, option.tileset, option.displayedServerId);
        if (option.kind === "raw") {
            mapCtrl.houseBrush = 0;
            mapCtrl.eraseMode = false;
            mapCtrl.lassoMode = false;
            mapCtrl.brushServerId = option.serverId;
        } else {
            mapCtrl.useTypedBrush(option.kind, option.serverId);
        }
    }

    function selectSpawn() {
        revealRequested();
        clearPaletteSearch();
        paletteCol.selectKind("Creature Palette");
        mapCtrl.houseBrush = 0;
        mapCtrl.eraseMode = false;
        mapCtrl.lassoMode = false;
        mapCtrl.spawnBrush = true;
        mapCtrl.selectionMode = false;
    }

    function selectBrush(serverId) {
        const brushName = mapCtrl.brushForServerId(serverId);
        if (brushName.length === 0) {
            selectRaw(serverId);
            return;
        }

        let category = Backend.brushStore.isDoodadBrushItem(serverId)
                ? "doodad" : "terrain";
        if (Backend.brushStore.isDoorItem(serverId)) {
            category = "door";
        } else if (Backend.brushStore.isCarpetBrushItem(serverId)
                   || Backend.brushStore.isTableBrushItem(serverId)) {
            category = Backend.tilesetStore.tilesetForItem("collection", serverId) !== ""
                    ? "collection" : "doodad";
        }
        let tileset = Backend.tilesetStore.tilesetForItem(category, serverId);
        let displayedServerId = serverId;

        if (tileset.length === 0) {
            const names = Backend.tilesetStore.namesFor(category);
            for (let i = 0; i < names.length && tileset.length === 0; ++i) {
                const ids = Backend.tilesetStore.itemsFor(category, names[i]);
                for (let j = 0; j < ids.length; ++j) {
                    if (mapCtrl.brushForServerId(ids[j]) === brushName) {
                        tileset = names[i];
                        displayedServerId = ids[j];
                        break;
                    }
                }
            }
        }

        if (tileset.length === 0) {
            showItemLocation("raw",
                             Backend.tilesetStore.tilesetForItem("raw", serverId),
                             serverId);
            mapCtrl.useGroundBrush(serverId);
            return;
        }

        showItemLocation(category, tileset, displayedServerId);
        mapCtrl.useGroundBrush(displayedServerId);
    }

    function selectCreature(name, isNpc) {
        if (!name || name.length === 0)
            return;
        revealRequested();
        clearPaletteSearch();
        paletteCol.selectKind("Creature Palette");
        paletteCol.creatureFilterType = isNpc ? "npc" : "monster";
        mapCtrl.houseBrush = 0;
        mapCtrl.eraseMode = false;
        mapCtrl.lassoMode = false;
        mapCtrl.selectCreatureBrush(name, isNpc === true);
        mapCtrl.selectionMode = false;
        Qt.callLater(function () {
            creatureList.positionCreature(name, isNpc === true);
        });
    }

    function selectHouse(houseId) {
        if (houseId <= 0)
            return;
        revealRequested();
        clearPaletteSearch();
        paletteCol.selectKind("House Palette");
        Qt.callLater(function () {
            if (houseCol.selectHouseId(houseId)) {
                mapCtrl.eraseMode = false;
                mapCtrl.lassoMode = false;
                mapCtrl.selectionMode = false;
            }
        });
    }

    function selectPrefabPalette(name, prefabName) {
        revealRequested();
        clearPaletteSearch();
        paletteCol.selectCategoryTileset("doodad", name);
        Qt.callLater(function () {
            const index = paletteCol.subNames.indexOf(name);
            if (index >= 0)
                subCombo.currentIndex = index;
            if (prefabName && prefabName.length > 0)
                mapCtrl.useDoodadBrush(prefabName);
        });
    }

    width: 210
    color: (("transparent"))
    radius: 0
    border {
        width: 0
        color: "#242D38"
    }

    Rectangle {
        id: paletteDockEdge
        anchors {
            right: parent.right
            top: parent.top
            bottom: parent.bottom
            rightMargin: 1
            topMargin: 8
            bottomMargin: 8
        }
        width: 2
        radius: 1
        visible: false
        color: "#7A7A7A"
    }


    MouseArea {
        anchors.fill: parent
        enabled: paletteRoot.tibiaUi
        acceptedButtons: Qt.AllButtons
        onWheel: wheel => wheel.accepted=true
    }
    Loader {
        id: floatingFrame
        objectName: "floatingPaletteBackground"
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        height: Math.max(60, paletteCol.y + paletteContents.y + paletteContents.height + 4)
        active: paletteRoot.tibiaUi
        sourceComponent: TibiaSkin.TibiaPopupWindow {
            movable: true
            floating: paletteRoot.floating
            closeToolTip: "Close palette (Ctrl+B)"
            caption: "Palette"
            centerCaption: true
            showLockButton: true
            locked: paletteRoot.positionLocked
            onCloseRequested: paletteRoot.collapseRequested()
            onLockRequested: paletteRoot.lockRequested()
            onDragStarted: (x,y) => paletteRoot.dragStarted(x,y)
            onDragMoved: (x,y) => paletteRoot.dragMoved(x,y)
            onDragFinished: paletteRoot.dragFinished()
            onDragCanceled: paletteRoot.dragCanceled()
        }
    }

    Rectangle {
        visible: !paletteRoot.tibiaUi
        x: 6; y: 6; width: parent.width - 12
        height: parent.height - 12
        color: FluentColors.c("surface"); border.color: FluentColors.c("border"); radius: 6
        Rectangle { x: 1; y: 30; width: parent.width - 2; height: 1; color: FluentColors.c("border") }
        Rectangle { x: 10; y: paletteCol.y + fluentTools.y - 14; width: parent.width - 20; height: 1; color: FluentColors.c("separator") }
        Rectangle { x: 10; y: paletteCol.y + brushSizeBox.y - 14; width: parent.width - 20; height: 1; color: FluentColors.c("separator") }
    }


    PaletteFilter {
        id: paletteFilter
        sourceModel: Backend.otbReader
        sprReader: Backend.sprReader
        brushStore: Backend.brushStore
        hideInvisibleSprites: paletteRoot.app.settings.hideInvisibleSprites
        hideNamedItems: paletteRoot.app.settings.hideNamedItems
    }

    Column {
        id: paletteCol
        anchors.fill: parent
        anchors.leftMargin: paletteRoot.tibiaUi ? 8 : 16
        anchors.rightMargin: paletteRoot.tibiaUi ? 8 : 16
        anchors.topMargin: paletteRoot.tibiaUi ? 25 : 16
        anchors.bottomMargin: paletteRoot.tibiaUi ? 8 : 16
        spacing: paletteRoot.tibiaUi ? 8 : 16

        property var kinds: ["Recent", "Favorites", "Terrain Palette", "Doodad Palette", "Collection Palette", "Door Palette", "Item Palette", "RAW Palette", "Creature Palette", "House Palette", "My Palettes"]
        property bool creatureMode: currentKind === "Creature Palette"
        property string creatureFilterType: "all"
        property bool collectionMonstersSelected: false
        readonly property var collectionMonsters: {
            const revision = Backend.tilesetStore.revision;
            return currentCategory === "collection" && currentSubName !== ""
                    ? Backend.tilesetStore.monstersFor(currentSubName) : [];
        }
        readonly property bool mixedCollection: collectionMonsters.length > 0 && !!currentEntries && currentEntries.length > 0
        readonly property bool showingCollectionMonsters: collectionMonsters.length > 0
                && (collectionMonstersSelected || !mixedCollection)
        readonly property bool showingCreatures: creatureMode || showingCollectionMonsters
        property bool houseMode: currentKind === "House Palette"
        property string currentKind: kindCombo.currentText
        property int displayedCount: showingCreatures ? creatureList.count
                                                  : (houseMode ? houseCol.houses.length
                                                               : (currentKind === "Doodad Palette"
                                                                  ? doodadGrid.count : grid.count))

        property string currentCategory: {
            switch (currentKind) {
            case "Terrain Palette":
                return "terrain";
            case "Doodad Palette":
                return "doodad";
            case "Collection Palette":
                return "collection";
            case "Door Palette":
                return "door";
            case "Item Palette":
                return "item";
            case "RAW Palette":
                return "raw";
            default:
                return "";
            }
        }

        property var subNames: {
            const _r = Backend.tilesetStore.revision;
            if (currentCategory !== "")
                return Backend.tilesetStore.namesFor(currentCategory);
            if (currentKind === "My Palettes")
                return app.customPaletteNames;
            return [];
        }
        property bool quickCollection: currentKind === "Recent" || currentKind === "Favorites"
        property bool showSub: !quickCollection
                               && !creatureMode && !houseMode
        property string currentSubName: (subCombo.currentIndex >= 0 && subCombo.currentIndex < subNames.length) ? subNames[subCombo.currentIndex] : ""
        onCurrentSubNameChanged: {
            collectionMonstersSelected = false;
            grid.clearSelection();
            doodadGrid.clearSelection();
        }

        property string currentCustomName: currentKind === "My Palettes" ? currentSubName : ""

        property bool canDeleteCurrentTileset: {
            const _r = Backend.tilesetStore.revision;
            return (
                currentSubName !== "" &&
                (currentKind === "My Palettes" ||
                    (currentCategory !== "" &&
                        Backend.tilesetStore.isCustomOnly(currentCategory, currentSubName)))
            );
        }

        property var currentEntries: {
            const _r = Backend.tilesetStore.revision;
            if (currentKind === "Recent")
                return app.recentBrushIds;
            if (currentKind === "Favorites")
                return app.favoriteBrushIds;
            if (currentSubName === "")
                return [];
            if (currentKind === "My Palettes")
                return app.customPalettes[currentSubName] || [];
            return Backend.tilesetStore.entriesFor(currentCategory, currentSubName);
        }
        onCurrentEntriesChanged: {
            if (currentEntries === null) {
                paletteFilter.mode = "all";
                return;
            }
            if (quickCollection || (currentCategory !== "" && !(currentCategory === "raw" && currentSubName === "Others")))
                paletteFilter.setOrderedIds(currentEntries);
            else
                paletteFilter.setIds(currentEntries);
        }

        property string pendingSearchText: ""
        function queueSearch(text) {
            pendingSearchText = text;
            searchDebounce.restart();
        }

        Timer {
            id: searchDebounce
            interval: 120
            repeat: false
            onTriggered: {
                paletteFilter.searchText = paletteCol.pendingSearchText;
            }
        }

        function selectCustomPalette(name) {
            selectKind("My Palettes");
            Qt.callLater(function () {
                var idx = app.customPaletteNames.indexOf(name);
                if (idx >= 0)
                    subCombo.currentIndex = idx;
            });
        }

        function selectKind(kind) {
            var idx = kinds.indexOf(kind);
            if (idx >= 0) {
                kindCombo.currentIndex = idx;
                app.settings.lastPaletteKind = kind;
            }
        }

        function initialKindIndex() {
            const savedIndex = kinds.indexOf(app.settings.lastPaletteKind);
            if (savedIndex >= 0)
                return savedIndex;
            return (kinds.indexOf("RAW Palette"));
        }

        function selectSubIndex(index) {
            subCombo.currentIndex = index;
            app.settings.lastPaletteKind = currentKind;
            if (currentCategory === "raw" && index >= 0 && index < subNames.length)
                app.settings.lastRawTileset = subNames[index];
        }

        function restoreSubIndex() {
            if (currentCategory === "raw") {
                // Resolve by name after each reload; indices vary between profiles.
                // Keep a missing saved name so a later profile can restore it.
                subCombo.currentIndex = Math.max(0, subNames.indexOf(app.settings.lastRawTileset));
            } else if (subCombo.model.length > 0
                       && (subCombo.currentIndex < 0 || subCombo.currentIndex >= subCombo.model.length)) {
                subCombo.currentIndex = 0;
            }
        }

        function selectCategoryTileset(category, name, showMonsters) {
            const kindName = {
                terrain: "Terrain Palette",
                doodad: "Doodad Palette",
                collection: "Collection Palette",
                door: "Door Palette",
                item: "Item Palette",
                raw: "RAW Palette"
            }[category];
            selectKind(kindName);
            Qt.callLater(function () {
                var idx = paletteCol.subNames.indexOf(name);
                if (idx >= 0) {
                    paletteCol.selectSubIndex(idx);
                    paletteCol.collectionMonstersSelected = showMonsters === true;
                }
            });
        }


        Column {
            id: controlsColumn
            visible: true
            width: parent.width
            height: visible ? implicitHeight : 0
            spacing: 8

            Item {
                visible: !paletteRoot.tibiaUi; width: parent.width; height: visible ? 22 : 0
                Text { anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: -4; text: "Palette"; color: FluentColors.c("heading"); font.family: "Segoe UI"; font.pixelSize: 13; font.weight: Font.DemiBold }
                MouseArea {
                    anchors.fill: parent; anchors.rightMargin: 52
                    cursorShape: paletteRoot.positionLocked ? Qt.ArrowCursor : Qt.SizeAllCursor
                    onPressed: mouse => {
                        const p = mapToItem(null, mouse.x, mouse.y);
                        paletteRoot.dragStarted(p.x, p.y);
                    }
                    onPositionChanged: mouse => {
                        if (!pressed) return;
                        const p = mapToItem(null, mouse.x, mouse.y);
                        paletteRoot.dragMoved(p.x, p.y);
                    }
                    onReleased: paletteRoot.dragFinished()
                    onCanceled: paletteRoot.dragCanceled()
                    onDoubleClicked: paletteRoot.lockRequested()
                }
                ToolButton {
                    id: paletteLockButton
                    objectName: "paletteLockButton"
                    anchors.right: paletteCloseButton.left
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.verticalCenterOffset: -4
                    width: 24; height: 22
                    padding: 0
                    focusPolicy: Qt.NoFocus
                    onClicked: paletteRoot.lockRequested()
                    contentItem: Image {
                        source: "image://tibiaui/fluent-icon/" + (paletteRoot.positionLocked ? "lock/" : "unlock/")
                                + String(FluentColors.c(paletteRoot.positionLocked ? "accent" : "muted")).replace("#", "")
                        sourceSize: Qt.size(16, 16)
                        fillMode: Image.Pad
                    }
                    background: Rectangle {
                        radius: 2
                        color: paletteLockButton.down ? FluentColors.c("pressed")
                             : paletteLockButton.hovered ? FluentColors.c("hover") : "transparent"
                    }
                    Accessible.name: paletteRoot.positionLocked ? "Unlock palette position" : "Lock palette position"
                    ToolTip.visible: hovered
                    ToolTip.delay: 550
                    ToolTip.text: Accessible.name
                }
                ToolButton {
                    id: paletteCloseButton
                    objectName: "paletteCloseButton"
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.verticalCenterOffset: -4
                    width: 24; height: 22
                    padding: 0
                    focusPolicy: Qt.NoFocus
                    onClicked: paletteRoot.collapseRequested()
                    contentItem: Image {
                        source: "image://tibiaui/fluent-icon/close/" + String(FluentColors.c("muted")).replace("#", "")
                        sourceSize: Qt.size(16, 16)
                        fillMode: Image.Pad
                    }
                    background: Rectangle {
                        radius: 2
                        color: paletteCloseButton.down ? FluentColors.c("pressed")
                             : paletteCloseButton.hovered ? FluentColors.c("hover") : "transparent"
                    }
                    Accessible.name: "Close palette"
                    ToolTip.visible: hovered
                    ToolTip.delay: 550
                    ToolTip.text: "Close palette (Ctrl+B)"
                }
            }
            DmeComboBox {
                id: kindCombo
                objectName: "paletteKindCombo"
                paletteCategories: true
                width: parent.width
                height: paletteRoot.tibiaUi ? 28 : 29
                model: paletteCol.kinds
                currentIndex: paletteCol.initialKindIndex()
                onActivated: index => paletteCol.selectKind(paletteCol.kinds[index])
            }

            Text {
                visible: paletteCol.showSub || paletteCol.creatureMode
                text: paletteCol.creatureMode ? "Type:"
                      : (paletteCol.currentKind === "My Palettes" ? "Palette" : "Tileset:")
                color: "#D8DADD"
                font.pixelSize: paletteRoot.tibiaUi ? 12 : 10
                font.family: (FluentColors.family())
                font.bold: true
            }
            DmeComboBox {
                id: subCombo
                objectName: "paletteTilesetCombo"
                visible: paletteCol.showSub || paletteCol.creatureMode
                width: parent.width
                height: paletteRoot.tibiaUi ? 28 : 23
                model: paletteCol.creatureMode
                       ? ["All creatures", "Monsters", "NPCs"] : paletteCol.subNames
                currentIndex: paletteCol.creatureMode
                              ? (paletteCol.creatureFilterType === "monster" ? 1
                                 : (paletteCol.creatureFilterType === "npc" ? 2 : 0))
                              : (paletteCol.currentCategory === "raw"
                                 ? Math.max(0, paletteCol.subNames.indexOf(app.settings.lastRawTileset)) : 0)
                onActivated: index => {
                    if (paletteCol.creatureMode)
                        paletteCol.creatureFilterType = index === 1
                                ? "monster" : (index === 2 ? "npc" : "all");
                    else
                        paletteCol.selectSubIndex(index);
                }
                onModelChanged: paletteCol.restoreSubIndex()
            }

            Row {
                width: parent.width
                spacing: 4
                DmeTextField {
                    id: palSearch
                    width: (parent.width - 36)
                    height: 29
                    placeholderText: paletteCol.showingCreatures ? "Search creatures…" : "Search items or ID…"
                    onTextChanged: paletteCol.queueSearch(text)
                }
                ToolButton {
                    id: fluentFilterButton
                    objectName: "fluentFilterButton"
                    visible: true
                    width: 32; height: 29
                    Accessible.name: "Palette filters"
                    onClicked: fluentFilterMenu.popup()
                    background: Rectangle {
                        radius: 4; border.color: FluentColors.c("border")
                        TibiaSkin.TibiaSkin { anchors.fill: parent; kind: "button"; pressed: fluentFilterButton.down; selected: !!paletteRoot.app.settings.hideInvisibleSprites || !!paletteRoot.app.settings.hideNamedItems }
                        color: paletteRoot.app.settings.hideInvisibleSprites || paletteRoot.app.settings.hideNamedItems ? FluentColors.c("selected") : fluentFilterButton.down ? FluentColors.c("pressed") : fluentFilterButton.hovered ? FluentColors.c("hover") : FluentColors.c("button")
                    }
                    contentItem: Canvas {
                        onPaint: {
                            const ctx = getContext("2d");
                            ctx.reset();
                            ctx.strokeStyle = FluentColors.c("muted");
                            ctx.lineWidth = 1.5;
                            const x = width / 2,
                                y = height / 2;
                            ctx.beginPath();
                            ctx.moveTo(x - 9, y - 8);
                            ctx.lineTo(x + 9, y - 8);
                            ctx.lineTo(x + 3, y - 1);
                            ctx.lineTo(x + 3, y + 8);
                            ctx.lineTo(x - 3, y + 5);
                            ctx.lineTo(x - 3, y - 1);
                            ctx.closePath();
                            ctx.stroke();
                        }
                    }
                    DmeMenu {
                        id: fluentFilterMenu
                        objectName: "fluentFilterMenu"
                        DmeMenuItem {
                            objectName: "fluentHideInvisibleSprites"
                            text: "Hide invisible sprites"; checkable: true
                            checked: paletteRoot.app.settings.hideInvisibleSprites
                            onTriggered: paletteRoot.app.settings.hideInvisibleSprites = checked
                        }
                        DmeMenuItem {
                            objectName: "fluentHideNamedItems"
                            text: "Hide named items"; checkable: true
                            checked: paletteRoot.app.settings.hideNamedItems
                            onTriggered: paletteRoot.app.settings.hideNamedItems = checked
                        }
                    }
                }
            }

            Row {
                width: parent.width
                spacing: 4
                visible: paletteCol.mixedCollection

                DmeButton {
                    objectName: "collectionItemsTab"
                    width: (parent.width - parent.spacing) / 2
                    text: "Items"
                    checked: !paletteCol.showingCollectionMonsters
                    onClicked: paletteCol.collectionMonstersSelected = false
                }
                DmeButton {
                    objectName: "collectionMonstersTab"
                    width: (parent.width - parent.spacing) / 2
                    text: "Monsters"
                    checked: paletteCol.showingCollectionMonsters
                    onClicked: paletteCol.collectionMonstersSelected = true
                }
            }

            Text {
                text: (paletteCol.showSub && paletteCol.currentSubName !== "" ? paletteCol.currentSubName : paletteCol.currentKind) + "  (" + paletteCol.displayedCount + ")"
                color: (FluentColors.c("heading"))
                font.pixelSize: paletteRoot.tibiaUi ? 11 : 12
                font.bold: true
                font.family: (FluentColors.family())
                elide: Text.ElideRight
                width: parent.width
            }
        }

        Item {
            id: paletteContents
            objectName: "paletteContents"
            width: parent.width
            height: Math.max(0, parent.height - controlsColumn.height - brushSizeBox.height - fluentTools.height - paletteCol.spacing * 3)
            clip: true
            property bool motionReady: false
            Component.onCompleted: motionReady = true

            function animateChange() {
                if (motionReady)
                    contentTransitionStart.restart();
            }
            Connections {
                target: paletteCol
                function onCurrentKindChanged() { paletteContents.animateChange(); }
                function onCurrentSubNameChanged() { paletteContents.animateChange(); }
            }
            Timer {
                id: contentTransitionStart
                interval: 0
                onTriggered: contentTransition.restart()
            }
            transform: Translate { id: contentOffset }
            ParallelAnimation {
                id: contentTransition
                NumberAnimation {
                    target: paletteContents; property: "opacity"
                    from: 0.35; to: 1; duration: 170
                    easing.type: Easing.OutCubic
                }
                NumberAnimation {
                    target: contentOffset; property: "y"
                    from: 6; to: 0; duration: 170
                    easing.type: Easing.OutCubic
                }
            }

            PaletteItemGrid {
                id: grid
                objectName: "paletteItemGrid"
                anchors.fill: parent
                visible: !paletteCol.showingCreatures && !paletteCol.houseMode
                         && paletteCol.currentKind !== "Doodad Palette"
                app: paletteRoot.app
                mapCtrl: paletteRoot.mapCtrl
                filterModel: paletteFilter
                currentKind: paletteCol.currentKind
                onContextMenuRequested: serverId => {
                    palItemMenu.sid = serverId;
                    palItemMenu.doodad = false;
                    palItemMenu.serverIds = grid.selectedServerIds.slice();
                    palItemMenu.popup();
                }
            }

            CreaturePaletteView {
                id: creatureList
                objectName: "creaturePaletteView"
                anchors.fill: parent
                visible: paletteCol.showingCreatures
                app: paletteRoot.app
                mapCtrl: paletteRoot.mapCtrl
                searchText: paletteFilter.searchText
                filterMode: paletteCol.creatureMode ? paletteCol.creatureFilterType : "collection"
                collectionMonsters: paletteCol.collectionMonsters
                onMonsterContextMenuRequested: name => {
                    monsterMenu.monster = name;
                    monsterMenu.sourceCollection = paletteCol.showingCollectionMonsters
                            ? paletteCol.currentSubName : "";
                    monsterMenu.popup();
                }
            }

            HousePaletteView {
                id: houseCol
                anchors.fill: parent
                visible: paletteCol.houseMode
                mapCtrl: paletteRoot.mapCtrl
            }

            DoodadPaletteGrid {
                id: doodadGrid
                objectName: "doodadPaletteGrid"
                filterModel: paletteFilter
                anchors.fill: parent
                visible: paletteCol.currentKind === "Doodad Palette"
                app: paletteRoot.app
                mapCtrl: paletteRoot.mapCtrl
                // Do not materialize every RAW Others item in the hidden Doodad model.
                itemIds: paletteCol.currentKind === "Doodad Palette" ? (paletteCol.currentEntries || []) : []
                categoryName: paletteCol.currentKind === "Doodad Palette" ? paletteCol.currentSubName : ""
                searchText: paletteFilter.searchText
                onContextMenuRequested: serverId => {
                    palItemMenu.sid = serverId;
                    palItemMenu.doodad = true;
                    palItemMenu.serverIds = doodadGrid.selectedServerIds.slice();
                    palItemMenu.popup();
                }
            }

        }

        FluentTools {
            id: fluentTools
            sectionFrame: paletteRoot.tibiaUi
            x: paletteRoot.tibiaUi ? -8 : 0
            width: parent.width + (paletteRoot.tibiaUi ? 16 : 0)
            readonly property bool shownInPalette: (!paletteRoot.brushDockSettings || paletteRoot.brushDockSettings.toolsDock !== "topbar")
            opacity: shownInPalette ? 1 : 0
            visible: shownInPalette || height > 0 || opacity > 0
            enabled: shownInPalette
            height: shownInPalette ? implicitHeight : 0
            clip: true
            Behavior on opacity { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
            Behavior on height { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
            onDockDragStarted: paletteRoot.toolsDockDragStarted()
            onDockDragMoved: (x,y) => paletteRoot.brushDockDragMoved(x,y)
            onDockDragFinished: (x,y) => paletteRoot.brushDockDragFinished(x,y)
            onDockDragCanceled: paletteRoot.brushDockDragCanceled()
            mapView: paletteRoot.mapCtrl
            onDoorsRequested: paletteRoot.selectKind("Door Palette")
        }

        PaletteBrushSizeSelector {
            id: brushSizeBox
            sectionFrame: paletteRoot.tibiaUi
            readonly property bool shownInPalette: !paletteRoot.brushDockSettings || paletteRoot.brushDockSettings.brushSizeDock !== "topbar"
            opacity: shownInPalette ? 1 : 0
            visible: shownInPalette || height > 0 || opacity > 0
            enabled: shownInPalette
            height: shownInPalette ? implicitHeight : 0
            clip: true
            Behavior on opacity { enabled: true; NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
            Behavior on height { enabled: true; NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
            onDockDragStarted: paletteRoot.brushDockDragStarted()
            onDockDragMoved: (x,y) => paletteRoot.brushDockDragMoved(x,y)
            onDockDragFinished: (x,y) => paletteRoot.brushDockDragFinished(x,y)
            onDockDragCanceled: paletteRoot.brushDockDragCanceled()
            x: paletteRoot.tibiaUi ? -8 : 0
            width: parent.width + (paletteRoot.tibiaUi ? 16 : 0)
            mapCtrl: paletteRoot.mapCtrl
        }
    }

    Dialogs.FileDialog {
        id: spriteExportDialog
        objectName: "spriteExportDialog"
        property int serverId: 0
        property bool doodad: false
        function prepare(serverId, doodad) {
            spriteExportDialog.serverId = serverId;
            spriteExportDialog.doodad = doodad;
            currentFolder = StandardPaths.writableLocation(StandardPaths.DownloadLocation);
            selectedFile = Backend.spriteExportUrl(serverId);
        }
        title: "Export sprite as PNG"
        fileMode: Dialogs.FileDialog.SaveFile
        nameFilters: ["PNG images (*.png)"]
        defaultSuffix: "png"
        onAccepted: {
            const error = Backend.exportSprite(serverId, selectedFile, doodad);
            if (error !== "") {
                spriteExportError.text = error;
                spriteExportError.open();
            }
        }
    }

    Dialogs.MessageDialog {
        id: spriteExportError
        title: "Export sprite failed"
        buttons: Dialogs.MessageDialog.Ok
    }

    Dialogs.FileDialog {
        id: obdExportDialog
        objectName: "obdExportDialog"
        property int serverId: 0
        title: "Export item as OBD (v2)"
        fileMode: Dialogs.FileDialog.SaveFile
        nameFilters: ["ObjectBuilder data (*.obd)"]
        defaultSuffix: "obd"
        onAccepted: {
            const error = Backend.exportObd(serverId, selectedFile);
            if (error !== "") {
                obdExportError.text = error;
                obdExportError.open();
            }
        }
    }

    Dialogs.MessageDialog {
        id: obdExportError
        title: "Export item failed"
        buttons: Dialogs.MessageDialog.Ok
    }

    Dialogs.MessageDialog {
        id: collectionError
        title: "Could not update collection"
        buttons: Dialogs.MessageDialog.Ok
    }

    DmeMenu {
        id: monsterMenu
        objectName: "monsterCollectionMenu"
        property string monster: ""
        property string sourceCollection: ""

        function showError() {
            collectionError.text = Backend.tilesetStore.errorString;
            collectionError.open();
        }

        DmeMenu {
            id: addMonsterMenu
            title: "Add to Collection"
            readonly property var collections: {
                const revision = Backend.tilesetStore.revision;
                return Backend.tilesetStore.namesFor("collection");
            }

            Instantiator {
                model: addMonsterMenu.collections
                delegate: DmeMenuItem {
                    required property string modelData
                    text: modelData
                    enabled: modelData !== monsterMenu.sourceCollection
                    onTriggered: {
                        if (!Backend.tilesetStore.addMonsterToCollection(modelData, monsterMenu.monster))
                            monsterMenu.showError();
                    }
                }
                onObjectAdded: (index, object) => addMonsterMenu.insertItem(index, object)
                onObjectRemoved: (index, object) => addMonsterMenu.removeItem(object)
            }
            MenuSeparator {
                visible: addMonsterMenu.collections.length > 0
            }
            DmeMenuItem {
                text: "New collection..."
                onTriggered: {
                    newPaletteDialog.pendingMonster = monsterMenu.monster;
                    newPaletteDialog.open();
                }
            }
        }

        DmeMenuItem {
            text: "Remove from Collection"
            visible: monsterMenu.sourceCollection !== ""
            height: visible ? implicitHeight : 0
            onTriggered: {
                if (!Backend.tilesetStore.removeMonsterFromCollection(monsterMenu.sourceCollection, monsterMenu.monster))
                    monsterMenu.showError();
            }
        }
    }

    DmeMenu {
        id: palItemMenu
        objectName: "paletteItemMenu"
        property int sid: 0
        property bool doodad: false
        property var serverIds: []

        DmeMenuItem {
            text: palItemMenu.serverIds.length + " items selected"
            enabled: false
            visible: palItemMenu.serverIds.length > 1
            height: visible ? implicitHeight : 0
        }

        DmeMenuItem {
            text: "Copy Server ID"
            enabled: palItemMenu.sid > 0
            onTriggered: Backend.fileTools.setClipboard(String(palItemMenu.sid))
        }
        DmeMenuItem {
            text: "Export sprite..."
            enabled: palItemMenu.sid > 0
            onTriggered: {
                spriteExportDialog.prepare(palItemMenu.sid, palItemMenu.doodad);
                spriteExportDialog.open();
            }
        }
        DmeMenuItem {
            objectName: "exportItemObdAction"
            text: "Export item as OBD..."
            enabled: palItemMenu.sid > 0
            onTriggered: {
                obdExportDialog.serverId = palItemMenu.sid;
                obdExportDialog.currentFolder = StandardPaths.writableLocation(StandardPaths.DownloadLocation);
                obdExportDialog.selectedFile = Backend.obdExportUrl(palItemMenu.sid);
                obdExportDialog.open();
            }
        }
        MenuSeparator {}

        CategoryAddMenu {
            category: "terrain"
            label: "Terrain Palette"
        }
        CategoryAddMenu {
            category: "doodad"
            label: "Doodad Palette"
        }
        CategoryAddMenu {
            category: "item"
            label: "Item Palette"
        }
        CategoryAddMenu {
            category: "collection"
            label: "Collection Palette"
        }
        CategoryAddMenu {
            category: "door"
            label: "Door Palette"
        }
        CategoryAddMenu {
            category: "raw"
            label: "RAW Palette"
        }

        DmeMenu {
            id: addToMenu
            title: "My Palettes"
            Instantiator {
                model: app.customPaletteNames
                delegate: DmeMenuItem {
                    text: modelData
                    onTriggered: app.addItemsToPalette(modelData, palItemMenu.serverIds)
                }
                onObjectAdded: (index, object) => addToMenu.insertItem(index, object)
                onObjectRemoved: (index, object) => addToMenu.removeItem(object)
            }
            MenuSeparator {
                visible: app.customPaletteNames.length > 0
            }
            DmeMenuItem {
                text: "New palette..."
                onTriggered: {
                    newPaletteField.text = "";
                    newPaletteDialog.pendingServerIds = palItemMenu.serverIds.slice();
                    newPaletteDialog.targetCategory = "";
                    newPaletteDialog.open();
                }
            }
        }

        MenuSeparator {
            visible: paletteCol.showSub && paletteCol.currentSubName !== ""
                     && !(paletteCol.currentCategory === "raw" && paletteCol.currentSubName === "Others")
        }
        DmeMenuItem {
            readonly property bool allFavorites: palItemMenu.serverIds.length > 0
                    && palItemMenu.serverIds.every(id => app.isFavoriteBrush(id))
            text: allFavorites
                  ? "Remove from Favorites" : "Add to Favorites"
            onTriggered: {
                const remove = allFavorites;
                for (const id of palItemMenu.serverIds) {
                    if (app.isFavoriteBrush(id) === remove)
                        app.toggleFavoriteBrush(id);
                }
            }
        }
        DmeMenuItem {
            text: "Clear Recent"
            visible: paletteCol.currentKind === "Recent"
            height: visible ? implicitHeight : 0
            onTriggered: app.clearRecentBrushes()
        }
        MenuSeparator {}
        DmeMenuItem {
            text: "Remove from \"" + (paletteCol.currentKind === "My Palettes" ? paletteCol.currentCustomName : paletteCol.currentSubName) + "\""
            visible: paletteCol.showSub && paletteCol.currentSubName !== ""
            height: visible ? implicitHeight : 0
            onTriggered: {
                for (const id of palItemMenu.serverIds) {
                    if (paletteCol.currentKind === "My Palettes")
                        app.removeItemFromPalette(paletteCol.currentCustomName, id);
                    else
                        Backend.tilesetStore.removeItem(paletteCol.currentCategory, paletteCol.currentSubName, id);
                }
            }
        }
    }

    component CategoryAddMenu: DmeMenu {
        id: catMenu
        required property string category
        required property string label
        readonly property int tilesetRevision: Backend.tilesetStore.revision
        objectName: "paletteAdd_" + category
        title: label
        Instantiator {

            model: {
                catMenu.tilesetRevision;
                const names = Backend.tilesetStore.namesFor(catMenu.category);
                return catMenu.category === "raw" ? names.filter(name => name !== "Others") : names;
            }
            delegate: DmeMenuItem {
                text: modelData
                onTriggered: Backend.tilesetStore.addItems(catMenu.category, modelData, palItemMenu.serverIds)
            }
            onObjectAdded: (index, object) => catMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => catMenu.removeItem(object)
        }
        MenuSeparator {
            visible: {
                catMenu.tilesetRevision;
                return Backend.tilesetStore.namesFor(catMenu.category).length > 0;
            }
        }
        DmeMenuItem {
            text: "New tileset..."
            onTriggered: {
                newPaletteField.text = "";
                newPaletteDialog.pendingServerIds = palItemMenu.serverIds.slice();
                newPaletteDialog.targetCategory = catMenu.category;
                newPaletteDialog.open();
            }
        }
    }

    DmeDialog {
        id: newPaletteDialog
        objectName: "newPaletteDialog"
        property var pendingServerIds: []
        property string targetCategory: ""
        property string pendingMonster: ""
        property string errorText: ""
        title: pendingMonster !== "" ? "New collection"
               : targetCategory === "" ? "New palette" : "New tileset"

        function commit() {
            var name = newPaletteField.text.trim();
            if (pendingMonster !== "") {
                if (!Backend.tilesetStore.newMonsterCollection(name, pendingMonster)) {
                    errorText = Backend.tilesetStore.errorString;
                    return;
                }
                paletteRoot.clearPaletteSearch();
                paletteCol.selectCategoryTileset("collection", name, true);
                close();
                return;
            }
            if (name === "")
                return;
            if (targetCategory === "") {
                if (app.addCustomPalette(name) && pendingServerIds.length > 0)
                    app.addItemsToPalette(name, pendingServerIds);
                paletteCol.selectCustomPalette(name);
            } else {
                if (Backend.tilesetStore.newTileset(targetCategory, name) && pendingServerIds.length > 0)
                    Backend.tilesetStore.addItems(targetCategory, name, pendingServerIds);
                paletteCol.selectCategoryTileset(targetCategory, name);
            }
            pendingServerIds = [];
            newPaletteDialog.close();
        }

        onOpened: {
            newPaletteField.text = "";
            errorText = "";
            newPaletteField.focusEditor();
        }
        onClosed: pendingMonster = ""

        contentItem: Column {
            spacing: 10
            DmeTextField {
                id: newPaletteField
                objectName: "newPaletteName"
                width: 220
                placeholderText: newPaletteDialog.pendingMonster !== "" ? "Collection name"
                                 : newPaletteDialog.targetCategory === "" ? "Palette name" : "Tileset name"
                onAccepted: newPaletteDialog.commit()
            }
            Text {
                visible: text !== ""
                width: newPaletteField.width
                wrapMode: Text.Wrap
                color: "#F85149"
                text: newPaletteDialog.errorText
            }
            Row {
                spacing: 6
                anchors.horizontalCenter: parent.horizontalCenter
                DmeButton {
                    text: "OK"
                    width: 90
                    onClicked: newPaletteDialog.commit()
                }
                DmeButton {
                    text: "Cancel"
                    width: 90
                    onClicked: newPaletteDialog.close()
                }
            }
        }
    }

    Connections {
        target: paletteRoot.mapCtrl
        function onBrushUsed(serverId) {
            paletteRoot.app.recordBrushUse(serverId);
        }
        function onBrushChanged() {
            if (paletteRoot.mapCtrl.brushServerId > 0) {
                if (paletteCol.currentKind === "Doodad Palette") {
                    const doodadRow = doodadGrid.rowForServerId(
                        paletteRoot.mapCtrl.brushServerId,
                        paletteRoot.mapCtrl.activeMaterialBrush || ""
                    );
                    if (doodadRow >= 0 && doodadGrid.currentIndex !== doodadRow) {
                        doodadGrid.currentIndex = doodadRow;
                        doodadGrid.positionViewAtIndex(doodadRow, GridView.Center);
                    }
                    return;
                }
                const name = paletteRoot.mapCtrl.activeMaterialBrush || "";
                var row = paletteFilter.rowForServerId(paletteRoot.mapCtrl.brushServerId, name);
                if (row < 0 && name !== "")
                    row = paletteFilter.rowForServerId(paletteRoot.mapCtrl.brushServerId);
                if (row >= 0 && grid.currentIndex !== row) {
                    grid.currentIndex = row;
                    grid.positionViewAtIndex(row, GridView.Center);
                }
            }
        }
    }
    ColorHighlight { targetItem: paletteRoot; colorKeys: ["surface", "border", "heading", "separator"] }
}
