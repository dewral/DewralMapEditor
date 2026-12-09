import "../themes/fluent/Colors.js" as Colors
import "../themes/tibia" as TibiaSkin
import QtQuick
import QtQuick.Controls

/**
 * Compact button of the object workspace, drawn like DmeButton: theme colors
 * in Fluent and the client's grey button slices in Tibia-UI. `accent` marks
 * the primary action, `checked` a selected tab or toggle.
 */
Button {
    id: root
    property string tip: ""
    property bool accent: false
    readonly property bool tibiaUi: Colors.isTibia()
    implicitWidth: Math.max(32, contentItem.implicitWidth + 18)
    implicitHeight: tibiaUi ? 22 : 30
    hoverEnabled: true
    padding: 5
    font.family: Colors.family()
    font.pixelSize: Colors.size(12)
    font.bold: Colors.bold()
    background: Item {
        opacity: root.enabled ? 1 : 0.5
        Rectangle {
            anchors.fill: parent
            visible: !root.tibiaUi
            radius: 4
            color: {
                if (root.checked)
                    return Colors.c(root.hovered ? "selectedHover" : "selected");
                if (root.accent) {
                    if (root.down)
                        return Qt.darker(Colors.c("accent"), 1.2);
                    return root.hovered ? Qt.lighter(Colors.c("accent"), 1.15) : Colors.c("accent");
                }
                if (root.down)
                    return Colors.c("pressed");
                return Colors.c(root.hovered ? "hover" : "button");
            }
            border.width: 1
            border.color: root.checked || root.accent ? Colors.c("selectedBorder") : Colors.c("border")
        }
        TibiaSkin.TibiaSkin {
            anchors.fill: parent
            kind: "button"
            pressed: root.down
            hovered: root.hovered
            selected: root.checked
        }
        Rectangle {
            visible: root.tibiaUi && (root.checked || root.accent)
            anchors {
                left: parent.left
                right: parent.right
                bottom: parent.bottom
                margins: 2
            }
            height: 2
            color: Colors.c("accent")
        }
    }
    contentItem: Text {
        text: root.text
        font: root.font
        renderType: Text.NativeRendering
        color: !root.enabled ? Colors.c("placeholder") : root.accent && !root.tibiaUi && !root.checked ? "#101b23" : Colors.c("buttonText")
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        topPadding: root.tibiaUi && (root.down || root.checked) ? 1 : 0
    }
    ToolTip.visible: hovered && tip.length > 0
    ToolTip.text: tip
    ToolTip.delay: 650
}
