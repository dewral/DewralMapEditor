import "../themes/fluent/Colors.js" as Colors
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../style"

/** Picks one of the 216 client palette colors for light or minimap color. */
DmeDialog {
    id: picker
    property var owner
    property string field: ""
    property int selectedIndex: 0
    title: field === "lightColor" ? "Light color" : "Minimap color"
    width: 410
    contentItem: ColumnLayout {
        spacing: 10
        Label {
            text: "Choose a client palette color (0–215):"
            color: Colors.c("muted")
        }
        GridView {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: 360
            Layout.preferredHeight: 240
            cellWidth: 20
            cellHeight: 20
            model: 216
            interactive: false
            clip: true
            delegate: Rectangle {
                required property int index
                width: 18
                height: 18
                color: picker.owner.paletteColor(index)
                border.width: picker.selectedIndex === index ? 2 : 1
                border.color: picker.selectedIndex === index ? Colors.c("selectedBorder") : Colors.c("cellBorder")
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: picker.selectedIndex = index
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Rectangle {
                implicitWidth: 24
                implicitHeight: 20
                color: picker.owner.paletteColor(picker.selectedIndex)
                border.color: Colors.c("border")
            }
            Label {
                text: "Color index: " + picker.selectedIndex
                color: Colors.c("text")
            }
            Item {
                Layout.fillWidth: true
            }
            DmeButton {
                text: "OK"
                variant: "primary"
                onClicked: {
                    picker.owner.edit(picker.field, picker.selectedIndex);
                    picker.close();
                }
            }
            DmeButton {
                text: "Cancel"
                onClicked: picker.close()
            }
        }
    }
}
