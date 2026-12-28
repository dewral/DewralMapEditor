pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Tibia 1.0
import "../style"
import "../themes/fluent/Colors.js" as Colors

/** Turns the AI connection on and shows how to add DME to an AI app. */
DmeDialog {
    id: dialog
    objectName: "aiConnectDialog"
    title: "Connect AI"
    width: Math.min(600, Overlay.overlay ? Overlay.overlay.width - 32 : 600)

    readonly property var connection: Backend.aiConnection
    property int appIndex: 0
    property bool copied: false
    readonly property var apps: [
        { label: "Claude Code", setup: "claude-code", steps: "Run this once in a terminal:" },
        { label: "Claude Desktop", setup: "json", steps: "In Claude Desktop open Settings > Developer > Edit Config, add this to the file, then restart Claude Desktop:" },
        { label: "Codex", setup: "codex", steps: "Run this once in a terminal:" },
        { label: "Other", setup: "json", steps: "Any AI app that supports local MCP servers (stdio) can use this entry:" }
    ]
    readonly property var selectedApp: apps[appIndex]

    onOpened: copied = false
    onAppIndexChanged: copied = false

    component Label: Text {
        width: parent ? parent.width : implicitWidth
        color: Colors.c("text")
        wrapMode: Text.WordWrap
        textFormat: Text.PlainText
        font { family: Colors.family(); pixelSize: Colors.size(12) }
    }

    contentItem: Column {
        id: content
        spacing: 12

        DmeCheckBox {
            objectName: "aiConnectEnabled"
            text: "Let AI apps on this computer work with the open map"
            checked: dialog.connection.enabled
            onClicked: dialog.connection.enabled = !dialog.connection.enabled
        }
        Label {
            color: Colors.c("muted")
            text: "The parts of the map that the AI reads are sent to the company that runs it. The connection itself sends nothing over the network."
        }
        Rectangle { width: parent.width; height: 1; color: Colors.c("separator") }

        Flow {
            width: parent.width
            spacing: 6
            Repeater {
                model: dialog.apps
                DmeButton {
                    required property var modelData
                    required property int index
                    objectName: "aiConnectApp" + index
                    text: modelData.label
                    checked: dialog.appIndex === index
                    onClicked: dialog.appIndex = index
                }
            }
        }
        Label { text: dialog.selectedApp.steps }
        Rectangle {
            width: parent.width
            height: setupText.height + 20
            color: Colors.c("field")
            border.color: Colors.c("border")
            radius: Colors.isTibia() ? 0 : 4
            TextEdit {
                id: setupText
                objectName: "aiConnectSetup"
                x: 10
                y: 10
                width: parent.width - copyButton.width - 30
                text: dialog.connection.setupText(dialog.selectedApp.setup)
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.WrapAnywhere
                textFormat: TextEdit.PlainText
                color: Colors.c("text")
                selectionColor: Colors.c("accent")
                font { family: Qt.platform.os === "windows" ? "Consolas" : "monospace"; pixelSize: Colors.size(12) }
            }
            DmeButton {
                id: copyButton
                objectName: "aiConnectCopy"
                anchors { right: parent.right; rightMargin: 10; top: parent.top; topMargin: 6 }
                width: 70
                height: 26
                text: dialog.copied ? "Copied" : "Copy"
                onClicked: {
                    Backend.fileTools.setClipboard(setupText.text);
                    dialog.copied = true;
                }
            }
        }
        Label {
            color: Colors.c("muted")
            text: "Then select an area on the map and ask in your own words, for example: “Build a small cave with two rooms in my selection”."
        }
        Rectangle { width: parent.width; height: 1; color: Colors.c("separator") }

        Item {
            width: parent.width
            height: closeButton.height
            Label {
                objectName: "aiConnectStatus"
                anchors { left: parent.left; right: closeButton.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                color: dialog.connection.error ? "#F85149" : Colors.c("text")
                text: dialog.connection.error ? dialog.connection.error
                    : dialog.connection.connected ? dialog.connection.clientName + " is connected."
                    : dialog.connection.enabled ? "On. An AI app shows up here once it starts using DME."
                    : "Off. AI apps cannot see the map."
            }
            DmeButton {
                id: closeButton
                objectName: "aiConnectClose"
                anchors.right: parent.right
                width: 80
                text: "Close"
                onClicked: dialog.close()
            }
        }
    }
}
