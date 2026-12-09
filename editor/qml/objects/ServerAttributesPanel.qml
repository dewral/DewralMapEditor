import "../themes/fluent/Colors.js" as Colors
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../style"

/**
 * items.otb attributes of the selected item, edited through the owning
 * inspector's server draft. Uses the themed Dme* controls so Fluent and
 * Tibia-UI draw it like the rest of the editor.
 */
ColumnLayout {
    id: panel
    required property var editor
    property bool advancedVisible: false
    readonly property var draft: editor.serverDraft
    spacing: 6

    component ServerFlag: DmeCheckBox {
        required property string field
        objectName: "serverFlag_" + field
        Layout.fillWidth: true
        implicitHeight: 22
        checked: Boolean(panel.draft[field])
        onClicked: panel.editor.editServer(field, !checked)
    }
    component Caption: Label {
        Layout.preferredWidth: 130
        color: Colors.c("muted")
        elide: Text.ElideRight
    }
    component SectionTitle: Label {
        Layout.fillWidth: true
        Layout.topMargin: 6
        font.bold: true
        color: Colors.c("heading")
        bottomPadding: 3
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: Colors.c("separator")
        }
    }
    /** Text bound to a server field; the binding is restored after each edit. */
    component ServerText: DmeTextField {
        id: serverText
        required property string field
        Layout.fillWidth: true
        text: String(panel.draft[field] || "")
        onTextChanged: {
            if (text === String(panel.draft[field] || ""))
                return;
            panel.editor.editServer(field, text);
            text = Qt.binding(() => String(panel.draft[serverText.field] || ""));
        }
    }

    SectionTitle {
        text: "Flags"
    }
    GridLayout {
        Layout.fillWidth: true
        columns: 2
        columnSpacing: 10
        rowSpacing: 0
        Repeater {
            model: [
                ["Unpassable", "unpassable"],
                ["Movable", "moveable"],
                ["Block Missiles", "blockMissiles"],
                ["Block Pathfinder", "blockPathfinder"],
                ["Pickupable", "pickupable"],
                ["Stackable", "stackable"],
                ["Force Use", "forceUse"],
                ["Multi Use", "useable"],
                ["Rotatable", "rotatable"],
                ["Hangable", "hangable"],
                ["Hook South", "hookSouth"],
                ["Hook East", "hookEast"],
                ["Has Elevation", "hasElevation"],
                ["Ignore Look", "ignoreLook"],
                ["Readable", "readable"],
                ["Full Ground", "fullGround"]
            ]
            ServerFlag {
                required property var modelData
                text: modelData[0]
                field: modelData[1]
            }
        }
    }

    SectionTitle {
        text: "Attributes"
    }
    GridLayout {
        Layout.fillWidth: true
        columns: 2
        columnSpacing: 10
        rowSpacing: 4
        Repeater {
            model: [
                ["Ground speed", "speed", 65535],
                ["Minimap color", "minimapColor", 65535],
                ["Light level", "lightLevel", 255],
                ["Light color", "lightColor", 255],
                ["Ware ID", "wareId", 65535],
                ["Read length", "maxReadLength", 65535],
                ["Read / write length", "maxReadWriteLength", 65535]
            ]
            delegate: RowLayout {
                id: valueRow
                required property var modelData
                Layout.columnSpan: 2
                Layout.fillWidth: true
                spacing: 10
                Caption {
                    text: valueRow.modelData[0]
                }
                DmeSpinBox {
                    objectName: "serverValue_" + valueRow.modelData[1]
                    Layout.preferredWidth: 120
                    from: 0
                    to: valueRow.modelData[2]
                    value: Number(panel.draft[valueRow.modelData[1]] || 0)
                    onValueModified: {
                        panel.editor.editServer(valueRow.modelData[1], value);
                        value = Qt.binding(() => Number(panel.draft[valueRow.modelData[1]] || 0));
                    }
                }
                Item {
                    Layout.fillWidth: true
                }
            }
        }
        Caption {
            text: "Stack order"
        }
        DmeComboBox {
            objectName: "serverStackOrder"
            Layout.fillWidth: true
            model: ["None", "Border", "Bottom", "Top"]
            currentIndex: Number(panel.draft.stackOrder || 0)
            onActivated: index => {
                panel.editor.editServer("stackOrder", index);
                panel.editor.editServer("alwaysOnTop", index !== 0);
                currentIndex = Qt.binding(() => Number(panel.draft.stackOrder || 0));
            }
        }
        Caption {
            text: "Name"
        }
        ServerText {
            objectName: "serverItemName"
            field: "name"
        }
        Caption {
            text: "Type"
        }
        DmeComboBox {
            objectName: "serverItemType"
            Layout.fillWidth: true
            model: ["None", "Ground", "Container", "Weapon", "Ammunition", "Armor", "Changes", "Teleport", "Magic Field", "Writeable", "Key", "Splash", "Fluid", "Door", "Deprecated", "Podium"]
            currentIndex: Number(panel.draft.groupId || 0)
            onActivated: index => {
                panel.editor.editServer("groupId", index);
                currentIndex = Qt.binding(() => Number(panel.draft.groupId || 0));
            }
        }
    }

    DmeCheckBox {
        Layout.topMargin: 6
        text: "Identity and additional flags"
        checked: panel.advancedVisible
        onClicked: panel.advancedVisible = !panel.advancedVisible
    }
    GridLayout {
        visible: panel.advancedVisible
        Layout.fillWidth: true
        columns: 2
        columnSpacing: 10
        rowSpacing: 4
        Repeater {
            model: [["Server ID", "serverId", 1], ["Client ID", "clientId", 100]]
            delegate: RowLayout {
                id: identityRow
                required property var modelData
                Layout.columnSpan: 2
                spacing: 10
                Caption {
                    text: identityRow.modelData[0]
                }
                DmeSpinBox {
                    Layout.preferredWidth: 120
                    from: identityRow.modelData[2]
                    to: 65535
                    value: Number(panel.draft[identityRow.modelData[1]] || identityRow.modelData[2])
                    onValueModified: {
                        panel.editor.editServer(identityRow.modelData[1], value);
                        value = Qt.binding(() => Number(panel.draft[identityRow.modelData[1]] || identityRow.modelData[2]));
                    }
                }
            }
        }
        Caption {
            text: "Description"
        }
        ServerText {
            field: "description"
        }
        Repeater {
            model: [["Distance read", "allowDistRead"], ["Client duration", "clientDuration"], ["Client charges", "clientCharges"], ["Animation", "animation"]]
            ServerFlag {
                required property var modelData
                text: modelData[0]
                field: modelData[1]
            }
        }
    }
}
