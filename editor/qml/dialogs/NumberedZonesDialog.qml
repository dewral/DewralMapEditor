pragma ComponentBehavior: Bound
import QtQuick
import "../style"

DmeDialog {
    id: dialog
    objectName: "numberedZonesDialog"
    required property var mapView
    required property var mapReader
    property var results: []
    property string savedName: ""
    property bool showAllIds: true
    readonly property color fg: "#e0e0e0"
    readonly property color muted: "#b1b1b1"
    title: "Numbered zones"
    width: 580
    onAboutToShow: {
        zoneId.value = mapView.numberedZoneId;
        loadName();
        search();
    }
    function search() {
        results = mapView.findNumberedZoneAreas(allIds.checked ? 0 : zoneId.value, selectionOnly.checked);
        list.currentIndex = results.length ? 0 : -1;
        list.positionViewAtBeginning();
    }
    function loadName() {
        savedName = mapReader.zoneName(zoneId.value);
        zoneName.text = savedName;
    }
    function applyName() {
        if (rename.enabled && mapReader.setZoneName(zoneId.value, zoneName.text)) {
            loadName();
            search();
        }
    }
    function goToArea(area) {
        mapView.centerOnPosition(area.x, area.y, area.z);
        close();
    }
    function paint() {
        mapView.numberedZoneId = zoneId.value;
        mapView.eraseMode = false;
        mapView.selectionMode = false;
        mapView.activeZone = 64;
        mapView.showNumberedZones = true;
        close();
    }
    contentItem: Column {
        width: 540
        spacing: 12
        Text {
            text: dialog.mapReader.canaryFormat ? "Canary zones" : "RME-ZONES"
            color: dialog.fg
            font {
                pixelSize: 14
                bold: true
            }
        }
        DmeCheckBox {
            objectName: "zonesEnabled"
            text: "Save numbered zones in this map"
            checked: dialog.mapReader.numberedZonesEnabled
            onClicked: dialog.mapReader.numberedZonesEnabled = !checked
        }
        Text {
            width: parent.width
            text: dialog.mapReader.numberedZonesEnabled ? (dialog.mapReader.canaryFormat ? "Enabled for this Canary map." : "Enabled for this map. Your server must support the RME-ZONES extension.") : "Numbered zones are disabled and will not be written to the map file."
            color: "#dfa65a"
            font.pixelSize: 12
            wrapMode: Text.WordWrap
        }
        Row {
            spacing: 12
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "Zone ID"
                color: dialog.fg
            }
            DmeSpinBox {
                id: zoneId
                objectName: "zoneId"
                width: 125
                from: 0
                to: 65535
                value: 1
                onValueChanged: if (dialog.visible) {
                    dialog.loadName();
                    if (!dialog.showAllIds)
                        dialog.search();
                }
            }
            DmeButton {
                objectName: "paintZone"
                text: zoneId.value === 0 ? "Clear zones brush" : "Paint zone"
                width: 160
                variant: "primary"
                enabled: dialog.mapReader.numberedZonesEnabled
                onClicked: dialog.paint()
            }
        }
        Row {
            width: parent.width
            spacing: 12
            Text {
                id: nameLabel
                anchors.verticalCenter: parent.verticalCenter
                text: "Zone name"
                color: dialog.fg
            }
            DmeTextField {
                id: zoneName
                objectName: "zoneName"
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - nameLabel.width - rename.width - 2 * parent.spacing
                placeholderText: dialog.mapReader.canNameZones() ? "Optional name" : "Cannot read zone names"
                enabled: zoneId.value > 0 && dialog.mapReader.canNameZones()
                onAccepted: dialog.applyName()
            }
            DmeButton {
                id: rename
                objectName: "applyZoneName"
                text: "Apply name"
                width: 110
                enabled: zoneName.enabled && zoneName.text.trim() !== dialog.savedName
                onClicked: dialog.applyName()
            }
        }
        Text {
            width: parent.width
            text: "Paint adds this ID without replacing other zones. Ctrl + drag removes only this ID. ID 0 clears all zones on a tile."
            color: dialog.muted
            font.pixelSize: 12
            wrapMode: Text.WordWrap
        }
        DmeCheckBox {
            text: "Show numbered zones on the map"
            checked: dialog.mapView.showNumberedZones
            onClicked: dialog.mapView.showNumberedZones = !checked
        }
        Rectangle {
            width: parent.width
            height: 1
            color: "#414141"
        }
        Row {
            spacing: 12
            DmeCheckBox {
                id: allIds
                objectName: "allZoneIds"
                text: "All zone IDs"
                checked: dialog.showAllIds || zoneId.value === 0
                enabled: zoneId.value > 0
                anchors.verticalCenter: parent.verticalCenter
                onClicked: {
                    dialog.showAllIds = !dialog.showAllIds;
                    dialog.search();
                }
            }
            DmeCheckBox {
                id: selectionOnly
                objectName: "zonesSelectionOnly"
                text: "Selection only"
                onClicked: {
                    checked = !checked;
                    dialog.search();
                }
                anchors.verticalCenter: parent.verticalCenter
            }
            DmeButton {
                objectName: "findZones"
                text: "Find areas"
                width: 110
                onClicked: dialog.search()
            }
        }
        Text {
            width: parent.width
            text: dialog.results.length === 1 ? "1 area" : dialog.results.length + " areas"
            color: dialog.muted
            font.pixelSize: 12
        }
        Rectangle {
            width: parent.width
            height: 188
            color: "#1b1c1e"
            border.color: "#414141"
            radius: 4
            ListView {
                id: list
                objectName: "zoneAreas"
                anchors.fill: parent
                anchors.margins: 4
                clip: true
                model: dialog.results
                activeFocusOnTab: true
                keyNavigationEnabled: true
                Keys.onReturnPressed: if (currentIndex >= 0)
                    dialog.goToArea(dialog.results[currentIndex])
                Keys.onEnterPressed: if (currentIndex >= 0)
                    dialog.goToArea(dialog.results[currentIndex])
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    width: list.width - 10
                    height: 44
                    color: hover.containsMouse || (ListView.isCurrentItem && list.activeFocus) ? "#344752" : "transparent"
                    Column {
                        anchors {
                            left: parent.left
                            right: parent.right
                            margins: 8
                            verticalCenter: parent.verticalCenter
                        }
                        spacing: 2
                        Text {
                            width: parent.width
                            elide: Text.ElideRight
                            text: row.modelData.name
                            textFormat: Text.PlainText
                            color: dialog.fg
                            font {
                                pixelSize: 13
                                bold: true
                            }
                        }
                        Text {
                            text: "Floor " + row.modelData.z + "  ·  " + row.modelData.x + ", " + row.modelData.y + "  ·  " + row.modelData.tiles + (row.modelData.tiles === 1 ? " tile" : " tiles")
                            color: dialog.muted
                            font.pixelSize: 12
                        }
                    }
                    MouseArea {
                        id: hover
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: dialog.goToArea(row.modelData)
                    }
                }
                Text {
                    anchors.centerIn: parent
                    visible: list.count === 0
                    text: "No zone areas found"
                    color: dialog.muted
                    font.pixelSize: 12
                }
            }
            DmeScrollBar {
                anchors {
                    right: parent.right
                    top: parent.top
                    bottom: parent.bottom
                }
                flickable: list
            }
        }
        DmeButton {
            text: "Close"
            width: 100
            anchors.right: parent.right
            onClicked: dialog.close()
        }
    }
}
