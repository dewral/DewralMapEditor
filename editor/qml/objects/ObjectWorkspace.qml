import "../themes/fluent/Colors.js" as Colors
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import Tibia 1.0
import "../style"

/**
 * Object editing mode of the main window, laid out like the map editor: the
 * object browser and tools on the left, the preview in the centre and the
 * properties on the right. The sprite library opens on demand.
 *
 * The editor works on its own copy of the loaded profile's DAT/SPR and
 * items.otb/items.xml. Compiling writes them back and emits clientCompiled so
 * the window reloads the profile for maps and the renderer.
 *
 * The ported OTEditor panels expect an "owner" holding shared view state;
 * this item fills that role.
 */
Control {
    id: root
    objectName: "objectWorkspace"

    readonly property var backend: Backend.objectEditor
    property string openError: ""
    /** False while the map owns the keyboard in split mode. */
    property bool shortcutsEnabled: true
    /** Too narrow for three columns: the preview is stacked above the properties and the sprite library replaces the object list. */
    readonly property bool compact: width < 1028
    /** Emitted after a compile attempt; the map side reloads the profile, which also reopens the released SPR. */
    signal clientCompiled(bool success)
    /** Set by the window while the map side reloads the compiled client. */
    property string reloadStatus: ""
    readonly property bool compileAvailable: backend.loaded && !backend.compiling && !Backend.clientLoader.busy && (backend.dirty || inspector.pendingObjectCount > 0)
    /** Keys ("category:clientId") of objects with unapplied edits, for marking them in the browser. */
    readonly property var pendingObjects: inspector.pendingObjectKeys
    /** Applies the pending edits, writes the client files and asks for a reload. Server attributes follow the edited client properties only; the rest of items.otb is left as it is. */
    function compileClient() {
        if (!compileAvailable || !inspector.applyPending())
            return false;
        Backend.clientLoader.releaseSpriteFile();
        const success = backend.compile();
        clientCompiled(success);
        return success;
    }

    property var d: backend.details
    property int frame: 0
    property int pattern: 0
    property real previewZoom: 1
    readonly property int spriteSize: Number(String(backend.info.spriteDimension || "32x32").split("x")[0]) || 32
    property int selectedSprite: 0
    property bool showObjectsPanel: true
    property bool showSpritesPanel: false
    property int browserMode: 1
    property string objectSearchQuery: ""
    property bool hideEmptyObjects: false
    property int spriteMode: 0
    property string spriteImportMode: "replace"
    readonly property bool editable: backend.loaded && backend.category === 0 && backend.selected >= 0
    readonly property bool objectEditable: backend.loaded && backend.selected >= 0
    readonly property string currentImage: {
        const revision = backend.revision;
        if (backend.category === 1)
            return backend.preview(backend.selected, frame, inspector.outfitPattern, inspector.outfitGroup, inspector.outfitLayer);
        return backend.preview(backend.selected, frame, pattern, 0, -1);
    }

    /** Loads the active client profile unless it is already open. */
    /** Opens the active map client, or keeps the open project when it already is that client. */
    function ensureOpen() {
        openError = Backend.openObjectEditor();
        return openError.length === 0;
    }
    /** Selects the item with this client id, showing it even when the browser filter hid it. */
    function showItem(clientId) {
        if (!ensureOpen())
            return false;
        backend.category = 0;
        backend.jump(clientId);
        if (backend.visibleIndex() < 0) {
            objectSearchQuery = "";
            hideEmptyObjects = false;
            refreshFilter();
        }
        return true;
    }
    /** Selects the item with this client id and opens AI Sprite Studio for it. */
    function openAiSpriteFor(clientId) {
        if (!showItem(clientId))
            return false;
        aiSpriteDialog.open();
        return true;
    }
    function openObjectExport() {
        exportDialog.open();
    }
    function refreshFilter() {
        backend.filter(objectSearchQuery, hideEmptyObjects);
    }

    padding: 6
    font.family: Colors.family()
    font.pixelSize: Colors.size(12)
    palette {
        window: Colors.c("surface")
        windowText: Colors.c("text")
        base: Colors.c("field")
        placeholderText: Colors.c("placeholder")
        alternateBase: Colors.c("button")
        text: Colors.c("text")
        button: Colors.c("button")
        buttonText: Colors.c("buttonText")
        highlight: Colors.c("accent")
        highlightedText: Colors.c("heading")
        mid: Colors.c("border")
        dark: Colors.c("background")
        light: Colors.c("hover")
    }
    background: Rectangle {
        color: Colors.c("background")
    }

    Connections {
        target: root.backend
        function onChanged() {
            objectsPanel.revealSelection();
            if (root.frame >= (root.d.frames || 1))
                root.frame = 0;
            if (root.pattern >= ((root.d.patternX || 1) * (root.d.patternY || 1) * (root.d.patternZ || 1)))
                root.pattern = 0;
        }
    }
    Shortcut {
        sequences: [StandardKey.Undo]
        enabled: root.visible && root.shortcutsEnabled && root.backend.canUndo
        onActivated: root.backend.undo()
    }
    Shortcut {
        sequences: [StandardKey.Redo]
        enabled: root.visible && root.shortcutsEnabled && root.backend.canRedo
        onActivated: root.backend.redo()
    }
    Shortcut {
        sequence: "Ctrl+D"
        enabled: root.visible && root.shortcutsEnabled && root.editable
        onActivated: root.backend.create(true)
    }
    Shortcut {
        sequence: "Ctrl+S"
        enabled: root.visible && root.shortcutsEnabled && root.compileAvailable
        onActivated: root.compileClient()
    }
    Shortcut {
        sequence: "Ctrl+F"
        enabled: root.visible && root.shortcutsEnabled && root.backend.loaded
        onActivated: objectsPanel.focusSearch()
    }

    contentItem: SplitView {
        orientation: Qt.Horizontal
        handle: Rectangle {
            implicitWidth: 6
            color: "transparent"
            Rectangle {
                anchors.centerIn: parent
                width: 2
                height: 28
                radius: 1
                color: SplitHandle.hovered ? Colors.c("accent") : Colors.c("border")
            }
        }
        ColumnLayout {
            visible: !(root.compact && root.showSpritesPanel)
            SplitView.preferredWidth: 340
            SplitView.minimumWidth: 270
            spacing: 6
            ObjectsBrowserPanel {
                id: objectsPanel
                Layout.fillWidth: true
                Layout.fillHeight: true
                backend: root.backend
                owner: root
                onContextMenuRequested: (x, y) => objectMenu.popup(x, y)
                onAttributesRequested: inspector.showProperties()
                onAssignRequested: assignDialog.open()
                onRemoveRequested: removeConfirm.open()
            }
            Panel {
                objectName: "objectToolsPanel"
                title: "Object tools"
                Layout.fillWidth: true
                Layout.preferredHeight: toolsLayout.implicitHeight + 46
                ColumnLayout {
                    id: toolsLayout
                    anchors.left: parent.left
                    anchors.right: parent.right
                    spacing: 6
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        DmeButton {
                            text: "New"
                            Layout.fillWidth: true
                            enabled: root.backend.loaded
                            onClicked: root.backend.create(false)
                        }
                        DmeButton {
                            text: "Duplicate"
                            Layout.fillWidth: true
                            enabled: root.objectEditable
                            onClicked: root.backend.create(true)
                        }
                        DmeButton {
                            text: "Remove"
                            Layout.fillWidth: true
                            enabled: root.objectEditable
                            onClicked: removeConfirm.open()
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 4
                        DmeButton {
                            text: "Undo"
                            Layout.fillWidth: true
                            enabled: root.backend.canUndo
                            onClicked: root.backend.undo()
                        }
                        DmeButton {
                            text: "Redo"
                            Layout.fillWidth: true
                            enabled: root.backend.canRedo
                            onClicked: root.backend.redo()
                        }
                        DmeButton {
                            text: "Import OBD…"
                            Layout.fillWidth: true
                            enabled: root.objectEditable && root.backend.info.spriteDimension === "32x32"
                            onClicked: obdImportDialog.open()
                        }
                        DmeButton {
                            text: "Export…"
                            Layout.fillWidth: true
                            enabled: root.backend.selected >= 0
                            onClicked: root.openObjectExport()
                        }
                    }
                    DmeButton {
                        objectName: "objectAiSprite"
                        text: "✦ Generate sprite with AI…"
                        variant: "ai"
                        Layout.fillWidth: true
                        enabled: root.objectEditable
                        onClicked: aiSpriteDialog.open()
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Text {
                            Layout.fillWidth: true
                            text: {
                                if (root.openError.length)
                                    return root.openError;
                                if (inspector.pendingObjectCount === 1)
                                    return "Unapplied changes in 1 object";
                                if (inspector.pendingObjectCount > 1)
                                    return "Unapplied changes in " + inspector.pendingObjectCount + " objects";
                                if (root.backend.dirty)
                                    return "Unsaved object changes";
                                return root.reloadStatus.length ? root.reloadStatus : "Client files unchanged";
                            }
                            color: root.openError.length ? "#e06c6c" : (root.backend.dirty || inspector.pendingObjectCount > 0) ? "#f0c070" : Colors.c("muted")
                            font.family: Colors.family()
                            font.pixelSize: Colors.size(12)
                            font.bold: root.backend.dirty || inspector.pendingObjectCount > 0
                            elide: Text.ElideRight
                        }
                        DmeButton {
                            objectName: "objectCompile"
                            text: "Compile client"
                            variant: Colors.isTibia() ? "default" : "primary"
                            enabled: root.compileAvailable
                            onClicked: root.compileClient()
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        visible: root.openError.length === 0
                        text: root.backend.status
                        color: Colors.c("muted")
                        wrapMode: Text.WordWrap
                        maximumLineCount: 3
                        elide: Text.ElideRight
                        font.family: Colors.family()
                        font.pixelSize: Colors.size(11)
                    }
                }
            }
        }
        ItemInspector {
            id: inspector
            owner: root
            SplitView.fillWidth: true
            stacked: root.compact
            SplitView.minimumWidth: root.compact ? 340 : 740
            onPreviewFrameChanged: root.frame = previewFrame
        }
        SpritesBrowserPanel {
            backend: root.backend
            owner: root
            onContextMenuRequested: (x, y) => spriteMenu.popup(x, y)
            onAssignRequested: assignDialog.open()
            onImportRequested: mode => {
                root.spriteImportMode = mode;
                spriteImportDialog.open();
            }
            onRemoveRequested: removeSpriteConfirm.open()
        }
    }

    DmeMenu {
        id: objectMenu
        objectName: "objectContextMenu"
        parent: root
        width: 200
        DmeMenuItem {
            text: "Edit properties"
            enabled: root.editable
            onTriggered: inspector.showProperties()
        }
        DmeMenuItem {
            text: "Duplicate"
            enabled: root.objectEditable
            onTriggered: root.backend.create(true)
        }
        DmeMenuItem {
            text: "Import OBD…"
            enabled: root.objectEditable && root.backend.info.spriteDimension === "32x32"
            onTriggered: obdImportDialog.open()
        }
        DmeMenuItem {
            text: "Export…"
            enabled: root.backend.selected >= 0
            onTriggered: root.openObjectExport()
        }
        DmeMenuItem {
            text: "Generate sprite with AI…"
            enabled: root.objectEditable
            onTriggered: aiSpriteDialog.open()
        }
        MenuSeparator {}
        DmeMenuItem {
            text: "Copy object"
            enabled: root.editable
            onTriggered: root.backend.copyObjectPart("object")
        }
        DmeMenuItem {
            text: "Paste object"
            enabled: root.editable && !!root.backend.objectClipboard.object
            onTriggered: root.backend.pasteObjectPart("object")
        }
        DmeMenuItem {
            text: "Copy properties"
            enabled: root.editable
            onTriggered: root.backend.copyObjectPart("properties")
        }
        DmeMenuItem {
            text: "Paste properties"
            enabled: root.editable && !!root.backend.objectClipboard.properties
            onTriggered: root.backend.pasteObjectPart("properties")
        }
        DmeMenuItem {
            text: "Copy server attributes"
            enabled: root.backend.serverId >= 0
            onTriggered: root.backend.copyServerAttributes()
        }
        DmeMenuItem {
            text: "Paste server attributes"
            enabled: root.backend.serverId >= 0 && root.backend.hasCopiedServerAttributes
            onTriggered: root.backend.pasteServerAttributes()
        }
        MenuSeparator {}
        DmeMenuItem {
            text: "Copy client ID: " + (root.d.itemId ?? "-")
            enabled: root.backend.selected >= 0
            onTriggered: root.backend.copyId()
        }
        DmeMenuItem {
            text: "Copy server ID: " + (root.backend.serverId >= 0 ? root.backend.serverId : "-")
            enabled: root.backend.serverId >= 0
            onTriggered: root.backend.copyId(true)
        }
        MenuSeparator {}
        DmeMenuItem {
            text: "Remove object"
            enabled: root.objectEditable
            onTriggered: removeConfirm.open()
        }
    }
    DmeMenu {
        id: spriteMenu
        parent: root
        width: 180
        DmeMenuItem {
            text: "Export PNG…"
            enabled: root.backend.loaded && root.selectedSprite > 0
            onTriggered: spriteExportDialog.open()
        }
    }

    ExportObjectsDialog {
        id: exportDialog
        backend: root.backend
        owner: root
    }
    AiSpriteDialog {
        id: aiSpriteDialog
        backend: root.backend
        owner: root
    }
    CompileProgressPopup {
        backend: root.backend
        owner: root
    }

    FileDialog {
        id: obdImportDialog
        title: "Import Object Builder OBD"
        fileMode: FileDialog.OpenFile
        nameFilters: ["Object Builder Data (*.obd)"]
        onAccepted: root.backend.importObd(selectedFile.toString())
    }
    FileDialog {
        id: spriteExportDialog
        title: "Export sprite PNG"
        fileMode: FileDialog.SaveFile
        nameFilters: ["PNG image (*.png)"]
        defaultSuffix: "png"
        onAccepted: root.backend.exportSprite(selectedFile.toString(), root.selectedSprite)
    }
    FileDialog {
        id: spriteImportDialog
        title: root.spriteImportMode === "add" ? "Add " + root.spriteSize + "×" + root.spriteSize + " sprite" : "Replace sprite " + root.selectedSprite
        fileMode: FileDialog.OpenFile
        nameFilters: ["PNG image (*.png)"]
        onAccepted: {
            if (root.spriteImportMode === "add") {
                const id = root.backend.addSprite(selectedFile.toString());
                if (id > 0)
                    root.selectedSprite = id;
            } else {
                root.backend.replaceSprite(root.selectedSprite, selectedFile.toString());
            }
        }
    }
    DmeConfirmDialog {
        id: removeConfirm
        objectName: "removeObjectConfirm"
        title: "Remove object " + (root.d.itemId ?? "")
        message: root.backend.category === 0 ? "Remove the selected item? Its server item mapping will also be removed. Other client IDs stay unchanged." : "Remove the selected object? Other IDs in this category stay unchanged."
        onAccepted: root.backend.removeObject()
    }
    DmeConfirmDialog {
        id: removeSpriteConfirm
        title: "Clear sprite " + root.selectedSprite
        message: "The sprite slot will become transparent. Later IDs stay unchanged. Objects referencing this ID will display an empty sprite."
        onAccepted: root.backend.removeSprite(root.selectedSprite)
    }
    DmeDialog {
        id: assignDialog
        title: "Assign sprite"
        width: 420
        contentItem: ColumnLayout {
            spacing: 10
            Label {
                text: "Item " + (root.d.itemId ?? "") + " · sprite " + root.selectedSprite
                font.bold: true
                color: Colors.c("heading")
            }
            Label {
                text: "Choose a slot in the object's sprite array. Slots include tiles, layers, patterns and animation frames."
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
                color: Colors.c("muted")
            }
            RowLayout {
                spacing: 10
                Label {
                    text: "Slot"
                    color: Colors.c("muted")
                }
                DmeSpinBox {
                    id: assignSlot
                    from: 0
                    to: Math.max(0, (root.d.spriteIds || []).length - 1)
                    Layout.preferredWidth: 120
                }
            }
            Label {
                text: "Current sprite: " + ((root.d.spriteIds || [])[assignSlot.value] ?? "—")
                color: Colors.c("muted")
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                Item {
                    Layout.fillWidth: true
                }
                DmeButton {
                    text: "Assign"
                    variant: "primary"
                    onClicked: {
                        root.backend.assignSprite(assignSlot.value, root.selectedSprite);
                        assignDialog.close();
                    }
                }
                DmeButton {
                    text: "Cancel"
                    onClicked: assignDialog.close()
                }
            }
        }
    }
}
