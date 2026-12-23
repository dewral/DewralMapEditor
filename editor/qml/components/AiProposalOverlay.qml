pragma ComponentBehavior: Bound
import QtQuick
import Tibia 1.0
import "../style"
import "../themes/fluent/Colors.js" as Colors

/** Marks the area open to the AI on the map and offers the waiting proposal for a decision. */
Item {
    id: overlay
    objectName: "aiProposalOverlay"
    required property var mapView
    readonly property var connection: Backend.aiConnection
    readonly property var proposal: connection.proposal
    readonly property bool waiting: proposal.tiles > 0
    readonly property var editArea: connection.editArea
    readonly property bool showsEditArea: !waiting && connection.enabled && connection.selectionOnly
        && connection.mode !== "read" && editArea.tiles > 0 && editArea.tiles === editArea.width * editArea.height
    readonly property var outlinedArea: waiting ? proposal : showsEditArea ? editArea : null
    readonly property var outlinedFloors: waiting ? proposal.floors : !showsEditArea ? []
        : connection.allFloors ? Array.from({ length: 16 }, (_, floor) => floor) : [editArea.z]
    signal applyFailed(string message)

    function floorText() {
        const floors = proposal.floors || [];
        return (floors.length > 1 ? "floors " : "floor ") + floors.join(", ");
    }
    function apply() {
        const error = connection.applyProposal();
        if (error) applyFailed(error);
    }

    onOutlinedAreaChanged: outline.requestPaint()
    onOutlinedFloorsChanged: outline.requestPaint()

    Canvas {
        id: outline
        anchors.fill: parent
        visible: overlay.outlinedArea !== null
        property real originX: overlay.mapView.renderOriginX()
        property real originY: overlay.mapView.renderOriginY()
        onVisibleChanged: requestPaint()
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d");
            ctx.clearRect(0, 0, width, height);
            const area = overlay.outlinedArea;
            if (!area || overlay.outlinedFloors.indexOf(overlay.mapView.floor) < 0) return;
            const size = overlay.mapView.tileSize;
            const x = (area.x - originX) * size,
                y = (area.y - originY) * size;
            ctx.setLineDash([]);
            ctx.lineWidth = 3;
            ctx.strokeStyle = "rgba(12,24,30,0.65)";
            ctx.strokeRect(x, y, area.width * size, area.height * size);
            ctx.setLineDash([6, 4]);
            ctx.lineWidth = 1.5;
            ctx.strokeStyle = Colors.c("accent");
            ctx.strokeRect(x, y, area.width * size, area.height * size);
        }
        Connections {
            target: overlay.mapView
            function onContentUpdated() {
                const x = overlay.mapView.renderOriginX(),
                    y = overlay.mapView.renderOriginY();
                if (x === outline.originX && y === outline.originY) return;
                outline.originX = x;
                outline.originY = y;
                outline.requestPaint();
            }
            function onTileSizeChanged() { outline.requestPaint(); }
            function onFloorChanged() { outline.requestPaint(); }
        }
    }

    Rectangle {
        id: bar
        objectName: "aiProposalBar"
        visible: overlay.waiting
        readonly property real textWidth: Math.max(title.implicitWidth, details.implicitWidth)
        readonly property real buttonsWidth: 256
        readonly property bool stacked: overlay.width < textWidth + buttonsWidth + 60
        anchors.horizontalCenter: parent.horizontalCenter
        y: 12
        width: stacked ? Math.min(Math.max(textWidth, buttonsWidth) + 24, overlay.width - 8)
                       : textWidth + buttonsWidth + 40
        height: stacked ? labels.height + buttons.height + 26 : Math.max(labels.height, buttons.height) + 20
        radius: Colors.isTibia() ? 0 : 6
        color: Colors.c("popup")
        border.color: Colors.c("border")

        // Keeps clicks between the buttons away from the map.
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; hoverEnabled: true; onWheel: wheel => wheel.accepted = true }

        Column {
            id: labels
            x: 12
            y: 10
            width: bar.stacked ? bar.width - 24 : bar.textWidth
            spacing: 2
            Text {
                id: title
                text: "AI proposal"
                color: Colors.c("heading")
                font { family: Colors.family(); pixelSize: Colors.size(13); bold: true }
            }
            Text {
                id: details
                width: parent.width
                wrapMode: Text.WordWrap
                text: overlay.waiting
                      ? overlay.proposal.tiles + " tiles, " + overlay.floorText() + ". " + (overlay.connection.proposalShown ? "Not on the map yet." : "Showing the current map.")
                      : ""
                color: Colors.c("muted")
                font { family: Colors.family(); pixelSize: Colors.size(12) }
            }
        }
        Flow {
            id: buttons
            width: Math.min(bar.buttonsWidth, bar.width - 24)
            x: bar.stacked ? 12 : bar.width - width - 12
            y: bar.stacked ? labels.y + labels.height + 6 : (bar.height - height) / 2
            spacing: 6
            DmeButton {
                objectName: "aiProposalCompare"
                text: overlay.connection.proposalShown ? "Show before" : "Show after"
                width: 100
                onClicked: overlay.connection.proposalShown = !overlay.connection.proposalShown
            }
            DmeButton {
                objectName: "aiProposalReject"
                text: "Reject"
                width: 72
                onClicked: overlay.connection.rejectProposal()
            }
            DmeButton {
                objectName: "aiProposalApply"
                text: "Apply"
                variant: "primary"
                width: 72
                onClicked: overlay.apply()
            }
        }
    }
}
