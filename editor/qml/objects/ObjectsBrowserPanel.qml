import "../themes/fluent/Colors.js" as Colors
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../style"
import "../themes/tibia" as TibiaSkin

Panel {
    id: browserPanel
    property var backend
    property var owner
    /** Moves keyboard focus to the client ID search field. */
    function focusSearch() {
        searchField.focusEditor();
    }
    signal contextMenuRequested(real x, real y)
    signal attributesRequested
    signal assignRequested
    signal removeRequested
    function revealSelection() {
        const index = backend.visibleIndex();
        if (index >= 0)
            objects.positionViewAtIndex(index, GridView.Contain);
    }

    objectName: "objectsPanel"
    title: "Objects"
    ColumnLayout {
        anchors.fill: parent
        spacing: 8
        DmeComboBox {
            id: categoryPicker
            objectName: "objectCategory"
            Layout.fillWidth: true
            model: ["Items", "Outfits", "Effects", "Missiles"]
            currentIndex: backend.category
            onActivated: index => {
                owner.frame = 0;
                owner.pattern = index === 1 ? 2 : 0;
                backend.category = index;
                currentIndex = Qt.binding(() => backend.category);
            }
        }
        Label {
            text: "Filter:"
            color: Colors.c("muted")
        }
        DmeComboBox {
            id: emptyFilter
            objectName: "objectEmptyFilter"
            Layout.fillWidth: true
            model: ["All objects", "Hide objects without sprites"]
            currentIndex: owner.hideEmptyObjects ? 1 : 0
            onActivated: index => {
                owner.hideEmptyObjects = index === 1;
                owner.refreshFilter();
                currentIndex = Qt.binding(() => owner.hideEmptyObjects ? 1 : 0);
            }
        }
        DmeTextField {
            id: searchField
            objectName: "objectSearch"
            Layout.fillWidth: true
            placeholderText: owner.backend.category === 0 ? "Search: client/server ID, name or range…" : "Search: client ID or range…"
            text: owner.objectSearchQuery
            onTextChanged: if (text.trim() !== owner.objectSearchQuery)
                searchDelay.restart()
            Timer {
                id: searchDelay
                interval: 200
                onTriggered: {
                    owner.objectSearchQuery = searchField.text.trim();
                    owner.refreshFilter();
                }
            }
            Connections {
                target: owner
                function onObjectSearchQueryChanged() {
                    if (searchField.text.trim() !== owner.objectSearchQuery)
                        searchField.text = owner.objectSearchQuery;
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            Label {
                text: categoryPicker.currentText + " (" + backend.count + ")"
                font.bold: true
                color: Colors.c("text")
                Layout.fillWidth: true
            }
            Repeater {
                model: [["☰", "List"], ["▦", "Grid"]]
                Tool {
                    required property int index
                    required property var modelData
                    text: modelData[0]
                    tip: modelData[1]
                    implicitWidth: 28
                    padding: 2
                    checked: owner.browserMode === index
                    onClicked: owner.browserMode = index
                }
            }
            DmeSpinBox {
                id: cellSize
                objectName: "objectSize"
                from: 24
                to: 128
                value: 54
                Layout.preferredWidth: 96
            }
        }
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Grid {
                anchors {
                    left: parent.left
                    right: parent.right
                    top: parent.top
                    leftMargin: 3
                    rightMargin: 14
                }
                columns: Math.max(1, Math.floor(width / 58))
                spacing: 3
                visible: !backend.loaded
                Repeater {
                    model: 49
                    Rectangle {
                        width: Math.floor((parent.width - (parent.columns - 1) * parent.spacing) / parent.columns)
                        height: 56
                        color: Colors.c("surface")
                        border.color: index === 0 ? Colors.c("accent") : Colors.c("border")
                        radius: 2
                    }
                }
            }
            GridView {
                id: objects
                objectName: "objectsGrid"
                clip: true
                model: backend
                anchors {
                    fill: parent
                    leftMargin: 3
                }
                readonly property int scrollbarSpace: 18
                readonly property int actualColumns: owner.browserMode === 0 ? 1 : Math.max(1, Math.floor((width - scrollbarSpace) / (cellSize.value + 4)))
                cellWidth: owner.browserMode === 0 ? width - scrollbarSpace : Math.floor((width - scrollbarSpace) / actualColumns)
                cellHeight: cellSize.value + 20
                boundsBehavior: Flickable.StopAtBounds
                activeFocusOnTab: true
                /** Moves the selection by a number of visible objects and keeps it in view. */
                function stepSelection(offset) {
                    backend.step(offset);
                    browserPanel.revealSelection();
                    owner.frame = 0;
                    owner.pattern = backend.category === 1 ? 2 : 0;
                }
                Keys.onPressed: function (event) {
                    const page = actualColumns * Math.max(1, Math.floor(height / cellHeight));
                    const steps = {
                        [Qt.Key_Left]: -1,
                        [Qt.Key_Right]: 1,
                        [Qt.Key_Up]: -actualColumns,
                        [Qt.Key_Down]: actualColumns,
                        [Qt.Key_PageUp]: -page,
                        [Qt.Key_PageDown]: page,
                        [Qt.Key_Home]: -backend.count,
                        [Qt.Key_End]: backend.count
                    };
                    if (steps[event.key] !== undefined) {
                        stepSelection(steps[event.key]);
                        event.accepted = true;
                    } else if (event.key === Qt.Key_Delete && owner.objectEditable) {
                        browserPanel.removeRequested();
                        event.accepted = true;
                    } else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && owner.editable) {
                        browserPanel.attributesRequested();
                        event.accepted = true;
                    }
                }
                delegate: Rectangle {
                    required property int objectId
                    required property int sourceRow
                    required property string imageSource
                    required property string description
                    readonly property bool multiSelected: {
                        backend.selectionRevision;
                        return backend.isSelected(sourceRow);
                    }
                    readonly property bool pendingEdit: owner.pendingObjects[backend.category + ":" + objectId] === true
                    objectName: "objectCell" + objectId
                    width: objects.cellWidth - 3
                    height: objects.cellHeight - 3
                    clip: true
                    color: multiSelected ? Colors.c("selected") : mouse.containsMouse ? Colors.c("hover") : Colors.c("cell")
                    border.color: multiSelected ? Colors.c("selectedBorder") : Colors.c("cellBorder")
                    border.width: Colors.isTibia() ? 0 : multiSelected ? 2 : 1
                    radius: Colors.isTibia() ? 0 : 2
                    Loader {
                        anchors.fill: parent
                        active: Colors.isTibia()
                        sourceComponent: TibiaSkin.TibiaSlot {
                            selected: multiSelected
                            hovered: mouse.containsMouse
                        }
                    }
                    Image {
                        source: imageSource
                        smooth: false
                        width: cellSize.value
                        height: width
                        x: owner.browserMode === 0 ? 4 : Math.round((parent.width - width) / 2)
                        y: 3
                        fillMode: Image.PreserveAspectFit
                    }
                    Label {
                        text: objectId
                        color: Colors.c("text")
                        font.pixelSize: Colors.size(11)
                        x: owner.browserMode === 0 ? cellSize.value + 12 : 0
                        y: owner.browserMode === 0 ? 7 : parent.height - 18
                        width: owner.browserMode === 0 ? 80 : parent.width
                        horizontalAlignment: owner.browserMode === 0 ? Text.AlignLeft : Text.AlignHCenter
                    }
                    Label {
                        visible: owner.browserMode === 0
                        x: cellSize.value + 12
                        y: 25
                        text: description
                        font.pixelSize: 10
                        color: Colors.c("placeholder")
                    }
                    Rectangle {
                        objectName: "objectPendingMark"
                        visible: pendingEdit
                        anchors {
                            top: parent.top
                            right: parent.right
                            margins: 4
                        }
                        width: 8
                        height: 8
                        radius: 4
                        color: "#f0c070"
                        border.color: "#3a2a10"
                        ToolTip.visible: pendingMarkHover.hovered
                        ToolTip.text: "Unapplied changes"
                        HoverHandler {
                            id: pendingMarkHover
                        }
                    }
                    MouseArea {
                        id: mouse
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        onClicked: function (event) {
                            objects.forceActiveFocus();
                            if (event.button === Qt.RightButton) {
                                if (backend.isSelected(sourceRow))
                                    backend.activateSelected(sourceRow);
                                else
                                    backend.selected = sourceRow;
                                let point = mapToItem(owner.contentItem, event.x, event.y);
                                browserPanel.contextMenuRequested(point.x, point.y);
                            } else
                                backend.selectWithModifiers(sourceRow, event.modifiers);
                            owner.frame = 0;
                            owner.pattern = backend.category === 1 ? 2 : 0;
                        }
                        onDoubleClicked: function (event) {
                            if (event.button === Qt.LeftButton && owner.editable)
                                browserPanel.attributesRequested();
                        }
                    }
                }
            }
            DmeScrollBar {
                objectName: "objectsScrollBar"
                anchors {
                    right: parent.right
                    top: parent.top
                    bottom: parent.bottom
                }
                flickable: objects
            }
            Column {
                anchors.centerIn: parent
                spacing: 12
                visible: backend.loaded && backend.count === 0
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "No objects found"
                    font.pixelSize: 16
                    color: Colors.c("muted")
                }
                Label {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "Try another ID or disable the filter."
                    color: Colors.c("placeholder")
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 3
            Label {
                text: {
                    const activeId = owner.d.itemId ?? "-";
                    if (backend.selectedCount > 1)
                        return backend.selectedCount + " selected · active ID: " + activeId;
                    if (backend.selected >= 0 && backend.visibleIndex() >= 0)
                        return "Selected ID: " + activeId;
                    return "";
                }
                color: Colors.c("muted")
                font.pixelSize: Colors.size(11)
            }
            Item {
                Layout.fillWidth: true
            }
            Label {
                text: backend.count + " objects"
                color: Colors.c("muted")
                font.pixelSize: Colors.size(11)
            }
        }
    }
}
