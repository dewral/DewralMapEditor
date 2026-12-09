import "../themes/fluent/Colors.js" as Colors
import "../themes/tibia" as TibiaSkin
import QtQuick
import QtQuick.Controls

/**
 * Titled panel of the object workspace. Fluent draws a rounded surface with a
 * caption row; Tibia-UI uses the client menubox and its 17px panel caption,
 * like the map palette.
 */
Rectangle {
    id: root
    property string title: ""
    default property alias contents: body.data
    readonly property bool tibiaUi: Colors.isTibia()
    readonly property int captionHeight: tibiaUi ? 17 : 30
    color: Colors.c("surface")
    border.color: Colors.c("border")
    radius: tibiaUi ? 0 : 6
    TibiaSkin.TibiaSkin {
        anchors.fill: parent
    }
    TibiaSkin.TibiaPanelHeader {
        visible: root.tibiaUi
        anchors {
            left: parent.left
            right: parent.right
            top: parent.top
        }
        captionHeight: root.captionHeight
        caption: root.title
        centerCaption: true
        movable: false
        showCloseButton: false
    }
    Item {
        visible: !root.tibiaUi
        anchors {
            left: parent.left
            right: parent.right
            top: parent.top
            margins: 1
        }
        height: root.captionHeight
        Label {
            anchors {
                left: parent.left
                leftMargin: 10
                verticalCenter: parent.verticalCenter
            }
            text: root.title
            font.bold: true
            font.family: Colors.family()
            font.pixelSize: Colors.size(12)
            color: Colors.c("heading")
        }
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Colors.c("border")
        }
    }
    Item {
        id: body
        anchors {
            fill: parent
            topMargin: root.captionHeight + 6
            leftMargin: 8
            rightMargin: 8
            bottomMargin: 8
        }
    }
}
