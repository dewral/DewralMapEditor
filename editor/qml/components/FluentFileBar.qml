import QtQuick
import "../themes/tibia" as TibiaSkin
import QtQuick.Controls
import QtQuick.Effects
import "../themes/fluent/Colors.js" as Colors
import Tibia 1.0
import "../style"

Rectangle {
    id: root
    readonly property bool tibiaUi: Backend.uiTheme.style === "tibia-ui"
    readonly property int commandWidth: tibiaUi ? 32 : 40
    readonly property int commandHeight: 32
    required property var mapView
    property var settings
    property bool brushDragActive: false
    signal toolsDockDragStarted
    signal toolsDoorsRequested
    signal brushDockDragStarted
    signal brushDockDragMoved(real sceneX, real sceneY)
    signal brushDockDragFinished(real sceneX, real sceneY)
    signal brushDockDragCanceled
    readonly property bool brushDocked: settings && settings.brushSizeDock === "topbar"
    readonly property bool toolsDocked: settings && settings.toolsDock === "topbar"
    readonly property bool hasDockedPanels: brushDocked || toolsDocked
    readonly property int toolsDockedWidth: tibiaUi ? 297 : 489
    readonly property int dockedWidth: (brushDocked ? 280 : 0) + (toolsDocked ? toolsDockedWidth : 0) + (brushDocked && toolsDocked ? 12 : 0)
    readonly property int nativeLightingWidth: 366
    readonly property int nativeMainRowHeight: commandHeight + 18
    readonly property int nativeLightingRowHeight: commandHeight + 12
    readonly property real nativeActionsRight: animationButton.x + animationButton.width + 14
    readonly property bool compactLighting: tibiaUi ? width < nativeActionsRight + nativeLightingWidth + 20 : width < commands.width + 472
    readonly property bool secondRow: hasDockedPanels && (tibiaUi ? compactLighting || width < nativeActionsRight + nativeLightingWidth + 36 + dockedWidth : compactLighting || width < commands.width + lightSwitch.width + previewButton.width + animationButton.width + ambientButton.width + dockedWidth + 62)
    signal newRequested
    signal openRequested
    signal saveRequested
    signal saveAsRequested
    /** Editors shown by the main window: "map", "split" or "objects". */
    property string workspaceMode: "map"
    /** False while the window is too narrow to show both editors. */
    property bool splitAvailable: true
    /** True while the object editor replaces the map, so map commands have no target. */
    readonly property bool objectMode: workspaceMode === "objects"
    signal workspaceModeRequested(string mode)
    color: tibiaUi ? "transparent" : Colors.c("toolbar")
    Rectangle {
        visible: !root.tibiaUi
        anchors.top: parent.top
        width: parent.width
        height: 1
        color: Colors.c("separator")
    }
    Rectangle {
        visible: !root.tibiaUi
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Colors.c("separator")
    }
    Loader {
        objectName: "mainToolbarBox"
        anchors.fill: parent
        active: root.tibiaUi
        sourceComponent: TibiaSkin.TibiaMenuBox {}
    }
    implicitHeight: (tibiaUi ? nativeMainRowHeight : 42) + (compactLighting ? (tibiaUi ? nativeLightingRowHeight : 36) : 0) + (secondRow ? 36 : 0)
    Behavior on implicitHeight {
        NumberAnimation {
            duration: 180
            easing.type: Easing.OutCubic
        }
    }
    component NativeGroup: Loader {
        active: root.tibiaUi
        height: root.commandHeight + 4
        sourceComponent: TibiaSkin.TibiaClassicFrame {
            kind: "field"
        }
    }
    NativeGroup {
        objectName: "topbarActionsPanel"
        x: 8
        y: 7
        width: animationButton.x + animationButton.width + 2 - x
    }
    NativeGroup {
        objectName: "topbarLightingGroup"
        x: lightSwitch.x - 2
        y: lightSwitch.y - 2
        width: root.nativeLightingWidth
    }
    Row {
        id: commands
        y: root.tibiaUi ? 9 : 5
        anchors.left: parent.left
        anchors.leftMargin: 10
        spacing: root.tibiaUi ? 8 : 2
        Repeater {
            model: [
                {
                    name: "New map",
                    op: "new"
                },
                {
                    name: "Open map",
                    op: "open"
                },
                {
                    name: "Save",
                    op: "save"
                },
                {
                    name: "Save as",
                    op: "saveAs"
                },
                {
                    name: "Undo",
                    op: "undo"
                },
                {
                    name: "Redo",
                    op: "redo"
                },
                {
                    name: "Cut",
                    op: "cut"
                },
                {
                    name: "Copy",
                    op: "copy"
                },
                {
                    name: "Paste",
                    op: "paste"
                }
            ]
            delegate: Item {
                id: commandCell
                required property var modelData
                readonly property bool dividerBefore: !root.tibiaUi && (modelData.op === "open" || modelData.op === "undo" || modelData.op === "cut")
                readonly property int dividerSpace: dividerBefore ? 13 : 0
                width: root.commandWidth + dividerSpace
                height: root.commandHeight
                DmeSeparator {
                    visible: !root.tibiaUi && commandCell.dividerBefore
                    orientation: Qt.Vertical
                    x: 5
                    width: root.tibiaUi ? 2 : 1
                    height: 28
                    anchors.verticalCenter: parent.verticalCenter
                }
                ToolButton {
                    id: toolButton
                    objectName: "topbarCommand_" + modelData.op
                    focusPolicy: Qt.NoFocus
                    onPressed: root.mapView.forceActiveFocus()
                    readonly property var modelData: commandCell.modelData
                    x: commandCell.dividerSpace
                    width: root.commandWidth
                    height: root.commandHeight
                    contentItem: Item {
                        Image {
                            anchors.centerIn: parent
                            width: root.tibiaUi ? 22 : 20
                            height: width
                            source: root.tibiaUi ? Qt.resolvedUrl("../themes/tibia/icons/" + toolButton.modelData.op + ".svg") : "image://tibiaui/fluent-icon/" + toolButton.modelData.op + "/" + String(root.tibiaUi ? ({
                                    open: "#e7af42",
                                    save: "#4da6d2",
                                    saveAs: "#79bce0"
                                }[toolButton.modelData.op] || Colors.c("buttonText")) : Colors.c("buttonText")).replace("#", "")
                            sourceSize: Qt.size(width, height)
                            opacity: toolButton.enabled ? 1 : root.tibiaUi ? 0.42 : 0.35
                        }
                    }
                    background: Rectangle {
                        radius: root.tibiaUi ? 0 : 4
                        color: toolButton.down ? Colors.c("selectedHover") : toolButton.hovered ? Colors.c("selected") : "transparent"
                        border.width: 0
                        border.color: "#777C80"
                        TibiaSkin.TibiaSkin {
                            anchors.fill: parent
                            kind: "button"
                            pressed: toolButton.down
                            hovered: toolButton.hovered
                            visible: !root.tibiaUi
                        }
                        Loader {
                            anchors.fill: parent
                            active: root.tibiaUi
                            sourceComponent: TibiaSkin.TibiaClassicFrame {
                                kind: "button"
                                pressed: toolButton.down
                            }
                        }
                    }
                    font.pixelSize: 16
                    palette.buttonText: "#eeeeee"
                    enabled: !root.objectMode && (modelData.op === "new" || modelData.op === "open" || (Backend.otbmReader.loaded && (modelData.op === "undo" ? (root.mapView.weatherEditing ? root.mapView.weatherDocument.canUndoGeometry : Backend.otbmReader.undoCount > 0) : modelData.op === "redo" ? (root.mapView.weatherEditing ? root.mapView.weatherDocument.canRedoGeometry : Backend.otbmReader.redoCount > 0) : modelData.op === "paste" ? root.mapView.hasClipboard : modelData.op === "cut" || modelData.op === "copy" ? root.mapView.selectionCount > 0 : true)))
                    Accessible.name: modelData.name
                    ToolTip.visible: hovered
                    ToolTip.delay: 500
                    ToolTip.text: modelData.name
                    onClicked: {
                        switch (modelData.op) {
                        case "new":
                            root.newRequested();
                            break;
                        case "open":
                            root.openRequested();
                            break;
                        case "save":
                            root.saveRequested();
                            break;
                        case "saveAs":
                            root.saveAsRequested();
                            break;
                        case "undo":
                            if (root.mapView.weatherEditing)
                                root.mapView.weatherDocument.undoGeometry();
                            else
                                root.mapView.undo();
                            break;
                        case "redo":
                            if (root.mapView.weatherEditing)
                                root.mapView.weatherDocument.redoGeometry();
                            else
                                root.mapView.redo();
                            break;
                        case "cut":
                            root.mapView.cutSelection();
                            break;
                        case "copy":
                            root.mapView.copySelection();
                            break;
                        case "paste":
                            root.mapView.startPasting();
                            break;
                        }
                    }
                }
            }
        }
        Item {
            objectName: "topbarModeSwitch"
            width: modeRow.width + (root.tibiaUi ? 0 : 13)
            height: root.commandHeight
            DmeSeparator {
                visible: !root.tibiaUi
                orientation: Qt.Vertical
                x: 5; width: 1; height: 28
                anchors.verticalCenter: parent.verticalCenter
            }
            Row {
                id: modeRow
                x: root.tibiaUi ? 0 : 13
                spacing: root.tibiaUi ? 4 : 2
                Repeater {
                    model: [
                        {name: "Map", mode: "map", tip: "Edit the map"},
                        {name: "Split", mode: "split", tip: "Show the map and the object editor side by side"},
                        {name: "Objects", mode: "objects", tip: "Edit client objects (DAT/SPR, items.otb, items.xml)"}
                    ]
                    delegate: ToolButton {
                        id: modeButton
                        required property var modelData
                        objectName: "topbarMode_" + modelData.mode
                        focusPolicy: Qt.NoFocus
                        width: Math.max(root.commandWidth, modeLabel.implicitWidth + 20)
                        height: root.commandHeight
                        checkable: true
                        checked: root.workspaceMode === modelData.mode
                        enabled: modelData.mode === "map" || (Backend.datReader.loaded && (modelData.mode !== "split" || root.splitAvailable))
                        onClicked: root.workspaceModeRequested(modelData.mode)
                        contentItem: Text {
                            id: modeLabel
                            text: modeButton.modelData.name
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            color: modeButton.enabled ? Colors.c("buttonText") : Colors.c("disabled")
                            font.family: Colors.family()
                            font.pixelSize: Colors.size(12)
                            font.bold: modeButton.checked || Colors.bold()
                        }
                        background: Rectangle {
                            radius: root.tibiaUi ? 0 : 4
                            color: modeButton.down ? Colors.c("selectedHover")
                                   : modeButton.checked || modeButton.hovered ? Colors.c("selected") : "transparent"
                            border.width: modeButton.checked && !root.tibiaUi ? 1 : 0
                            border.color: Colors.c("selectedBorder")
                            TibiaSkin.TibiaSkin { anchors.fill: parent; kind: "button"; selected: modeButton.checked; hovered: modeButton.hovered; pressed: modeButton.down; visible: !root.tibiaUi }
                            Loader { anchors.fill: parent; active: root.tibiaUi; sourceComponent: TibiaSkin.TibiaClassicFrame { kind: "button"; pressed: modeButton.down || modeButton.checked } }
                        }
                        Accessible.name: modelData.tip
                        ToolTip.visible: hovered
                        ToolTip.delay: 500
                        ToolTip.text: modelData.tip
                    }
                }
            }
        }
    }
    Flickable {
        objectName: "topbarDockedPanels"
        x: root.secondRow ? 10 : root.tibiaUi ? animationButton.x + animationButton.width + 28 : ambientButton.x + ambientButton.width + 14
        y: root.secondRow ? (root.tibiaUi ? root.nativeMainRowHeight + (root.compactLighting ? root.nativeLightingRowHeight : 0) + 3 : (root.compactLighting ? 79 : 43)) : root.tibiaUi ? root.nativeMainRowHeight / 2 - 15 : 6
        width: Math.max(0, root.tibiaUi && !root.secondRow ? lightSwitch.x - 16 - x : root.width - 10 - x)
        height: 30
        opacity: root.hasDockedPanels ? 1 : 0
        visible: root.hasDockedPanels || opacity > 0
        enabled: root.hasDockedPanels
        Behavior on opacity {
            NumberAnimation {
                duration: 140
                easing.type: Easing.OutCubic
            }
        }
        clip: true
        contentWidth: dockedPanels.width
        contentHeight: 30
        boundsBehavior: Flickable.StopAtBounds
        Row {
            id: dockedPanels
            spacing: 12
            PaletteBrushSizeSelector {
                opacity: root.brushDocked ? 1 : 0
                visible: root.brushDocked || width > 0 || opacity > 0
                enabled: root.brushDocked
                width: root.brushDocked ? 280 : 0
                height: 30
                compact: true
                clip: true
                Behavior on opacity {
                    NumberAnimation {
                        duration: 140
                        easing.type: Easing.OutCubic
                    }
                }
                Behavior on width {
                    NumberAnimation {
                        duration: 180
                        easing.type: Easing.OutCubic
                    }
                }
                mapCtrl: root.mapView
                onDockDragStarted: root.brushDockDragStarted()
                onDockDragMoved: (x, y) => root.brushDockDragMoved(x, y)
                onDockDragFinished: (x, y) => root.brushDockDragFinished(x, y)
                onDockDragCanceled: root.brushDockDragCanceled()
            }
            FluentTools {
                opacity: root.toolsDocked ? 1 : 0
                visible: root.toolsDocked || width > 0 || opacity > 0
                enabled: root.toolsDocked
                width: root.toolsDocked ? root.toolsDockedWidth : 0
                height: 30
                compact: true
                clip: true
                Behavior on opacity {
                    NumberAnimation {
                        duration: 140
                        easing.type: Easing.OutCubic
                    }
                }
                Behavior on width {
                    NumberAnimation {
                        duration: 180
                        easing.type: Easing.OutCubic
                    }
                }
                mapView: root.mapView
                onDoorsRequested: root.toolsDoorsRequested()
                onDockDragStarted: root.toolsDockDragStarted()
                onDockDragMoved: (x, y) => root.brushDockDragMoved(x, y)
                onDockDragFinished: (x, y) => root.brushDockDragFinished(x, y)
                onDockDragCanceled: root.brushDockDragCanceled()
            }
        }
    }
    Rectangle {
        anchors.fill: parent
        visible: root.brushDragActive
        color: "#304a9ec7"
        border.color: Colors.c("accent")
        border.width: 2
    }
    Rectangle {
        visible: !root.tibiaUi
        anchors.left: commands.right
        anchors.leftMargin: 5
        y: 7
        width: 1
        height: 28
        color: Colors.c("separator")
    }
    ToolButton {
        id: previewButton
        focusPolicy: Qt.NoFocus
        onPressed: root.mapView.forceActiveFocus()
        objectName: "fluentIngamePreviewButton"
        anchors.left: commands.right
        anchors.leftMargin: root.tibiaUi ? 8 : 12
        y: root.tibiaUi ? 9 : 5
        width: root.commandWidth
        height: root.commandHeight

        enabled: Backend.otbmReader.loaded && !!root.settings && !root.objectMode
        checkable: true
        checked: !!root.settings && root.settings.showIngamePreviewWindow
        onClicked: root.settings.showIngamePreviewWindow = !root.settings.showIngamePreviewWindow
        contentItem: Item {
            Image {
                anchors.centerIn: parent
                width: root.tibiaUi ? 22 : 20
                height: width
                source: root.tibiaUi ? Qt.resolvedUrl("../themes/tibia/icons/preview.svg") : "image://tibiaui/fluent-icon/preview/" + String(Colors.c("buttonText")).replace("#", "")
                sourceSize: Qt.size(width, height)
                opacity: previewButton.enabled ? 1 : 0.35
            }
        }
        background: Rectangle {
            radius: root.tibiaUi ? 0 : 4
            color: previewButton.down ? Colors.c("selectedHover") : previewButton.checked || previewButton.hovered ? Colors.c("selected") : "transparent"
            TibiaSkin.TibiaSkin {
                anchors.fill: parent
                kind: "button"
                selected: previewButton.checked
                hovered: previewButton.hovered
                pressed: previewButton.down
                visible: !root.tibiaUi
            }
            Loader {
                anchors.fill: parent
                active: root.tibiaUi
                sourceComponent: TibiaSkin.TibiaClassicFrame {
                    kind: "button"
                    pressed: previewButton.down || previewButton.checked
                }
            }
        }
        Accessible.name: "In-game Preview"
        ToolTip.visible: hovered
        ToolTip.delay: 650
        ToolTip.text: checked ? "Close In-game Preview" : "Open In-game Preview"
    }
    ToolButton {
        id: animationButton
        focusPolicy: Qt.NoFocus
        onPressed: root.mapView.forceActiveFocus()
        objectName: "fluentAnimationButton"
        anchors.left: previewButton.right
        anchors.leftMargin: root.tibiaUi ? 8 : 2
        y: root.tibiaUi ? 9 : 5
        width: root.commandWidth
        height: root.commandHeight

        enabled: Backend.otbmReader.loaded && !root.objectMode
        checkable: true
        checked: root.mapView.showAnimations
        onClicked: root.mapView.showAnimations = !root.mapView.showAnimations
        contentItem: Item {
            Image {
                anchors.centerIn: parent
                width: root.tibiaUi ? 22 : 20
                height: width
                source: root.tibiaUi ? Qt.resolvedUrl("../themes/tibia/icons/" + (animationButton.checked ? "animation-pause" : "animation-play") + ".svg") : "image://tibiaui/fluent-icon/" + (animationButton.checked ? "animation-pause/" : "animation-play/") + String(Colors.c("buttonText")).replace("#", "")
                sourceSize: Qt.size(width, height)
                opacity: animationButton.enabled ? 1 : 0.35
            }
        }
        background: Rectangle {
            radius: root.tibiaUi ? 0 : 4
            color: animationButton.down ? Colors.c("selectedHover") : animationButton.checked || animationButton.hovered ? Colors.c("selected") : "transparent"
            TibiaSkin.TibiaSkin {
                anchors.fill: parent
                kind: "button"
                selected: animationButton.checked
                hovered: animationButton.hovered
                pressed: animationButton.down
                visible: !root.tibiaUi
            }
            Loader {
                anchors.fill: parent
                active: root.tibiaUi
                sourceComponent: TibiaSkin.TibiaClassicFrame {
                    kind: "button"
                    pressed: animationButton.down || animationButton.checked
                }
            }
        }
        Accessible.name: "Item animations"
        ToolTip.visible: hovered
        ToolTip.delay: 650
        ToolTip.text: checked ? "Pause item animations" : "Play item animations"
    }
    ToolButton {
        id: lightSwitch
        focusPolicy: Qt.NoFocus
        onPressed: root.mapView.forceActiveFocus()
        objectName: "fluentLightSwitch"
        // Use one position binding across themes; switching opposing anchors can
        // overwrite the button width during the transition.
        x: root.tibiaUi ? root.width - root.nativeLightingWidth - 6 : animationButton.x + animationButton.width + 2
        y: root.tibiaUi ? (root.compactLighting ? root.nativeMainRowHeight + 3 : 9) : 5
        width: root.commandWidth
        height: root.commandHeight
        enabled: Backend.otbmReader.loaded
        checkable: true
        checked: root.mapView.torchOn
        onClicked: root.mapView.torchOn = !root.mapView.torchOn
        contentItem: Item {
            Image {
                id: lightingIcon
                objectName: "lightingButtonIcon"
                anchors.centerIn: parent
                width: root.tibiaUi ? 22 : 20
                height: width
                source: root.tibiaUi ? Qt.resolvedUrl("../themes/tibia/icons/lighting.svg") : "image://tibiaui/fluent-icon/lighting/" + String(Colors.c("buttonText")).replace("#", "")
                sourceSize: Qt.size(width, height)
                opacity: lightSwitch.enabled ? 1 : 0.35
            }
            MultiEffect {
                objectName: "lightingButtonGlow"
                anchors.fill: lightingIcon
                source: lightingIcon
                visible: lightSwitch.checked && lightSwitch.enabled
                shadowEnabled: true
                shadowColor: "#F2C86B"
                shadowBlur: 0.8
                shadowOpacity: 1.0
                shadowScale: 1.15
                blurMax: 12
                autoPaddingEnabled: true
            }
        }
        background: Rectangle {
            objectName: "lightingButtonBackground"
            TibiaSkin.TibiaSkin {
                anchors.fill: parent
                kind: "button"
                selected: lightSwitch.checked
                hovered: lightSwitch.hovered
                pressed: lightSwitch.down
                visible: !root.tibiaUi
            }
            Loader {
                anchors.fill: parent
                active: root.tibiaUi
                sourceComponent: TibiaSkin.TibiaClassicFrame {
                    kind: "button"
                    pressed: lightSwitch.down || lightSwitch.checked
                }
            }
            radius: root.tibiaUi ? 0 : 4
            border.width: 0
            color: lightSwitch.down ? Colors.c("selectedHover") : lightSwitch.hovered ? Colors.c("selected") : "transparent"
        }
        Accessible.name: "Lighting"
        ToolTip.visible: hovered
        ToolTip.text: (checked ? "Disable map lighting" : "Enable map lighting") + " \u00b7 Right-click: settings"
        ToolTip.delay: 650
    }
    Row {
        id: ambientButton
        objectName: "topbarLightingControls"
        anchors.left: root.tibiaUi ? lightSwitch.right : root.compactLighting ? parent.left : lightSwitch.right
        anchors.leftMargin: root.tibiaUi ? 12 : root.compactLighting ? 10 : 8
        y: root.tibiaUi ? lightSwitch.y : root.compactLighting ? 49 : 5
        height: root.commandHeight
        spacing: root.tibiaUi ? 10 : 8
        enabled: Backend.otbmReader.loaded
        opacity: enabled ? 1 : 0.35
        Text {
            visible: !root.tibiaUi
            anchors.verticalCenter: parent.verticalCenter
            text: root.tibiaUi ? "Brightness:" : "Brightness"
            color: root.tibiaUi ? "#dededb" : Colors.c("muted")
            font.pixelSize: 11
            font.family: Colors.family()
            font.bold: Colors.bold()
        }
        LightingSlider {
            id: brightnessSlider
            objectName: "topbarBrightnessSlider"
            classicValueFill: root.tibiaUi
            Accessible.name: "Brightness"
            hoverEnabled: true
            ToolTip.visible: hovered
            ToolTip.delay: 650
            ToolTip.text: "Brightness"
            width: root.tibiaUi ? 166 : 130
            height: root.commandHeight
            from: 0
            to: 255
            stepSize: 1
            focusPolicy: Qt.NoFocus
            value: root.mapView.lightAmbient
            onMoved: root.mapView.lightAmbient = Math.round(value)
            onPressedChanged: if (!pressed)
                root.mapView.forceActiveFocus()
        }
        TextField {
            id: brightnessValue
            width: root.tibiaUi ? 48 : 42
            height: root.tibiaUi ? 28 : 24
            anchors.verticalCenter: parent.verticalCenter
            padding: 3
            font.pixelSize: 11
            font.family: Colors.family()
            font.bold: Colors.bold()
            color: Colors.c("buttonText")
            horizontalAlignment: Text.AlignHCenter
            selectByMouse: true
            validator: IntValidator {
                bottom: 0
                top: 255
            }
            Accessible.name: "Brightness value, 0 to 255"
            Binding {
                target: brightnessValue
                property: "text"
                value: String(root.mapView.lightAmbient)
                when: !brightnessValue.activeFocus
            }
            onEditingFinished: {
                if (acceptableInput)
                    root.mapView.lightAmbient = Number(text);
                text = String(root.mapView.lightAmbient);
            }
            onAccepted: root.mapView.forceActiveFocus()
            background: Rectangle {
                color: "transparent"
                border.color: brightnessValue.activeFocus ? Colors.c("sliderFill") : Colors.c("border")
                Loader {
                    anchors.fill: parent
                    active: root.tibiaUi
                    sourceComponent: TibiaSkin.TibiaClassicFrame {
                        kind: "field"
                    }
                }
            }
        }
        ToolButton {
            id: ambientColorButton
            objectName: "brightnessColorButton"
            width: root.tibiaUi ? 72 : 92
            height: root.tibiaUi ? 28 : 24
            anchors.verticalCenter: parent.verticalCenter
            padding: 4
            focusPolicy: Qt.NoFocus
            onClicked: {
                lightingControls.paletteOpen = true;
                lightingPopup.open();
            }
            contentItem: Item {
                Rectangle {
                    width: root.tibiaUi ? 14 : 16
                    height: width
                    anchors.verticalCenter: parent.verticalCenter
                    color: lightingControls.paletteColor(root.mapView.lightAmbientColor)
                    border.color: Colors.c("border")
                }
                Text {
                    x: 20
                    width: parent.width - x - (root.tibiaUi ? 20 : 0)
                    text: root.mapView.lightAmbientColor + (root.tibiaUi ? "" : " \u25be")
                    anchors.verticalCenter: parent.verticalCenter
                    horizontalAlignment: Text.AlignHCenter
                    color: Colors.c("buttonText")
                    font.pixelSize: 11
                    font.family: root.tibiaUi ? "Verdana" : Colors.family()
                    font.bold: Colors.bold()
                }
                Image {
                    visible: root.tibiaUi
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    width: 20
                    height: 20
                    smooth: false
                    source: Qt.resolvedUrl("../themes/tibia/images/button-dropdown-20x20-" + (ambientColorButton.down || lightingPopup.opened ? "pressed" : "idle") + ".png")
                }
            }
            background: Rectangle {
                color: ambientColorButton.hovered || lightingPopup.opened ? Colors.c("selected") : "transparent"
                border.color: Colors.c("border")
                Loader {
                    anchors.fill: parent
                    active: root.tibiaUi
                    sourceComponent: TibiaSkin.TibiaClassicFrame {
                        kind: "field"
                    }
                }
            }
            Accessible.name: "Light color"
            ToolTip.visible: hovered
            ToolTip.delay: 650
            ToolTip.text: "Choose light color"
        }
    }
    MouseArea {
        x: lightSwitch.x
        y: lightSwitch.y
        width: lightSwitch.width
        height: lightSwitch.height
        acceptedButtons: Qt.RightButton
        onClicked: {
            lightingControls.paletteOpen = true;
            lightingPopup.open();
        }
    }
    Popup {
        id: lightingPopup
        objectName: "lightingColorPopup"
        focus: true
        x: Math.max(0, Math.min(ambientButton.x, root.width - width))
        y: root.height
        width: root.tibiaUi ? 346 : 320
        padding: root.tibiaUi ? 12 : 16
        topPadding: root.tibiaUi ? 25 : 16
        contentItem: LightingControls {
            id: lightingControls
            mapView: root.mapView
            paletteOnly: true
        }
        background: Loader {
            sourceComponent: root.tibiaUi ? classicColorFrame : modernColorFrame
            Component {
                id: classicColorFrame
                TibiaSkin.TibiaWindowFrame {
                    caption: "Light color"
                    centerCaption: true
                    movable: false
                    onCloseRequested: lightingPopup.close()
                }
            }
            Component {
                id: modernColorFrame
                Rectangle {
                    color: Colors.c("cell")
                    border.color: Colors.c("border")
                }
            }
        }
        onClosed: root.mapView.forceActiveFocus()
    }
    ColorHighlight {
        targetItem: lightSwitch
        colorKeys: ["accent", "selected", "selectedHover", "buttonText"]
    }
    ColorHighlight {
        targetItem: root
        colorKeys: ["toolbar", "separator", "button", "buttonText", "muted"]
    }
}
