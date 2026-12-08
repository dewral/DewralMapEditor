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
 * items.otb/items.xml. Maps and the renderer keep the published client until
 * the profile is reloaded after compiling.
 *
 * The ported OTEditor panels expect an "owner" holding shared view state;
 * this item fills that role.
 */
Control {
    id: root
    objectName: "objectWorkspace"

    readonly property var backend: Backend.objectEditor
    property string openError: ""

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
        return backend.preview(backend.selected, frame,
                               backend.category === 1 ? inspector.outfitPattern : pattern,
                               backend.category === 1 ? inspector.outfitGroup : 0,
                               backend.category === 1 ? inspector.outfitLayer : -1);
    }

    /** Loads the active client profile unless it is already open. */
    function ensureOpen() {
        if (backend.loaded)
            return true;
        openError = Backend.openObjectEditor();
        return openError.length === 0;
    }
    function openObjectExport() {
        exportDialog.open();
    }
    function refreshFilter() {
        backend.filter(objectSearchQuery, hideEmptyObjects);
    }

    padding: 6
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
        highlightedText: "#ffffff"
        mid: Colors.c("border")
        dark: Colors.c("background")
        light: "#737d84"
    }
    background: Rectangle { color: Colors.c("background") }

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
        enabled: root.visible && root.backend.canUndo
        onActivated: root.backend.undo()
    }
    Shortcut {
        sequences: [StandardKey.Redo]
        enabled: root.visible && root.backend.canRedo
        onActivated: root.backend.redo()
    }
    Shortcut {
        sequence: "Ctrl+D"
        enabled: root.visible && root.editable
        onActivated: root.backend.create(true)
    }
    Shortcut {
        sequence: "Ctrl+S"
        enabled: root.visible && root.backend.loaded
        onActivated: root.backend.compile()
    }
    Shortcut {
        sequence: "Ctrl+F"
        enabled: root.visible && root.backend.loaded
        onActivated: findDialog.open()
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
            SplitView.preferredWidth: 340
            SplitView.minimumWidth: 270
            spacing: 6
            ObjectsBrowserPanel {
                id: objectsPanel
                Layout.fillWidth: true
                Layout.fillHeight: true
                backend: root.backend
                owner: root
                onFindRequested: findDialog.open()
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
                    Flow {
                        Layout.fillWidth: true
                        spacing: 4
                        DmeButton { text: "New"; enabled: root.backend.loaded; onClicked: root.backend.create(false) }
                        DmeButton { text: "Duplicate"; enabled: root.objectEditable; onClicked: root.backend.create(true) }
                        DmeButton { text: "Remove"; enabled: root.objectEditable; onClicked: removeConfirm.open() }
                        DmeButton { text: "Undo"; enabled: root.backend.canUndo; onClicked: root.backend.undo() }
                        DmeButton { text: "Redo"; enabled: root.backend.canRedo; onClicked: root.backend.redo() }
                        DmeButton { text: "Import OBD…"; enabled: root.objectEditable && root.backend.info.spriteDimension === "32x32"; onClicked: obdImportDialog.open() }
                        DmeButton { text: "Export OBD/PNG…"; enabled: root.backend.selected >= 0; onClicked: root.openObjectExport() }
                        DmeButton { text: "Find…"; enabled: root.backend.loaded; onClicked: findDialog.open() }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Text {
                            Layout.fillWidth: true
                            text: root.openError.length ? root.openError : root.backend.dirty ? "Unsaved object changes" : "Client files unchanged"
                            color: root.openError.length ? "#e06c6c" : root.backend.dirty ? "#f0c070" : Colors.c("muted")
                            font.family: Colors.family()
                            font.pixelSize: Colors.size(12)
                            font.bold: root.backend.dirty
                            elide: Text.ElideRight
                        }
                        DmeButton {
                            objectName: "objectCompile"
                            text: "Compile client"
                            variant: "primary"
                            enabled: root.backend.loaded && root.backend.dirty
                            onClicked: root.backend.compile()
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
            SplitView.minimumWidth: 740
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

    Menu {
        id: objectMenu
        objectName: "objectContextMenu"
        parent: root
        width: 200
        MenuItem { text: "Edit properties"; enabled: root.editable; onTriggered: inspector.showProperties() }
        MenuItem { text: "Duplicate"; enabled: root.objectEditable; onTriggered: root.backend.create(true) }
        MenuItem { text: "Import OBD…"; enabled: root.objectEditable && root.backend.info.spriteDimension === "32x32"; onTriggered: obdImportDialog.open() }
        MenuItem { text: "Export…"; enabled: root.backend.selected >= 0; onTriggered: root.openObjectExport() }
        MenuSeparator {}
        MenuItem { text: "Copy object"; enabled: root.editable; onTriggered: root.backend.copyObjectPart("object") }
        MenuItem { text: "Paste object"; enabled: root.editable && !!root.backend.objectClipboard.object; onTriggered: root.backend.pasteObjectPart("object") }
        MenuItem { text: "Copy properties"; enabled: root.editable; onTriggered: root.backend.copyObjectPart("properties") }
        MenuItem { text: "Paste properties"; enabled: root.editable && !!root.backend.objectClipboard.properties; onTriggered: root.backend.pasteObjectPart("properties") }
        MenuItem { text: "Copy server attributes"; enabled: root.backend.serverId >= 0; onTriggered: root.backend.copyServerAttributes() }
        MenuItem { text: "Paste server attributes"; enabled: root.backend.serverId >= 0 && root.backend.hasCopiedServerAttributes; onTriggered: root.backend.pasteServerAttributes() }
        MenuSeparator {}
        MenuItem { text: "Copy client ID: " + (root.d.itemId ?? "-"); enabled: root.backend.selected >= 0; onTriggered: root.backend.copyId() }
        MenuItem { text: "Copy server ID: " + (root.backend.serverId >= 0 ? root.backend.serverId : "-"); enabled: root.backend.serverId >= 0; onTriggered: root.backend.copyId(true) }
        MenuSeparator {}
        MenuItem { text: "Remove object"; enabled: root.objectEditable; onTriggered: removeConfirm.open() }
    }
    Menu {
        id: spriteMenu
        parent: root
        width: 180
        MenuItem { text: "Export PNG…"; enabled: root.backend.loaded && root.selectedSprite > 0; onTriggered: spriteExportDialog.open() }
    }

    FindObjectsDialog { id: findDialog; backend: root.backend; owner: root }
    ExportObjectsDialog { id: exportDialog; backend: root.backend; owner: root }
    CompileProgressPopup { backend: root.backend; owner: root }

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
        title: root.spriteImportMode === "add" ? "Add " + root.spriteSize + "×" + root.spriteSize + " sprite"
                                               : "Replace sprite " + root.selectedSprite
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
        message: root.backend.category === 0
                 ? "Remove the selected item? Its server item mapping will also be removed. Other client IDs stay unchanged."
                 : "Remove the selected object? Other IDs in this category stay unchanged."
        onAccepted: root.backend.removeObject()
    }
    DmeConfirmDialog {
        id: removeSpriteConfirm
        title: "Clear sprite " + root.selectedSprite
        message: "The sprite slot will become transparent. Later IDs stay unchanged. Objects referencing this ID will display an empty sprite."
        onAccepted: root.backend.removeSprite(root.selectedSprite)
    }
    Dialog {
        id: assignDialog
        title: "Assign sprite"
        parent: root
        anchors.centerIn: parent
        width: 420
        modal: true
        standardButtons: Dialog.Ok | Dialog.Cancel
        ColumnLayout {
            anchors.fill: parent
            spacing: 10
            Label { text: "Item " + (root.d.itemId ?? "") + " · sprite " + root.selectedSprite; font.pixelSize: 15 }
            Label { text: "Choose a slot in the object's sprite array. Slots include tiles, layers, patterns and animation frames."; wrapMode: Text.WordWrap; Layout.fillWidth: true; color: Colors.c("muted") }
            RowLayout {
                Label { text: "Slot" }
                SpinBox { id: assignSlot; from: 0; to: Math.max(0, (root.d.spriteIds || []).length - 1); editable: true }
            }
            Label { text: "Current sprite: " + ((root.d.spriteIds || [])[assignSlot.value] ?? "—"); color: Colors.c("muted") }
        }
        onAccepted: root.backend.assignSprite(assignSlot.value, root.selectedSprite)
    }
}
