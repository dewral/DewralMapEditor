pragma ComponentBehavior: Bound

import QtQuick
import "themes/tibia" as TibiaSkin
import QtQuick.Controls
import QtQuick.Window
import QtQuick.Dialogs
import Tibia 1.0
import "dialogs"
import "style"
import "controllers"
import "components"
import "objects"
import "themes/fluent/Colors.js" as FluentColors

DmeWindow {
    id: root
    readonly property bool clientBusy: typeof Backend.clientLoader !== "undefined" && Backend.clientLoader.busy
    required property var applicationSession
    readonly property var prefs: applicationSession.settings
    readonly property alias appController: app
    readonly property alias profileMapView: workspace.mapView
    /** True while the client object editor replaces the map workspace and its docks. */
    readonly property bool objectMode: splitView.objectsOnly
    function setObjectMode(enabled) {
        setWorkspaceMode(enabled ? "objects" : "map");
    }
    /** Shows the "map", the "objects" editor or both in "split" mode. */
    function setWorkspaceMode(mode) {
        if (mode !== "map") {
            objectWorkspaceLoader.active = true;
            objectWorkspaceLoader.item.ensureOpen();
        }
        activateObjects(mode === "objects" || (mode === "split" && splitView.objectsOnly));
        splitView.mode = mode;
    }
    /** Gives the keyboard to the object editor or to the map; keys must not reach the other one's selection. */
    function activateObjects(active) {
        splitView.objectsActive = active;
        if (active && !objectWorkspaceLoader.activeFocus)
            objectWorkspaceLoader.item.forceActiveFocus();
        else if (!active && objectWorkspaceLoader.activeFocus)
            workspace.mapView.forceActiveFocus();
    }
    function showObjectsBesideMap() {
        if (!splitView.objectsShown)
            setWorkspaceMode(splitView.available ? "split" : "objects");
        activateObjects(true);
    }
    /** Shows the item with this client id in the object editor, next to the map when the window is wide enough. */
    function editObject(clientId) {
        showObjectsBesideMap();
        objectWorkspaceLoader.item.showItem(clientId);
    }
    /** Shows the item with this client id in the object editor and opens AI Sprite Studio for it. */
    function openAiSpriteFor(clientId) {
        if (splitView.splitShown)
            activateObjects(true);
        else
            setObjectMode(true);
        objectWorkspaceLoader.item.openAiSpriteFor(clientId);
    }

    function toolEnvironment() {
        return {
            activityLoader: activityLoader,
            aiMapAssistantLoader: aiMapAssistantLoader,
            aiConnectDialog: aiConnectDialog,
            aiConnectLoader: aiConnectLoader,
            aiPanelHost: aiPanelHost,
            app: app,
            browseFieldLoader: browseFieldLoader,
            brushEditorLoader: brushEditorLoader,
            cleanupLoader: cleanupLoader,
            colorizeLoader: colorizeLoader,
            containerDialog: containerDialog,
            containerLoader: containerLoader,
            creatureManagerLoader: creatureManagerLoader,
            customMapGeneratorLoader: customMapGeneratorLoader,
            dungeonGeneratorLoader: dungeonGeneratorLoader,
            exportMinimapLoader: exportMinimapLoader,
            findItemLoader: findItemLoader,
            gotoPosLoader: gotoPosLoader,
            groundClusterGeneratorLoader: groundClusterGeneratorLoader,
            importMapLoader: importMapLoader,
            luaGeneratorLoader: luaGeneratorLoader,
            mapPropsLoader: mapPropsLoader,
            newMapLoader: newMapLoader,
            numberedZonesLoader: numberedZonesLoader,
            palette: palette,
            prefs: prefs,
            propsDialog: propsDialog,
            propsDialogLoader: propsDialogLoader,
            searchResultsLoader: searchResultsLoader,
            selectionItemLoader: selectionItemLoader,
            statsLoader: statsLoader,
            terrainGeneratorLoader: terrainGeneratorLoader,
            themeLoader: themeLoader,
            tileMapGenDialog: tileMapGenDialog,
            tileMapGenLoader: tileMapGenLoader,
            townsLoader: townsLoader,
            waypointsLoader: waypointsLoader,
            weatherLoader: weatherLoader,
            workspace: workspace
        };
    }
    property int smokeDocumentTiles: 0
    property bool smokeCreateDialog: false
    property int smokeDocumentVersion: 860
    function smokeDocumentStep(step, secondPath) {
        const docs = Backend.docMgr;
        console.log("DOCUMENT_STEP", step, "count", docs.count);
        if (step === 0) {
            if (!docs.current.loaded && !docs.current.newMap(512, 512, 860, 2, 22)) return false;
            smokeDocumentVersion = docs.current.suggestedClientVersion();
            smokeDocumentTiles = docs.current.tileCount;
            app.started = true;
            workspace.visible = true;
            root.editorPresented = true;
            root.opacity = 1;
            root.show();
        } else if (step === 1) {
            if (secondPath) {
                startupScreen.beginLoadMap(secondPath, String(smokeDocumentVersion));
            } else {
                docs.newDocument();
                if (!docs.current.newMap(512, 512, smokeDocumentVersion, 2, 22)) return false;
            }
        } else if (step === 2) {
            if (docs.count !== 2) return false;
            docs.currentIndex = 0;
        } else if (step === 3) {
            if (docs.current.tileCount !== smokeDocumentTiles) return false;
            docs.currentIndex = 1;
        } else if (step === 4) {
            smokeCreateDialog = app.loadedClientKey !== "";
            if (smokeCreateDialog) newMapDialog.open();
            else {
                docs.newDocument();
                if (!docs.current.newMap(256, 256, smokeDocumentVersion, 2, 22)) return false;
            }
        } else if (step === 5) {
            if (!smokeCreateDialog) return true;
            function findCreate(item) {
                if (item.objectName === "newMapCreateButton") return item;
                if (item.children)
                    for (let i = 0; i < item.children.length; ++i) {
                        const found = findCreate(item.children[i]);
                        if (found) return found;
                    }
                return null;
            }
            const button = findCreate(newMapLoader.item.contentItem);
            if (!button) return false;
            button.clicked();
        } else if (step === 6) {
            if (docs.count !== 3) return false;
            docs.currentIndex = 0;
        } else if (step === 7) {
            docs.closeDocument(2);
        } else if (step === 8) {
            docs.closeDocument(1);
            if (docs.count !== 1 || !docs.current.loaded || docs.current.tileCount !== smokeDocumentTiles)
                return false;
        }
        return true;
    }
    property int smokeWeatherUndoCount: 0
    function smokeWeatherRegions(path) {
        const map = Backend.docMgr.current;
        if (!map.newMap(512, 512, 860, 2, 22)) return false;
        workspace.mapView.placeItemAt(90, 90, 100);
        for (let y = 100; y <= 110; ++y)
            for (let x = 100; x <= 115; ++x) workspace.mapView.placeItemAt(x, y, 100);
        if (!map.saveFile(path)) return false;
        smokeWeatherUndoCount = map.undoCount;
        const layer = workspace.weatherRegions,
            doc = layer.document;
        workspace.visible = true;
        if (!doc || !doc.createRegion("smoke_swamp", "Swamp weather")) return false;
        doc.beginStroke();
        doc.paintRectangle(100, 100, 115, 110, 7, false);
        doc.paint(107, 105, 7, 1, false, true);
        doc.endStroke();
        if (doc.visibleRects(107, 105, 107, 105, 7).length !== 0) return false;
        doc.undoGeometry();
        if (doc.visibleRects(100, 100, 100, 100, 7).length !== 0) return false;
        doc.redoGeometry();
        if (doc.visibleRects(100, 100, 100, 100, 7).length === 0) return false;
        workspace.mapView.centerOnTile(107, 105, 7);
        layer.editing = true;
        layer.openPanel();
        if (!layer.smokePreview()) return false;
        root.width = 1400;
        root.height = 900;
        root.visibility = Window.Windowed;
        root.editorPresented = true;
        root.opacity = 1;
        if (!map.saveFile(path)) return false;
        smokeWeatherUndoCount = map.undoCount;
        console.log("WEATHER_REGIONS_UI_OK");
        return !map.dirty;
    }
    function prepareWeatherInput() {
        const layer = workspace.weatherRegions;
        layer.closePanel();
        layer.tool = "square";
        layer.radius = 0;
        layer.editing = true;
        workspace.mapView.centerOnTile(107, 105, 7);
        layer.refresh();
        const point = layer.mapToItem(
            null,
            (107 - layer.originX + 0.5) * workspace.mapView.tileSize,
            (105 - layer.originY + 0.5) * workspace.mapView.tileSize
        );
        console.log(
            "WEATHER_INPUT_POSITION",
            point.x,
            point.y,
            "visible",
            layer.visible,
            "size",
            layer.width,
            layer.height,
            "floor",
            workspace.mapView.floor,
            "loaded",
            Backend.otbmReader.loaded
        );
        return { x: point.x, y: point.y };
    }
    function verifyWeatherInput(phase) {
        const layer = workspace.weatherRegions,
            doc = layer.document;
        const filled = doc.visibleRects(107, 105, 107, 105, 7).length > 0;
        console.log(
            "WEATHER_INPUT_RESULT",
            phase,
            filled,
            "undo",
            Backend.docMgr.current.undoCount,
            smokeWeatherUndoCount
        );
        if (Backend.docMgr.current.undoCount !== smokeWeatherUndoCount + (phase === 0 ? 1 : 0)) return false;
        if (phase === 0) return filled;
        if (phase === 1)
            return !filled && doc.preview.rain === 55 && doc.visibleRects(100, 100, 100, 100, 7).length > 0;
        if (layer.editing) return false;
        layer.openPanel();
        layer.startTimedSmoke();
        console.log("WEATHER_REGIONS_INPUT_OK");
        return true;
    }
    function verifyWeatherTimeout() {
        const ok = workspace.weatherRegions.verifyTimedSmoke();
        if (ok) console.log("WEATHER_TEST_TIMEOUT_OK");
        return ok;
    }
    function smokeMapBrush() {
        if (!generationLibraryLoader.ensureLoaded()) return false;
        generationLibraryLoader.item.startOnMap();
        return generationLibraryLoader.item.mapSessionActive && workspace.proceduralBrushSession!==null;
    }
    function smokeGenerationLibrary() {
        if (!generationLibraryLoader.ensureLoaded()) return false;
        return generationLibraryLoader.status === Loader.Ready && generationLibraryLoader.item !== null;
    }
    function smokeTileMapGen() {
        if (!tileMapGenLoader.ensureLoaded()) return false;
        return tileMapGenLoader.status === Loader.Ready && tileMapGenLoader.item !== null;
    }
    function smokeSearchResults() {
        const menu = workspace.mapContextMenu;
        const entries = [];
        for (let i = 0; i < menu.count; ++i) entries.push(menu.itemAt(i).text || "");
        const copy = entries.indexOf("Copy");
        const selectors = [
            "Select Creature",
            "Select Spawn",
            "Select RAW",
            "Select Wallbrush",
            "Select Carpetbrush",
            "Select Tablebrush",
            "Select Doodadbrush",
            "Select Doorbrush",
            "Select Groundbrush",
            "Select Collection",
            "Select House"
        ];
        const first = entries.indexOf(selectors[0]);
        if (
            entries[0] !== "Cut" ||
            first <= entries.indexOf("Copy Item Name") ||
            entries[copy + 1] !== "Paste" ||
            entries[copy + 2] !== "Delete"
        )
            return false;
        for (let i = 0; i < selectors.length; ++i) if (entries[first + i] !== selectors[i]) return false;
        const properties = entries.findIndex(
            text =>
                text === "Properties" ||
                text === "Spawn properties" ||
                text.indexOf("Creature properties -") === 0
        );
        if (properties !== first + selectors.length + 1) return false;
        searchResultsDialog.openSearch("unique", false);
        let valid =
            sidePanelVisible &&
            searchResultsLoader.item !== null &&
            searchResultsLoader.item.parent === searchResultsHost &&
            searchResultsLoader.item.width === searchResultsHost.width;
        const previousWidth = width;
        const previousPreview = prefs.showIngamePreviewWindow;
        const previousSide = prefs.ingamePreviewDockSide;
        for (const viewport of [720, 1600]) {
            width = viewport;
            prefs.showIngamePreviewWindow = true;
            for (const side of ["left", "right"]) {
                prefs.ingamePreviewDockSide = side;
                valid =
                    valid &&
                    mapLeft + mapRight < width &&
                    (!compactSearchDock ||
                        previewDockHost.y >= searchResultsHost.y + searchResultsHost.height);
            }
        }
        prefs.showIngamePreviewWindow = previousPreview;
        prefs.ingamePreviewDockSide = previousSide;
        width = previousWidth;
        return valid;
    }
    // Both modern themes share one layout. Only their palettes differ.
    readonly property bool tibiaUi: Backend.uiTheme.style === "tibia-ui"
    readonly property int fluentTitleHeight: tibiaUi ? 26 : 34
    readonly property int editorFrameInset: tibiaUi ? 4 : 0
    readonly property int topBarHeight: (fluentTitleHeight + (tibiaUi ? 28 : 32))
    readonly property int minimumPaletteWidth: ((160))
    readonly property int maximumPaletteWidth: Math.floor(Math.min(width * 0.5, splitView.maximumPaletteWidth))
    readonly property real preferredPaletteWidth: tibiaUi ? prefs.tibiaPaletteWidth : prefs.fluentPaletteWidth

    // Render the native window without exposing an unfinished first frame.
    property bool editorPresented: false
    opacity: editorPresented ? 1 : 0
    Connections {
        target: app
        function onStartedChanged() {
            if (!app.started)
                root.editorPresented = false;
        }
    }
    onPresentedFrame: token => app.afterPresentedFrame(token)
    onFrameSwapped: {
        if (app.started && !Backend.otbmReader.loading)
            editorPresented = true;
    }
    // Present the editor maximized when leaving the startup screen.
    // Optional diagnostic size makes native UI comparisons repeatable without
    // changing normal window presentation or persisted user settings.
    readonly property size profileWindowSize: {
        const args=Qt.application.arguments, index=args.indexOf("--profile-window-size");
        if (args.indexOf("--load-profile")<0 || index<0 || index+1>=args.length) return Qt.size(0,0);
        const parts=String(args[index+1]).split("x");
        const w=Number(parts[0]), h=Number(parts[1]);
        return parts.length===2 && w>=720 && h>=480 && w<=7680 && h<=4320 ? Qt.size(w,h) : Qt.size(0,0);
    }
    visibility: app.started ? (profileWindowSize.width>0 ? Window.Windowed : Window.Maximized) : Window.Hidden
    width: profileWindowSize.width>0 ? profileWindowSize.width : 1000
    height: profileWindowSize.height>0 ? profileWindowSize.height : 680
    minimumWidth: 720
    minimumHeight: 480
    title: "Dewral Map Editor  -  " + (Backend.otbmReader.filePath !== "" ? Backend.fileTools.fileName(Backend.otbmReader.filePath) : "(no map)") + (Backend.otbmReader.dirty ? "  *" : "")

    flags: Qt.FramelessWindowHint | Qt.Window
    roundedCorners: !root.tibiaUi
    maximizeButton: maximizeWindowButton
    // An opaque native surface lets DWM apply the same window corners as
    // OTEditor's standard ApplicationWindow, including correct maximization.
    color: Qt.platform.os === "windows" ? FluentColors.c("background") : "transparent"

    // Custom caption contents cover the native frame's client pixels. Keep
    // the subtle OTEditor-style outline visible above those contents.
    Rectangle {
        anchors.fill: parent
        visible: !root.tibiaUi && root.visibility !== Window.Maximized
                 && root.visibility !== Window.FullScreen
        z: 1000
        color: "transparent"
        radius: root.tibiaUi ? 0 : Qt.platform.os === "windows" ? 8 : 6
        antialiasing: true
        border.width: 1
        border.color: "#505050"
    }

    onClosing: function (close) {
        if (app.appCloseAllowed) {
            close.accepted = true;
            return;
        }
        close.accepted = false;
        app.requestAppClose();
    }

    Rectangle {
        anchors.fill: parent
        visible: true
        color: FluentColors.c("background")
        Loader {
            anchors.fill: parent; active: root.tibiaUi
            sourceComponent: TibiaSkin.TibiaWindowFrame {
                objectName: "tibiaMainWindowFrame"
                headerHeight: root.fluentTitleHeight
                // MenuBox already supplies the separator below the title.
                captionDividerHeight: 0
                showHeader: false; showCloseButton: false; movable: false
            }
        }
    }



    Item {
        id: titleBar
        anchors {
            left: parent.left
            right: parent.right
            top: parent.top
            topMargin: 0
            leftMargin: 0
            rightMargin: 0
        }

        height: root.topBarHeight


        Rectangle {
            anchors.fill: parent
            visible: !root.tibiaUi
            color: FluentColors.c("titleBar")
            TibiaSkin.TibiaSkin { anchors.fill: parent }
            Rectangle { anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; height: 32; color: FluentColors.c("titleBar"); TibiaSkin.TibiaSkin { anchors.fill: parent } }
        }
        Loader {
            objectName: "mainMenuBox"
            x: 6; y: root.fluentTitleHeight; width: parent.width-12; height: 28
            active: root.tibiaUi
            sourceComponent: TibiaSkin.TibiaMenuBox { }
        }
        TibiaSkin.TibiaPanelHeader {
            objectName: "tibiaMainWindowHeader"
            // The existing native title drag area owns input; this header supplies pixels only.
            enabled: false
            visible: root.tibiaUi
            anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
            height: root.fluentTitleHeight
            captionHeight: root.fluentTitleHeight
            caption: root.title
            captionIconSource: "qrc:/ui/app-icon.png"
            captionIconSize: 20
            captionFontPixelSize: 14
            showCloseButton: false
            reservedButtons: 3
            reservedButtonWidth: 26
            movable: false
            windowActive: root.active
        }
        Image {
            visible: !root.tibiaUi
            x: 10; y: (root.fluentTitleHeight - height) / 2; width: 16; height: width
            source: "qrc:/ui/app-icon.png"
        }
        Text {
            visible: !root.tibiaUi
            x: root.tibiaUi ? 90 : 38; y: 0; height: root.fluentTitleHeight
            width: Math.max(0, parent.width - (root.tibiaUi ? 180 : 190))
            text: root.title
            color: root.tibiaUi ? "#dededb" : FluentColors.c("buttonText")
            font.pixelSize: 13; font.family: FluentColors.family()
            horizontalAlignment: root.tibiaUi ? Text.AlignHCenter : Text.AlignLeft
            font.bold: root.tibiaUi
            verticalAlignment: Text.AlignVCenter; elide: Text.ElideRight
        }



        Row {
            id: winButtons
            height: root.fluentTitleHeight
            anchors {
                right: parent.right
                top: parent.top
            }
            anchors.rightMargin: root.tibiaUi ? 4 : 0
            spacing: root.tibiaUi ? 2 : 0
            z: 5

            DmeWindowButton {
                height: parent.height
                controlType: "minimize"
                paletteCaption: root.tibiaUi
                onTriggered: root.showMinimized()
            }

            DmeWindowButton {
                id: maximizeWindowButton
                height: parent.height
                controlType: "maximize"
                paletteCaption: root.tibiaUi
                maximized: root.visibility === Window.Maximized
                nativeHovered: root.maximizeHovered
                nativePressed: root.maximizePressed
                onTriggered: root.visibility === Window.Maximized ? root.showNormal() : root.showMaximized()
            }

            DmeWindowButton {
                height: parent.height
                controlType: "close"
                paletteCaption: root.tibiaUi
                onTriggered: app.requestAppClose()
            }
        }

        MouseArea {
            id: titleDragArea
            objectName: "mainWindowDragHandle"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: root.tibiaUi ? undefined : parent.bottom
            height: root.tibiaUi ? root.fluentTitleHeight : parent.height
            anchors {
                leftMargin: 0
                rightMargin: root.tibiaUi ? 84 : 138
            }
            z: root.tibiaUi ? 1 : 0
            onPressed: root.startSystemMove()

            onDoubleClicked: root.visibility === Window.Maximized ? root.showNormal() : root.showMaximized()
        }
    }

    AppController {
        id: app
        profiles: root.applicationSession.profiles
        settings: prefs
        mapView: workspace.mapView
        appWindow: root
        startupWindow: startupScreen
        versionFolderDialog: versionFolderDialogMain
        saveDialog: saveDialog
        closeTabConfirm: closeTabConfirm
        appCloseConfirm: appCloseConfirm
    }

    Component.onCompleted: {
        Backend.workTimer.ensureLoaded();
        app.initialize();
    }

    // Optional diagnostic launch; does not overwrite the saved client paths.
    function profileOpen(mapPath, clientFolder, clientVersion) {
        var paths = Object.assign({}, app.clientPaths);
        paths[String(clientVersion)] = clientFolder;
        applicationSession.profiles.clientPaths = paths;
        // A repeat can start before the first frame dismisses the startup
        // dialog. Its loadingMap guard still belongs to the previous load.
        if (app.started)
            app.loadEverything(mapPath, String(clientVersion));
        else
            startupScreen.beginLoadMap(mapPath, String(clientVersion));
    }

    function profileReload(mapPath, clientFolder, clientVersion) {
        var index = Backend.docMgr.indexOfPath(mapPath);
        if (index >= 0)
            Backend.docMgr.closeDocument(index);
        profileOpen(mapPath, clientFolder, clientVersion);
    }

    function profilePalettePage(index) {
        prefs.paletteCollapsed = false;
        palette.profilePage(index);
    }

    Connections {
        target: Backend.workTimer
        function onReminderRequested(message) {
            app.showToast(message)
        }
    }

    Connections {
        target: workspace.mapView
        function onOperationWarning(message) { app.showToast(message); }
    }

    MainMenuBar {
        enabled: !root.clientBusy && !app.saving
        id: menuBar
        onActivityRequested: {
            if (!activityLoader.ensureLoaded()) return false;
            activityLoader.item.open();
        }
        menuLeftInset: 8
        menuVerticalOffset: (root.fluentTitleHeight / 2)
        width: implicitWidth
        appController: app
        mapView: workspace.mapView
        mapRenderer: workspace.mapRenderer
        mapShortcutsSuspended: splitView.objectsOwnKeyboard
        settings: prefs
        titleBarItem: titleBar
        startupWindow: startupScreen
        saveDialog: saveDialog
        newMapDialog: newMapDialog
        importMapDialog: importMapDialog
        exportMinimapDialog: exportMinimapDialog
        cleanupDialog: cleanupDialog
        selectionItemDialog: selItemDialog
        findItemDialog: findItemDialog
        searchResultsDialog: searchResultsDialog
        goToDialog: gotoPosDialog
        townsDialog: townsDialog
        waypointsDialog: waypointsDialog
        creatureManagerDialog: creatureManagerDialog
        weatherDialog: weatherDialog
        animationPreviewDialog: animationPreviewDialog
        numberedZonesDialog: numberedZonesDialog
        mapPropertiesDialog: mapPropsDialog
        statsDialog: statsDialog
        brushEditorDialog: brushEditorDialog
        aiMapAssistantDialog: aiMapAssistantDialog
        aiConnectionPanel: aiConnectionPanel
        luaGeneratorDialog: luaGeneratorDialog
        generationLibraryDialog: generationLibraryDialog
        tileMapGenDialog: tileMapGenDialog
        customMapGeneratorDialog: customMapGeneratorDialog
        terrainGeneratorDialog: terrainGeneratorDialog
        dungeonGeneratorDialog: dungeonGeneratorDialog
        groundClusterGeneratorDialog: groundClusterGeneratorDialog
        themeDialog: themeDialog
        borderizeConfirm: borderizeMapConfirm
        randomizeConfirm: randomizeMapConfirm
        aboutDialog: aboutDialog
    }

    AboutDialog {
        id: aboutDialog
    }

    Shortcut {
        sequence: Backend.hotkeys.activeBindings.save_as_alternative
        enabled: !splitView.objectsOwnKeyboard && Backend.otbmReader.loaded
        onActivated: saveDialog.open()
    }

    Shortcut {
        sequence: Backend.hotkeys.activeBindings.zoom_in_alternative
        enabled: !splitView.objectsOwnKeyboard && Backend.otbmReader.loaded
        onActivated: workspace.mapView.zoomSteps(1)
    }

    Shortcut {
        sequence: Backend.hotkeys.activeBindings.redo_alternative
        enabled: !splitView.objectsOwnKeyboard && (workspace.mapView.weatherEditing ? workspace.mapView.weatherDocument.canRedoGeometry : Backend.otbmReader.redoCount > 0)
        onActivated: {
            if (workspace.mapView.weatherEditing) workspace.mapView.weatherDocument.redoGeometry();
            else workspace.mapView.redo();
        }
    }

    Shortcut {
        sequence: Backend.hotkeys.activeBindings.browse_field
        enabled: !splitView.objectsOwnKeyboard && Backend.otbmReader.loaded && workspace.mapView.selectionCount === 1
        onActivated: {
            if (workspace.mapView.setContextFromSelection())
                browseFieldDialog.open();
        }
    }

    DmeConfirmDialog {
        id: borderizeMapConfirm
        title: "Borderize Map"
        message: "Recalculate auto-borders on the entire current floor?"
        onAccepted: workspace.mapView.borderizeMap()
    }
    DmeConfirmDialog {
        id: randomizeMapConfirm
        title: "Randomize Map"
        message: "Randomize ground variants on the entire current floor?"
        onAccepted: workspace.mapView.randomizeMap()
    }

    property string dockDragKind: "brush"
    property bool brushDragging: false
    property real brushDragX: 0
    property real brushDragY: 0
    function finishBrushDock(x, y) {
        const p = fluentFileBar.mapFromItem(root.contentItem, x, y);
        if (p.x >= 0 && p.x <= fluentFileBar.width && p.y >= 0 && p.y <= fluentFileBar.height)
            prefs[dockDragKind === "tools" ? "toolsDock" : "brushSizeDock"] = "topbar";
        else {
            const q = palette.mapFromItem(root.contentItem, x, y);
            if (q.x >= 0 && q.x <= palette.width && q.y >= 0 && q.y <= palette.height)
                prefs[dockDragKind === "tools" ? "toolsDock" : "brushSizeDock"] = "palette";
        }
        brushDragging = false;
    }
    Rectangle {
        x: root.brushDragX + 12; y: root.brushDragY + 12
        z: 1000; visible: root.brushDragging
        width: 104; height: 30; radius: 4
        color: "#242424"; border.color: "#4a9ec7"
        Text { anchors.centerIn: parent; text: root.dockDragKind === "tools" ? "Tools" : "Brush size"; color: "white"; font.pixelSize: 12 }
    }
    FluentFileBar {
        enabled: !root.clientBusy && !app.saving
        id: fluentFileBar
        anchors.leftMargin: root.tibiaUi ? 6 : 0
        anchors.rightMargin: root.tibiaUi ? 6 : 0
        anchors.top: titleBar.bottom
        anchors.left: parent.left
        anchors.right: parent.right
        visible: true
        height: visible ? implicitHeight : 0
        settings: prefs
        brushDragActive: root.brushDragging
        onToolsDockDragStarted: {
            root.dockDragKind = "tools";
            root.brushDragging = true;
        }
        onToolsDoorsRequested: {
            prefs.paletteCollapsed = false;
            palette.selectKind("Door Palette");
        }
        onBrushDockDragStarted: {
            root.dockDragKind = "brush";
            root.brushDragging = true;
        }
        onBrushDockDragMoved: (x,y) => { root.brushDragX = x; root.brushDragY = y; }
        onBrushDockDragFinished: (x,y) => root.finishBrushDock(x,y)
        onBrushDockDragCanceled: root.brushDragging = false
        mapView: workspace.mapView
        onNewRequested: newMapDialog.open()
        onOpenRequested: startupScreen.openMapDialog()
        onSaveRequested: app.saveMap()
        onSaveAsRequested: saveDialog.open()
        workspaceMode: splitView.mode
        splitAvailable: splitView.available
        onWorkspaceModeRequested: mode => root.setWorkspaceMode(mode)
    }

    SplitViewController {
        id: splitView
        settings: prefs
        windowWidth: root.width
        minimumPaletteWidth: root.minimumPaletteWidth
        paletteWidth: prefs.paletteCollapsed || paletteDock.side === "floating" ? 0
            : Math.max(root.minimumPaletteWidth, Math.min(root.preferredPaletteWidth, root.width * 0.5))
    }

    PaletteDockController {
        id: paletteDock
        settings: prefs
        availableWidth: root.contentItem.width - 12 - splitView.extent
        availableHeight: Math.max(0, root.contentItem.height - paletteTop - ((fluentStatusBar.height + 2 + root.editorFrameInset)))
        panelWidth: palette.width
    }
    readonly property real paletteTop: (fluentFileBar.y + fluentFileBar.height)
    property real baseMapLeft: ((!prefs.paletteCollapsed && paletteDock.side === "left" ? palette.width + 12 : 6))
    readonly property real baseMapRight: dockedMapRight + splitView.extent
    property real dockedMapRight: (!prefs.paletteCollapsed && paletteDock.side === "right" ? palette.width + 12 : 8)

    Behavior on baseMapLeft {
        enabled: !splitterArea.pressed && !floatingPaletteResize.pressed
        NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
    }
    Behavior on dockedMapRight {
        enabled: !splitterArea.pressed && !floatingPaletteResize.pressed
        NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
    }
    readonly property bool previewDocked: prefs.showIngamePreviewWindow && (prefs.ingamePreviewDockSide==="left" || prefs.ingamePreviewDockSide==="right")
        && (!splitView.splitShown || root.width - baseMapLeft - baseMapRight >= 320 + 6 + splitView.minimumMapWidth)
    /** Tool in the right side column: "search", "ai" or empty. */
    property string sidePanel: ""
    readonly property bool sidePanelVisible: sidePanel !== ""
    // On narrow windows, share the preview's side column vertically so neither
    // dock can push the map to a negative width.
    readonly property bool compactSearchDock: sidePanelVisible && previewDocked
        && root.width - baseMapLeft - baseMapRight < 220 + 320 + 240 + 12
    readonly property real searchResultsExtent: sidePanelVisible && !compactSearchDock ? searchResultsHost.width + 6 : 0
    readonly property real previewDockWidth: Math.min(Math.max(320,prefs.ingamePreviewDockWidth),Math.max(320,root.width-baseMapLeft-baseMapRight-240-(sidePanelVisible && !compactSearchDock ? 286 : 0)))
    readonly property real mapLeft: baseMapLeft+(previewDocked && prefs.ingamePreviewDockSide==="left" ? previewDockWidth+6 : 0)
    readonly property real mapRight: baseMapRight+searchResultsExtent+(previewDocked && prefs.ingamePreviewDockSide==="right" ? previewDockWidth+6 : 0)
    Item {
        id: searchResultsHost
        objectName: "searchResultsHost"
        visible: root.sidePanel === "search" && !root.objectMode
        x: root.compactSearchDock && prefs.ingamePreviewDockSide === "left"
            ? root.baseMapLeft : root.width - root.baseMapRight - width
        y: root.paletteTop
        width: root.compactSearchDock ? root.previewDockWidth : Math.min(Math.max(280, prefs.searchResultsWidth), Math.max(220,
            root.width - root.baseMapLeft - root.baseMapRight - 240 - (root.previewDocked ? root.previewDockWidth + 6 : 0)))
        height: Math.max(0, root.height - y - ((fluentStatusBar.height + 2))) * (root.compactSearchDock ? 0.5 : 1)
        z: 3
        function close() {
            root.sidePanel = "";
            workspace.mapView.forceActiveFocus();
        }
    }
    Item {
        id: aiPanelHost
        objectName: "aiPanelHost"
        anchors.fill: searchResultsHost
        visible: root.sidePanel === "ai" && !root.objectMode
        z: 3
        function close() { searchResultsHost.close(); }
    }
    Rectangle {
        x: searchResultsHost.x - width; y: searchResultsHost.y
        width: 6; height: searchResultsHost.height; z: 4
        visible: root.sidePanelVisible && !root.compactSearchDock
        color: resizeSearchResults.containsMouse ? FluentColors.c("accent") : "transparent"
        MouseArea {
            id: resizeSearchResults
            anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.SizeHorCursor
            property real startX: 0
            property real startWidth: 0
            onPressed: mouse => { startX = mapToGlobal(mouse.x, mouse.y).x; startWidth = searchResultsHost.width; }
            onPositionChanged: mouse => {
                if (pressed) prefs.searchResultsWidth = Math.round(Math.max(280, Math.min(
                    root.width - root.baseMapLeft - root.baseMapRight - 240 - (root.previewDocked ? root.previewDockWidth + 6 : 0),
                    startWidth + startX - mapToGlobal(mouse.x, mouse.y).x)));
            }
        }
    }
    Item {
        id:previewDockHost
        objectName:"previewDockHost"
        visible:root.previewDocked && !root.objectMode
        x:prefs.ingamePreviewDockSide==="left" ? root.baseMapLeft : root.width-root.baseMapRight-root.searchResultsExtent-width
        y:root.compactSearchDock ? searchResultsHost.y + searchResultsHost.height + 6 : root.paletteTop
        width:root.previewDockWidth
        height:Math.max(0,root.height-y-((fluentStatusBar.height + 2 + root.editorFrameInset)))
        z:3
    }
    Rectangle {
        x:prefs.ingamePreviewDockSide==="left" ? previewDockHost.x+previewDockHost.width : previewDockHost.x-6
        y:previewDockHost.y; width:6; height:previewDockHost.height; z:4
        visible:root.previewDocked && !root.objectMode; color:resizePreview.containsMouse ? FluentColors.c("accent") : "transparent"
        MouseArea {
            id:resizePreview; anchors.fill:parent; hoverEnabled:true; cursorShape:Qt.SizeHorCursor
            property real startX:0; property real startWidth:0
            onPressed:mouse => { startX=mapToGlobal(mouse.x,mouse.y).x; startWidth=previewDockHost.width; }
            onPositionChanged:mouse => { if (pressed) {
                const delta=(mapToGlobal(mouse.x,mouse.y).x-startX)*(prefs.ingamePreviewDockSide==="left" ? 1 : -1);
                prefs.ingamePreviewDockWidth=Math.round(Math.max(320,Math.min(root.width-root.baseMapLeft-root.baseMapRight-root.searchResultsExtent-240,startWidth+delta)));
            } }
        }
    }
    Rectangle {
        visible: paletteDock.dragging && paletteDock.target !== ""
        x: paletteDock.target === "right" ? root.contentItem.width - splitView.extent - paletteDock.panelWidth - 6 : 6
        y: root.paletteTop
        width: paletteDock.panelWidth; height: paletteDock.availableHeight
        color: FluentColors.c("accent"); opacity: 0.2; z: 40
    }

    PalettePanel {
        id: palette
        floating: paletteDock.side === "floating"
        brushDockSettings: prefs
        onToolsDockDragStarted: {
            root.dockDragKind = "tools";
            root.brushDragging = true;
        }
        onBrushDockDragStarted: {
            root.dockDragKind = "brush";
            root.brushDragging = true;
        }
        onBrushDockDragMoved: (x,y) => { root.brushDragX = x; root.brushDragY = y; }
        onBrushDockDragFinished: (x,y) => root.finishBrushDock(x,y)
        onBrushDockDragCanceled: root.brushDragging = false
        x: (6 + paletteDock.x)
        y: root.paletteTop + (paletteDock.y)
        height: paletteDock.panelHeight
        z: paletteDock.side === "floating" ? 50 : 2
        positionLocked: prefs.palettePositionLocked
        onLockRequested: prefs.palettePositionLocked = !prefs.palettePositionLocked
        onDragStarted: (sx, sy) => paletteDock.begin(sx - 6, sy - root.paletteTop)
        onDragMoved: (sx, sy) => paletteDock.move(sx - 6, sy - root.paletteTop)
        onDragFinished: paletteDock.finish()
        onDragCanceled: paletteDock.cancel()
        width: {
            return Math.max(root.minimumPaletteWidth,
                            Math.min(root.preferredPaletteWidth, root.maximumPaletteWidth));
        }
        opacity: prefs.paletteCollapsed ? 0 : 1
        visible: !root.objectMode && (!prefs.paletteCollapsed || (opacity > 0))
        enabled: !prefs.paletteCollapsed && !root.clientBusy
        Behavior on opacity {
            enabled: true
            NumberAnimation { duration: 140; easing.type: Easing.OutCubic }
        }
        transform: Translate {
            y: prefs.paletteCollapsed ? -8 : 0
            Behavior on y {
                enabled: true
                NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
            }
        }
        readonly property bool animateDock: !paletteDock.dragging && !paletteDock.pending
            && !splitterArea.pressed && !floatingPaletteResize.pressed && !splitHandleArea.pressed
        Behavior on x { enabled: palette.animateDock; NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
        Behavior on y { enabled: palette.animateDock; NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
        Behavior on height { enabled: palette.animateDock; NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
        app: app
        mapCtrl: workspace.mapView
        onCollapseRequested: prefs.paletteCollapsed = true
        onRevealRequested: prefs.paletteCollapsed = false

        MouseArea {
            id: floatingPaletteResize
            visible: paletteDock.side === "floating" && !prefs.palettePositionLocked
            anchors.right: parent.right; anchors.bottom: parent.bottom
            width: 16; height: 16; cursorShape: Qt.SizeFDiagCursor
            property point startPointer
            property real startWidth
            property real startHeight
            onPressed: mouse => {
                startPointer = mapToItem(root.contentItem, mouse.x, mouse.y);
                startWidth = palette.width; startHeight = palette.height;
            }
            onPositionChanged: mouse => {
                if (!pressed) return;
                const p = mapToItem(root.contentItem, mouse.x, mouse.y);
                const nextWidth = Math.max(root.minimumPaletteWidth, Math.min(root.maximumPaletteWidth, startWidth + p.x - startPointer.x));
                if (root.tibiaUi) prefs.tibiaPaletteWidth = nextWidth;
                else prefs.fluentPaletteWidth = nextWidth;
                prefs.paletteFloatingHeight = Math.max(320, Math.min(paletteDock.availableHeight - paletteDock.y, startHeight + p.y - startPointer.y));
            }
        }
    }

    Item {
        id: paletteSplitter
        anchors.top: palette.top
        anchors.bottom: palette.bottom
        x: paletteDock.side === "right" ? palette.x - width : palette.x + palette.width
        width: 6
        z: 10
        visible: !root.objectMode && !prefs.paletteCollapsed && (paletteDock.side !== "floating")

        Rectangle {
            anchors.centerIn: parent
            width: 1
            height: parent.height
            color: splitterArea.containsMouse || splitterArea.pressed
                   ? ((("#4a90e2")))
                   : "transparent"
        }

        MouseArea {
            id: splitterArea
            enabled: !prefs.palettePositionLocked
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.SizeHorCursor
            property real startX: 0
            property int startWidth: 0

            onPressed: mouse => {
                startX = mapToItem(root.contentItem, mouse.x, 0).x;
                startWidth = palette.width;
            }
            onPositionChanged: mouse => {
                if (pressed) {
                    const value = Math.max(root.minimumPaletteWidth, Math.min(root.maximumPaletteWidth,
                        startWidth + (paletteDock.side === "right" ? -1 : 1) * (mapToItem(root.contentItem, mouse.x, 0).x - startX)));
                    if (root.tibiaUi) prefs.tibiaPaletteWidth = value;
                    else prefs.fluentPaletteWidth = value;
                }
            }
        }
    }






    ProceduralBrushBar {
        id: proceduralTopBar
        anchors.top: fluentFileBar.bottom
        anchors.left: parent.left
        anchors.leftMargin: root.mapLeft
        anchors.right: parent.right
        anchors.rightMargin: root.mapRight
        session: generationLibraryLoader.active ? generationLibraryLoader.item : null
        mapView: workspace.mapView
        visible: !root.objectMode && app.started && Backend.otbmReader.loaded && (!root.tibiaUi || sessionActive)
        height: visible ? implicitHeight : 0
        onActivationRequested: generationLibraryDialog.open()
    }

    Loader {
        id: tabBar
        anchors.top: proceduralTopBar.bottom
        anchors.topMargin: 0
        anchors.left: parent.left
        anchors.leftMargin: root.mapLeft
        anchors.right: parent.right
        anchors.rightMargin: root.mapRight
        z: root.tibiaUi ? 1 : 0
        height: app.started ? (root.tibiaUi ? 28 : 36) : 0
        visible: app.started

        sourceComponent: classicTabsComponent
        opacity: root.objectMode ? 0 : 1
        enabled: !root.objectMode
    }

    Component {
        id: classicTabsComponent
        DocumentTabs {
            app: app
            onNewRequested: newMapDialog.open()
        }
    }


    DmeConfirmDialog {
        id: closeTabConfirm
        property int tabIndex: -1
        onAccepted: app.doCloseTab(tabIndex)
    }

    DmeDialog {
        id: appCloseConfirm
        title: "Unsaved maps"
        property string message: ""
        width: 460

        contentItem: Column {
            spacing: 12
            Text {
                width: appCloseConfirm.width - 24
                text: appCloseConfirm.message
                color: (((("#c0c0c0"))))
                font.pixelSize: 12
                wrapMode: Text.WordWrap
            }
            Row {
                spacing: 6
                anchors.horizontalCenter: parent.horizontalCenter
                DmeButton {
                    text: "Save all"
                    width: 130
                    variant: "primary"
                    onClicked: {
                        appCloseConfirm.close();
                        app.beginSaveAllAndClose();
                    }
                }
                DmeButton {
                    text: "Discard all"
                    width: 110
                    variant: "danger"
                    onClicked: {
                        appCloseConfirm.close();
                        app.finishAppClose();
                    }
                }
                DmeButton {
                    text: "Cancel"
                    width: 90
                    onClicked: appCloseConfirm.close()
                }
            }
        }
    }

    WorkTimerPopupHost { id: sharedWorkTimerPopup; activityHost: activityLoader }

    MapWorkspace {
        enabled: !root.clientBusy && !app.saving
        workTimerPopupHost: sharedWorkTimerPopup
        id: workspace
        onAiSpriteRequested: clientId => root.openAiSpriteFor(clientId)
        onObjectEditRequested: clientId => root.editObject(clientId)
        proceduralBrushSession: generationLibraryLoader.active ? generationLibraryLoader.item : null
        previewDockHost:previewDockHost
        anchors.top: tabBar.bottom
        anchors.topMargin: root.tibiaUi ? -2 : 0
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        anchors.leftMargin: root.mapLeft
        anchors.right: parent.right
        anchors.rightMargin: root.mapRight
        anchors.bottomMargin: (fluentStatusBar.height + 2 + root.editorFrameInset)
        visible: app.started && !root.objectMode
        app: app
        settings: prefs
        propertiesDialog: propsDialog
        browseFieldDialog: browseFieldDialog
        selectionItemDialog: selItemDialog
        paletteNavigator: palette
    }

    Loader {
        id: objectWorkspaceLoader
        objectName: "objectWorkspaceLoader"
        active: false
        visible: splitView.objectsShown
        anchors.top: fluentFileBar.bottom
        anchors.topMargin: 4
        anchors.left: parent.left
        anchors.leftMargin: splitView.splitShown ? root.width - splitView.objectsWidth - 6 : 6 + root.editorFrameInset
        anchors.right: parent.right
        anchors.rightMargin: 6 + root.editorFrameInset
        anchors.bottom: parent.bottom
        anchors.bottomMargin: fluentStatusBar.height + 2 + root.editorFrameInset
        sourceComponent: ObjectWorkspace {
            shortcutsEnabled: splitView.objectsOwnKeyboard
        }
        onActiveFocusChanged: if (activeFocus) splitView.objectsActive = true
    }
    Connections {
        target: workspace.mapView
        function onActiveFocusChanged() {
            if (workspace.mapView.activeFocus) splitView.objectsActive = false;
        }
    }
    /** Watches presses anywhere in the window without consuming them, so using either half gives it the keyboard. */
    Item {
        anchors.fill: parent
        z: 1000
        PointHandler {
            enabled: splitView.splitShown
            acceptedButtons: Qt.AllButtons
            onActiveChanged: if (active)
                root.activateObjects(objectWorkspaceLoader.contains(objectWorkspaceLoader.mapFromItem(null, point.scenePressPosition)))
        }
    }
    Rectangle {
        objectName: "activeEditorMarker"
        visible: splitView.splitShown
        x: splitView.objectsActive ? objectWorkspaceLoader.x : root.mapLeft
        y: root.paletteTop
        width: splitView.objectsActive ? objectWorkspaceLoader.width : root.width - root.mapLeft - root.mapRight
        height: 2
        z: 4
        color: FluentColors.c("accent")
    }
    Item {
        id: splitHandle
        objectName: "splitViewHandle"
        visible: splitView.splitShown
        x: objectWorkspaceLoader.x - width
        y: objectWorkspaceLoader.y
        width: splitView.handleWidth
        height: objectWorkspaceLoader.height
        z: 10
        Rectangle {
            anchors.centerIn: parent
            width: 2
            height: 28
            radius: 1
            color: splitHandleArea.containsMouse || splitHandleArea.pressed ? FluentColors.c("accent") : FluentColors.c("border")
        }
        MouseArea {
            id: splitHandleArea
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.SizeHorCursor
            property real startX: 0
            property real startWidth: 0
            onPressed: mouse => {
                startX = mapToItem(root.contentItem, mouse.x, 0).x;
                startWidth = splitView.objectsWidth;
            }
            onPositionChanged: mouse => {
                if (pressed)
                    splitView.resizeObjects(startWidth + startX - mapToItem(root.contentItem, mouse.x, 0).x);
            }
            onDoubleClicked: splitView.resetWidth()
        }
    }
    Connections {
        target: objectWorkspaceLoader.item
        function onClientCompiled(success) { root.reloadCompiledClient(success) }
    }
    /** Reloads the active profile after the object editor wrote its files, so maps use the new objects. */
    function reloadCompiledClient(compiled) {
        const workspace = objectWorkspaceLoader.item
        const profiles = root.applicationSession ? root.applicationSession.profiles : null
        if (!workspace || !profiles || !profiles.activeConfiguration || !profiles.activeConfiguration.id) return
        workspace.reloadStatus = "Reloading client for maps…"
        profiles.prepareConfiguration(profiles.activeConfiguration, function(success, error) {
            workspace.reloadStatus = !success ? "Reload failed: " + error
                : compiled ? "Client compiled and reloaded" : "Client reloaded without changes"
        })
    }

    DmeStatusBar {
        workTimerPopupHost: sharedWorkTimerPopup
        id: fluentStatusBar
        anchors.leftMargin: root.editorFrameInset
        anchors.rightMargin: root.editorFrameInset
        anchors.bottomMargin: root.editorFrameInset
        visible: app.started
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        height: implicitHeight
        mapView: workspace.mapView
        loaded: Backend.otbmReader.loaded
        showFps: prefs.showFps
        showWorkTimer: prefs.showWorkTimer
        fps: workspace.mapRenderer.fps
    }


    SaveProgressDialog {
        visible: app.saving
        fileName: app.savingFileName
    }

    FolderDialog {
        id: versionFolderDialogMain
        title: "Select client folder for " + app.profileLabel(app.pendingKey) + " (Tibia.dat / Tibia.spr / items.otb)"
        onAccepted: app.onVersionFolderPicked(selectedFolder)
    }

    FileDialog {
        id: saveDialog
        title: "Save map as .otbm"
        fileMode: FileDialog.SaveFile
        nameFilters: ["OTBM maps (*.otbm)", "All files (*)"]
        defaultSuffix: "otbm"
        onAccepted: app.handleSaveAsAccepted(selectedFile)
        onRejected: app.handleSaveAsRejected()
    }

    QtObject {
        id: propsDialog
        property var contextOverride: null

        function open() {
            contextOverride = null;
            if (!propsDialogLoader.ensureLoaded()) return false;
            propsDialogLoader.item["open"]();
        }
        function openWithContext(itemContext) {
            contextOverride = itemContext;
            if (!propsDialogLoader.ensureLoaded()) return false;
            propsDialogLoader.item["open"]();
        }
    }
    LazyToolHost {
        id: propsDialogLoader
        toolSource: Qt.resolvedUrl("tools/ItemPropertiesDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }

    QtObject {
        id: browseFieldDialog
        function open() {
            if (!browseFieldLoader.ensureLoaded()) return false;
            const context = workspace.mapView.contextInfo();
            browseFieldLoader.item["targetX"] = context.x;
            browseFieldLoader.item["targetY"] = context.y;
            browseFieldLoader.item["targetZ"] = context.z;
            browseFieldLoader.item["refresh"]();
            browseFieldLoader.item["open"]();
        }
    }
    LazyToolHost {
        id: browseFieldLoader
        toolSource: Qt.resolvedUrl("tools/BrowseFieldDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }

    QtObject {
        id: containerDialog
        function open(path, title) {
            if (!containerLoader.ensureLoaded()) return false;
            containerLoader.item["openContainer"](path, title);
        }
    }
    LazyToolHost {
        id: containerLoader
        toolSource: Qt.resolvedUrl("tools/ContainerDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }

    QtObject {
        id: brushEditorDialog
        function open() {
            if (!brushEditorLoader.ensureLoaded()) return false;
            brushEditorLoader.item["open"]();
        }
    }

    QtObject {
        id: aiMapAssistantDialog
        function open() {
            if (!aiMapAssistantLoader.ensureLoaded()) return false;
            aiMapAssistantLoader.item["open"]();
        }
    }
    QtObject {
        id: aiConnectionPanel
        function open() {
            if (!aiPanelLoader.ensureLoaded()) return false;
            root.sidePanel = "ai";
            aiPanelLoader.item["forceActiveFocus"]();
            if (!Backend.aiConnection.enabled) aiConnectDialog.open();
        }
    }
    LazyToolHost {
        id: aiPanelLoader
        toolSource: Qt.resolvedUrl("tools/AiConnectionPanelTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }
    QtObject {
        id: aiConnectDialog
        function open() {
            if (!aiConnectLoader.ensureLoaded()) return false;
            aiConnectLoader.item["open"]();
        }
    }
    LazyToolHost {
        id: aiConnectLoader
        toolSource: Qt.resolvedUrl("tools/AiConnectDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }
    QtObject {
        id: luaGeneratorDialog
        function open() {
            if (!luaGeneratorLoader.ensureLoaded()) return false;
            luaGeneratorLoader.item.open();
        }
    }
    QtObject {
        id: generationLibraryDialog
        function open() {
            if (!generationLibraryLoader.ensureLoaded()) return false;
            generationLibraryLoader.item.startOnMap();
        }
    }
    LazyToolHost {
        id: generationLibraryLoader
        toolSource: Qt.resolvedUrl("tools/GenerationLibraryDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }
    QtObject {
        id: tileMapGenDialog
        function open() {
            if (!tileMapGenLoader.ensureLoaded()) return false;
            tileMapGenLoader.item.open();
        }
    }
    LazyToolHost {
        id: tileMapGenLoader
        toolSource: Qt.resolvedUrl("tools/TileMapGenDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }
    QtObject {
        id: customMapGeneratorDialog
        function open() {
            if (!customMapGeneratorLoader.ensureLoaded()) return false;
            customMapGeneratorLoader.item.open();
        }
    }
    LazyToolHost {
        id: customMapGeneratorLoader
        toolSource: Qt.resolvedUrl("tools/CustomMapGeneratorDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }
    LazyToolHost {
        id: luaGeneratorLoader
        toolSource: Qt.resolvedUrl("tools/LuaGeneratorDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }
    LazyToolHost {
        id: aiMapAssistantLoader
        toolSource: Qt.resolvedUrl("tools/AiMapAssistantDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }
    QtObject {
        id: terrainGeneratorDialog
        function open() {
            if (!terrainGeneratorLoader.ensureLoaded()) return false;
            terrainGeneratorLoader.item["open"]();
        }
    }
    LazyToolHost {
        id: terrainGeneratorLoader
        toolSource: Qt.resolvedUrl("tools/TerrainGeneratorDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }
    QtObject {
        id: dungeonGeneratorDialog
        function open() {
            if (!dungeonGeneratorLoader.ensureLoaded()) return false;
            dungeonGeneratorLoader.item["open"]();
        }
    }
    QtObject {
        id: groundClusterGeneratorDialog
        function open() {
            if (!groundClusterGeneratorLoader.ensureLoaded()) return false;
            groundClusterGeneratorLoader.item["open"]();
        }
    }
    LazyToolHost {
        id: groundClusterGeneratorLoader
        toolSource: Qt.resolvedUrl("tools/GroundClusterGeneratorDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }
    LazyToolHost {
        id: dungeonGeneratorLoader
        toolSource: Qt.resolvedUrl("tools/DungeonGeneratorDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }
    LazyToolHost {
        id: brushEditorLoader
        toolSource: Qt.resolvedUrl("tools/BrushEditorDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }

    QtObject {
        id: gotoPosDialog
        function open() {
            if (!gotoPosLoader.ensureLoaded()) return false;
            gotoPosLoader.item["open"]();
        }
    }
    LazyToolHost {
        id: gotoPosLoader
        toolSource: Qt.resolvedUrl("tools/GoToPositionDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }

    QtObject {
        id: statsDialog
        function open() {
            if (!statsLoader.ensureLoaded()) return false;
            statsLoader.item["open"]();
        }
    }
    LazyToolHost {
        id: statsLoader
        toolSource: Qt.resolvedUrl("tools/MapAnalyzerDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }

    QtObject {
        id: weatherDialog
        function openRegions() { workspace.weatherRegions.openPanel("region"); }
        function open() {
            workspace.weatherRegions.openPanel("test");
        }
    }
    LazyToolHost {
        id: weatherLoader
        toolSource: Qt.resolvedUrl("tools/WeatherDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }

    QtObject {
        id: numberedZonesDialog
        function open() {
            if (!numberedZonesLoader.ensureLoaded()) return false;
            numberedZonesLoader.item.open();
        }
    }
    LazyToolHost {
        id: numberedZonesLoader
        toolSource: Qt.resolvedUrl("tools/NumberedZonesDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }

    QtObject {
        id: mapPropsDialog
        function open() {
            if (!mapPropsLoader.ensureLoaded()) return false;
            mapPropsLoader.item["open"]();
        }
    }
    LazyToolHost {
        id: mapPropsLoader
        toolSource: Qt.resolvedUrl("tools/MapPropertiesDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }

    QtObject {
        id: selItemDialog
        property string mode: "find"
        property string scope: "map"
        function open() {
            if (!selectionItemLoader.ensureLoaded()) return false;
            selectionItemLoader.item["mode"] = mode;
            selectionItemLoader.item["scope"] = scope;
            selectionItemLoader.item["open"]();
        }
    }
    LazyToolHost {
        id: selectionItemLoader
        toolSource: Qt.resolvedUrl("tools/SelectionItemDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }

    QtObject {
        id: animationPreviewDialog
        function open() {
            if (!animationPreviewLoader.ensureLoaded()) return;
            animationPreviewLoader.item["category"] = 2;
            animationPreviewLoader.item["open"]();
        }
    }
    LazyToolHost {
        id: animationPreviewLoader
        toolSource: Qt.resolvedUrl("dialogs/AnimationPreviewDialog.qml")
        onLoadFailed: message => app.showToast(message)
    }

    QtObject {
        id: findItemDialog
        function open(windowTitle) {
            if (!findItemLoader.ensureLoaded()) return false;
            findItemLoader.item.title = windowTitle || "Search for Item";
            findItemLoader.item["open"]();
        }
    }
    LazyToolHost {
        id: findItemLoader
        toolSource: Qt.resolvedUrl("tools/FindItemDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }

    QtObject {
        id: searchResultsDialog

        function openSearch(type, selectedOnly) {
            if (!searchResultsLoader.ensureLoaded()) return false;
            root.sidePanel = "search";
            searchResultsLoader.item["openSearch"](type, selectedOnly);
        }
    }
    LazyToolHost {
        id: searchResultsLoader
        toolSource: Qt.resolvedUrl("tools/SearchResultsPanelTool.qml")
        initialProperties: ({environment: Object.assign(toolEnvironment(), {searchResultsHost: searchResultsHost})})
        onLoadFailed: message => app.showToast(message)
    }

    QtObject {
        id: themeDialog
        function open() {
            if (!themeLoader.ensureLoaded()) return false;
            themeLoader.item["open"]();
        }
    }
    LazyToolHost {
        id: themeLoader
        toolSource: Qt.resolvedUrl("tools/PreferencesDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }

    LazyToolHost {
        id: colorizeLoader
        toolSource: Qt.resolvedUrl("tools/UiColorizeDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }
    ColorHighlight { targetItem: titleBar; colorKeys: ["titleBar", "background", "text", "buttonText"] }
    ColorHighlight { targetItem: fluentStatusBar; colorKeys: ["cell", "separator", "muted", "placeholder", "accent"] }

    QtObject {
        id: newMapDialog
        function open() {
            if (!newMapLoader.ensureLoaded()) return false;
            newMapLoader.item["open"]();
        }
    }
    LazyToolHost {
        id: newMapLoader
        toolSource: Qt.resolvedUrl("tools/NewMapDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }

    QtObject {
        id: importMapDialog
        function open() {
            if (!importMapLoader.ensureLoaded()) return false;
            importMapLoader.item["open"]();
        }
    }
    LazyToolHost {
        id: importMapLoader
        toolSource: Qt.resolvedUrl("tools/ImportMapDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }

    QtObject {
        id: exportMinimapDialog
        function open() {
            if (!exportMinimapLoader.ensureLoaded()) return false;
            exportMinimapLoader.item["open"]();
        }
    }
    LazyToolHost {
        id: exportMinimapLoader
        toolSource: Qt.resolvedUrl("tools/ExportMinimapDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }

    QtObject {
        id: cleanupDialog
        function open() {
            if (!cleanupLoader.ensureLoaded()) return false;
            cleanupLoader.item["open"]();
        }
    }
    LazyToolHost {
        id: cleanupLoader
        toolSource: Qt.resolvedUrl("tools/CleanupDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }

    QtObject {
        id: townsDialog
        function open() {
            if (!townsLoader.ensureLoaded()) return false;
            townsLoader.item["open"]();
        }
    }
    LazyToolHost {
        id: townsLoader
        toolSource: Qt.resolvedUrl("tools/TownsDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }

    QtObject {
        id: waypointsDialog
        function open() {
            if (!waypointsLoader.ensureLoaded()) return false;
            waypointsLoader.item["open"]();
        }
    }
    LazyToolHost {
        id: waypointsLoader
        toolSource: Qt.resolvedUrl("tools/WaypointsDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }

    QtObject {
        id: creatureManagerDialog
        function open() {
            if (!creatureManagerLoader.ensureLoaded()) return false;
            creatureManagerLoader.item["open"]();
        }
    }
    LazyToolHost {
        id: creatureManagerLoader
        toolSource: Qt.resolvedUrl("tools/CreatureManagerDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }

    readonly property var startupScreen: applicationSession.startupWindow

    LazyToolHost {
        id: activityLoader
        toolSource: Qt.resolvedUrl("tools/ActivityDialogTool.qml")
        initialProperties: ({environment: toolEnvironment()})
        onLoadFailed: message => app.showToast(message)
    }

    WindowResizeHandles {
        targetWindow: root
    }
}
