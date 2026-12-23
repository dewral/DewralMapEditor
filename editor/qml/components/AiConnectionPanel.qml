pragma ComponentBehavior: Bound
import QtQuick
import Tibia 1.0
import "../style"
import "../themes/fluent/Colors.js" as Colors

/** Side panel with the state of the AI connection, what the AI may change, its proposal and its activity. */
FocusScope {
    id: panel
    objectName: "aiConnectionPanel"
    readonly property var connection: Backend.aiConnection
    readonly property var proposal: connection.proposal
    readonly property bool waiting: proposal.tiles > 0
    readonly property var editArea: connection.editArea
    readonly property bool tibia: Colors.isTibia()
    signal closed
    signal setupRequested
    signal applyFailed(string message)

    Keys.onEscapePressed: closed()

    function areaText() {
        if (!(editArea.tiles > 0))
            return "Nothing is selected, so the AI cannot change anything yet. Hold Shift and drag over the map. Empty areas count too.";
        const rectangle = editArea.tiles === editArea.width * editArea.height;
        return "Selected: " + (rectangle ? editArea.width + " × " + editArea.height : editArea.tiles) + " tiles, " + (connection.allFloors ? "every floor." : "floor " + editArea.z + ".");
    }

    component Label: Text {
        width: parent ? parent.width : implicitWidth
        color: Colors.c("text")
        wrapMode: Text.WordWrap
        textFormat: Text.PlainText
        font { family: Colors.family(); pixelSize: Colors.size(12) }
    }
    component Heading: Label {
        color: Colors.c("heading")
        font.bold: true
    }
    component Divider: Rectangle {
        width: parent ? parent.width : 0
        height: 1
        color: Colors.c("separator")
    }

    Rectangle {
        anchors.fill: parent
        color: Colors.c("surface")
        border.color: Colors.c("border")
        radius: panel.tibia ? 0 : 4
    }

    Item {
        id: header
        x: 14
        width: parent.width - 28
        height: 40
        Heading {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 30
            text: "AI connection"
            font.pixelSize: Colors.size(13)
        }
        DmeButton {
            objectName: "aiConnectionClose"
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            width: 28
            text: "×"
            onClicked: panel.closed()
        }
        Divider { anchors.bottom: parent.bottom }
    }

    Flickable {
        id: scroller
        anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: parent.bottom; margins: 1 }
        contentHeight: content.height + 24
        boundsBehavior: Flickable.StopAtBounds
        clip: true

        Column {
            id: content
            x: 13
            y: 12
            width: scroller.width - 30
            spacing: 12

            Item {
                width: parent.width
                height: Math.max(status.height, toggle.height)
                Rectangle {
                    id: dot
                    width: 8
                    height: 8
                    radius: 4
                    y: status.y + 4
                    color: panel.connection.error ? "#F85149" : panel.connection.connected ? "#3FB950" : Colors.c("placeholder")
                }
                Label {
                    id: status
                    objectName: "aiConnectionStatus"
                    anchors { left: dot.right; leftMargin: 8; right: toggle.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                    text: panel.connection.error ? panel.connection.error
                        : panel.connection.connected ? panel.connection.clientName + " connected"
                        : panel.connection.enabled ? "On. Waiting for an AI app."
                        : "Off"
                }
                DmeButton {
                    id: toggle
                    objectName: "aiConnectionToggle"
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    width: 90
                    text: panel.connection.enabled ? "Turn off" : "Set up..."
                    onClicked: {
                        if (panel.connection.enabled) panel.connection.enabled = false;
                        else panel.setupRequested();
                    }
                }
            }
            DmeButton {
                objectName: "aiConnectionSetup"
                visible: panel.connection.enabled && !panel.connection.connected
                width: parent.width
                text: "How to connect an AI app..."
                onClicked: panel.setupRequested()
            }

            Divider {}
            Heading { text: "When the AI wants to change the map" }
            Grid {
                id: modes
                width: parent.width
                spacing: 4
                columns: width >= 270 ? 3 : 1
                Repeater {
                    model: [
                        { mode: "read", label: "Read only" },
                        { mode: "ask", label: "Ask me first" },
                        { mode: "auto", label: "Apply at once" }
                    ]
                    DmeButton {
                        required property var modelData
                        objectName: "aiMode-" + modelData.mode
                        width: (modes.width - (modes.columns - 1) * modes.spacing) / modes.columns
                        text: modelData.label
                        checked: panel.connection.mode === modelData.mode
                        onClicked: panel.connection.mode = modelData.mode
                    }
                }
            }
            Label {
                visible: panel.connection.mode === "auto"
                color: Colors.c("muted")
                text: "Changes go on the map without asking. Each one is a single Undo step."
            }
            DmeCheckBox {
                objectName: "aiSelectionOnly"
                enabled: panel.connection.mode !== "read"
                opacity: enabled ? 1 : 0.5
                text: "Only inside my selection"
                checked: panel.connection.selectionOnly
                onClicked: panel.connection.selectionOnly = !panel.connection.selectionOnly
            }
            DmeCheckBox {
                objectName: "aiAllFloors"
                visible: panel.connection.selectionOnly
                enabled: panel.connection.mode !== "read"
                opacity: enabled ? 1 : 0.5
                text: "Same area on every floor"
                checked: panel.connection.allFloors
                onClicked: panel.connection.allFloors = !panel.connection.allFloors
            }
            Label {
                objectName: "aiEditArea"
                visible: panel.connection.selectionOnly && panel.connection.mode !== "read"
                color: Colors.c("muted")
                text: panel.areaText()
            }
            DmeCheckBox {
                objectName: "aiProtectContent"
                enabled: panel.connection.mode !== "read"
                opacity: enabled ? 1 : 0.5
                text: "Protect special tiles"
                checked: panel.connection.protectContent
                onClicked: panel.connection.protectContent = !panel.connection.protectContent
            }
            Label {
                visible: panel.connection.protectContent && panel.connection.mode !== "read"
                color: Colors.c("muted")
                text: "Houses, spawns, zones, and tiles with action IDs, texts, teleports or filled containers."
            }

            Divider { visible: panel.waiting }
            Column {
                visible: panel.waiting
                width: parent.width
                spacing: 8
                Heading { text: "Proposal" }
                Rectangle {
                    width: parent.width
                    height: proposalText.height + 20
                    color: Colors.c("field")
                    border.color: Colors.c("border")
                    radius: panel.tibia ? 0 : 4
                    Column {
                        id: proposalText
                        x: 10
                        y: 10
                        width: parent.width - 20
                        spacing: 4
                        Label { objectName: "aiProposalSummary"; text: panel.proposal.summary || "" }
                        Label { color: Colors.c("muted"); text: (panel.proposal.tiles || 0) + " tiles change" }
                        Label {
                            visible: panel.proposal.skippedOutside > 0
                            color: Colors.c("muted")
                            text: (panel.proposal.skippedOutside || 0) + " tiles outside the selection left alone"
                        }
                        Label {
                            visible: panel.proposal.skippedProtected > 0
                            color: Colors.c("muted")
                            text: (panel.proposal.skippedProtected || 0) + " protected tiles left alone"
                        }
                    }
                }
                Row {
                    spacing: 6
                    DmeButton {
                        objectName: "aiPanelApply"
                        width: (content.width - 6) / 2
                        text: "Apply"
                        variant: "primary"
                        onClicked: {
                            const error = panel.connection.applyProposal();
                            if (error) panel.applyFailed(error);
                        }
                    }
                    DmeButton {
                        objectName: "aiPanelReject"
                        width: (content.width - 6) / 2
                        text: "Reject"
                        onClicked: panel.connection.rejectProposal()
                    }
                }
                Label { color: Colors.c("muted"); text: "Apply is one Undo step (Ctrl+Z)." }
            }

            Divider {}
            Heading { text: "Activity" }
            Label {
                visible: panel.connection.activity.length === 0
                color: Colors.c("muted")
                text: "What the AI reads and proposes is listed here."
            }
            Column {
                width: parent.width
                spacing: 6
                Repeater {
                    model: panel.connection.activity
                    Item {
                        id: entry
                        required property var modelData
                        width: content.width
                        height: entryText.height
                        Label { width: 44; color: Colors.c("muted"); text: entry.modelData.time }
                        Label { id: entryText; x: 44; width: parent.width - 44; text: entry.modelData.text }
                    }
                }
            }
        }
    }
    DmeScrollBar {
        flickable: scroller
        anchors { right: parent.right; rightMargin: 2; top: scroller.top; bottom: scroller.bottom }
    }
}
