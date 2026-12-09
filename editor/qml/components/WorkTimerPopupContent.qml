import QtQuick
import "../themes/tibia" as TibiaSkin
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Window
import QtQuick.Layouts
import Tibia 1.0
import "../style"
import "../dialogs"

Item {
    id: root
    objectName: "workTimerContent"
    component TimerLabel: Text {
        font.family: root.tibiaUi ? "Verdana" : "Segoe UI"
    }
    readonly property bool tibiaUi: Backend.uiTheme.style === "tibia-ui"
    property var timerService: Backend.workTimer
    property var activityService: Backend.activity
    property bool statusBarMode: false
    implicitWidth: statusBarMode ? 344 : 245
    implicitHeight: 30
    property color foreground: "#C9D1D9"
    property color accent: "#3FB950"
    property var selectedSession: null
    property string pendingTimerRemoval: ""
    property bool showTimerDetails: false
    readonly property color panelColor: tibiaUi ? "#3b3b3b" : "#202122"
    readonly property color cardColor: tibiaUi ? "#414141" : "#292b2d"
    readonly property color inputColor: tibiaUi ? "#363636" : "#202020"
    readonly property color hoverColor: tibiaUi ? "#505050" : "#303030"
    readonly property color borderColor: tibiaUi ? "#666666" : "#414447"
    readonly property color strongText: tibiaUi ? "#d5d5ce" : "#F0F0F0"
    readonly property color mutedText: tibiaUi ? "#a7a7a0" : "#9A9A9A"
    readonly property color subtleText: "#777777"
    readonly property color activeFill: "#414447"

    function durationFromText(value) {
        var parts = value.split(":");
        if (parts.length !== 3)
            return -1;
        var seconds = Number(parts[0]) * 3600 + Number(parts[1]) * 60 + Number(parts[2]);
        return isNaN(seconds) ? -1 : Math.max(0, Math.floor(seconds));
    }

    property Item anchorItem
    property var activityHost
    property bool historyPrepared: false
    property bool activityPrepared: false
    readonly property var popupWindow: anchorItem ? anchorItem.Window.window : root.Window.window
    function openFor(anchor) {
        panel.close();
        anchorItem = anchor;
        panel.parent = popupWindow ? popupWindow.contentItem : root;
        panel.open();
    }

    Popup {
        id: panel
        objectName: "workTimerPopup"
        width: Math.min(560, (root.popupWindow ? root.popupWindow.width : 584) - 24)
        height: Math.min(root.showTimerDetails || stack.currentIndex !== 0 ? 700 : (root.tibiaUi ? 402 : 454) + Math.min(3, Math.max(1, root.timerService.taskTimers.length)) * (root.tibiaUi ? 50 : 62), (root.popupWindow ? root.popupWindow.height : 724) - 24)
        margins: 12
        x: root.anchorItem ? Math.max(12, Math.min(root.anchorItem.mapToItem(panel.parent, 0, 0).x + root.anchorItem.width - width, (root.popupWindow ? root.popupWindow.width : 584) - width - 12)) : 12
        y: root.anchorItem ? Math.max(12, root.anchorItem.mapToItem(panel.parent, 0, 0).y - height - 8) : 12
        padding: 0
        modal: false
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Loader {
            objectName: "workTimerBackground"
            sourceComponent: root.tibiaUi ? classicFrame : modernFrame
            Component {
                id: classicFrame
                TibiaSkin.TibiaWindowFrame {
                    caption: stack.currentIndex === 0 ? "Work timer" : stack.currentIndex === 1 ? "History" : "My activity"
                    centerCaption: true
                    movable: false
                    onCloseRequested: panel.close()
                }
            }
            Component {
                id: modernFrame
                Rectangle {
                    color: root.panelColor
                    border.color: root.borderColor
                    border.width: 1
                    radius: 8
                }
            }
        }

        Column {
            anchors.fill: parent
            anchors.margins: root.tibiaUi ? 12 : 20
            anchors.topMargin: root.tibiaUi ? 25 : 20
            spacing: root.tibiaUi ? 10 : 14

            RowLayout {
                width: parent.width
                height: root.tibiaUi ? 28 : 34
                spacing: 8
                TimerLabel {
                    visible: !root.tibiaUi
                    text: "\uE916"
                    font.family: "Segoe Fluent Icons"
                    font.pixelSize: 22
                    color: root.accent
                }
                TimerLabel {
                    visible: !root.tibiaUi
                    Layout.fillWidth: true
                    text: stack.currentIndex === 0 ? "Work timer" : stack.currentIndex === 1 ? "History" : "My activity"
                    color: root.strongText
                    font.pixelSize: 20
                    font.weight: Font.DemiBold
                    elide: Text.ElideRight
                }
                DmeButton {
                    id: activityButton
                    objectName: "workTimerActivity"
                    Layout.preferredWidth: 96
                    Layout.preferredHeight: 30
                    text: stack.currentIndex === 2 ? "Timer" : "My activity"
                    onClicked: stack.currentIndex = stack.currentIndex === 2 ? 0 : 2
                }
                DmeButton {
                    id: historyButton
                    objectName: "workTimerHistory"
                    Layout.preferredWidth: 76
                    Layout.preferredHeight: 30
                    text: stack.currentIndex === 1 ? "Back" : "History"
                    onClicked: stack.currentIndex = stack.currentIndex === 1 ? 0 : 1
                }
                Item {
                    visible: root.tibiaUi
                    Layout.fillWidth: true
                }
                DmeButton {
                    visible: !root.tibiaUi
                    objectName: "workTimerClose"
                    Layout.preferredWidth: 28
                    Layout.preferredHeight: 30
                    text: "×"
                    onClicked: panel.close()
                }
            }

            TimerLabel {
                width: parent.width
                visible: text.length > 0
                text: root.timerService.errorString || (root.timerService.loading ? "Loading work history..." : "")
                color: root.timerService.errorString ? "#e68a8a" : root.mutedText
                wrapMode: Text.WordWrap
            }

            DmeButton {
                visible: root.timerService.ready === false && !root.timerService.loading
                text: "Retry loading history"
                onClicked: root.timerService.ensureLoaded()
            }
            StackLayout {
                id: stack
                width: parent.width
                height: parent.height - (root.tibiaUi ? 38 : 48)
                currentIndex: 0
                onCurrentIndexChanged: {
                    if (currentIndex === 1)
                        root.historyPrepared = true;
                    if (currentIndex === 2)
                        root.activityPrepared = true;
                }

                Item {
                    Flickable {
                        id: timerScroll
                        anchors {
                            fill: parent
                            rightMargin: 12
                        }
                        contentWidth: width
                        contentHeight: timerContent.height
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds

                        Column {
                            id: timerContent
                            width: timerScroll.width
                            spacing: 10
                            WorkTimerTaskPanel {
                                id: taskDashboard
                                width: parent.width
                                timerService: root.timerService
                                canStart: typeof Backend.docMgr.currentDocumentId === "string" && Backend.docMgr.currentDocumentId.length > 0
                                note: noteField.text
                                detailsExpanded: root.showTimerDetails
                                panelColor: root.panelColor
                                cardColor: root.cardColor
                                borderColor: root.borderColor
                                foreground: root.strongText
                                muted: root.mutedText
                                accent: root.accent
                                onDetailsRequested: root.showTimerDetails = !root.showTimerDetails
                                onRemoveRequested: task => {
                                    root.pendingTimerRemoval = task;
                                    removeTimerConfirm.open();
                                }
                                onIconRequested: (task, icon) => {
                                    if (iconHost.ensureLoaded()) {
                                        iconHost.item.task = task;
                                        iconHost.item.currentIcon = icon;
                                        iconHost.item.open();
                                    }
                                }
                            }
                            Row {
                                visible: root.showTimerDetails
                                spacing: 8
                                DmeCheckBox {
                                    text: "Session checkpoints"
                                    checked: root.timerService.checkpointEnabled
                                    onClicked: root.timerService.checkpointEnabled = !checked
                                }
                                TimerLabel {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "Break reminder"
                                    color: root.mutedText
                                    font.pixelSize: 11
                                }
                                DmeSpinBox {
                                    width: 70
                                    from: 0
                                    to: 480
                                    value: root.timerService.breakReminderMinutes
                                    onValueModified: root.timerService.breakReminderMinutes = value
                                }
                                TimerLabel {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "min"
                                    color: root.mutedText
                                    font.pixelSize: 11
                                }
                            }
                            DmeTextField {
                                id: noteField
                                width: parent.width
                                visible: root.showTimerDetails && root.timerService.active
                                placeholderText: "Optional session note"
                            }
                            TimerLabel {
                                visible: root.showTimerDetails
                                text: "SESSION SUMMARY"
                                color: root.mutedText
                                font.pixelSize: 10
                                font.bold: true
                                font.letterSpacing: 0.6
                            }
                            DmePanel {
                                visible: root.showTimerDetails
                                width: parent.width
                                height: 82
                                Grid {
                                    anchors {
                                        fill: parent
                                        margins: 9
                                    }
                                    columns: 2
                                    columnSpacing: 42
                                    rowSpacing: 7
                                    TimerLabel {
                                        text: "Today   " + root.timerService.todayText
                                        color: root.foreground
                                        font.pixelSize: 11
                                    }
                                    TimerLabel {
                                        text: "This week   " + root.timerService.weekText
                                        color: root.foreground
                                        font.pixelSize: 11
                                    }
                                    TimerLabel {
                                        text: "This map   " + root.timerService.currentMapText
                                        color: root.foreground
                                        font.pixelSize: 11
                                    }
                                    TimerLabel {
                                        text: "Total   " + root.timerService.totalText
                                        color: root.foreground
                                        font.pixelSize: 11
                                    }
                                    TimerLabel {
                                        text: "Operations   " + root.timerService.operationCount
                                        color: root.mutedText
                                        font.pixelSize: 10
                                    }
                                    TimerLabel {
                                        text: "Changed tiles   " + root.timerService.changedTileCount
                                        color: root.mutedText
                                        font.pixelSize: 10
                                    }
                                }
                            }
                            Row {
                                visible: root.showTimerDetails
                                spacing: 8
                                DmeCheckBox {
                                    text: "Idle-Pause"
                                    checked: root.timerService.idlePauseMinutes > 0
                                    onClicked: root.timerService.idlePauseMinutes = checked ? 0 : 15
                                }
                                DmeSpinBox {
                                    width: 70
                                    from: 0
                                    to: 120
                                    value: root.timerService.idlePauseMinutes
                                    onValueModified: root.timerService.idlePauseMinutes = value
                                }
                                TimerLabel {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "min"
                                    color: root.mutedText
                                    font.pixelSize: 11
                                }
                            }
                            Item {
                                width: 1
                                height: 2
                            }
                        }
                    }

                    DmeScrollBar {
                        anchors {
                            right: parent.right
                            top: parent.top
                            bottom: parent.bottom
                        }
                        flickable: timerScroll
                    }
                }

                Loader {
                    active: root.historyPrepared
                    sourceComponent: Column {
                        spacing: 8
                        ListView {
                            id: historyList
                            objectName: "workTimerHistoryList"
                            width: parent.width
                            height: root.selectedSession ? 280 : 390
                            clip: true
                            model: stack.currentIndex === 1 ? root.timerService.historyModel : null
                            delegate: Rectangle {
                                id: historyRow
                                required property var modelData
                                required property int index
                                width: historyList.width
                                height: 58
                                radius: 0
                                color: historyMouse.containsMouse ? root.hoverColor : (index % 2 ? root.panelColor : root.cardColor)
                                border.width: 1
                                border.color: root.borderColor
                                Column {
                                    anchors {
                                        fill: parent
                                        margins: 7
                                    }
                                    TimerLabel {
                                        width: parent.width
                                        text: modelData.task + "  ·  " + root.timerService.formatDuration(modelData.durationSeconds)
                                        color: root.strongText
                                        font.pixelSize: 12
                                        elide: Text.ElideRight
                                    }
                                    TimerLabel {
                                        width: parent.width
                                        text: modelData.mapName + "  |  " + modelData.startedAt + "  |  " + modelData.changedTiles + " tiles"
                                        color: root.mutedText
                                        font.pixelSize: 10
                                        elide: Text.ElideRight
                                    }
                                }
                                MouseArea {
                                    id: historyMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        root.selectedSession = modelData;
                                        editTask.text = modelData.task;
                                        editNote.text = modelData.note || "";
                                        editDuration.text = modelData.durationText;
                                    }
                                }
                            }
                            ScrollBar.vertical: ScrollBar {
                                policy: ScrollBar.AsNeeded
                            }
                        }
                        Column {
                            width: parent.width
                            visible: root.selectedSession !== null
                            spacing: 5
                            Row {
                                spacing: 6
                                DmeTextField {
                                    id: editTask
                                    width: 190
                                    placeholderText: "Task"
                                }
                                DmeTextField {
                                    id: editDuration
                                    width: 105
                                    placeholderText: "HH:MM:SS"
                                }
                            }
                            DmeTextField {
                                id: editNote
                                width: parent.width
                                placeholderText: "Note"
                            }
                            Row {
                                spacing: 6
                                DmeButton {
                                    text: "Save changes"
                                    onClicked: {
                                        var seconds = root.durationFromText(editDuration.text);
                                        if (seconds >= 0 && root.timerService.updateSession(root.selectedSession.id, editTask.text, editNote.text, seconds))
                                            root.selectedSession = null;
                                    }
                                }
                                DmeButton {
                                    text: "Delete"
                                    onClicked: {
                                        root.timerService.removeSession(root.selectedSession.id);
                                        root.selectedSession = null;
                                    }
                                }
                                DmeButton {
                                    text: "Cancel"
                                    onClicked: root.selectedSession = null
                                }
                            }
                        }
                        Row {
                            spacing: 8
                            DmeButton {
                                text: "Export CSV"
                                onClicked: if (csvDialog.ensureLoaded())
                                    csvDialog.item.open()
                            }
                            DmeButton {
                                text: "Export JSON"
                                onClicked: if (jsonDialog.ensureLoaded())
                                    jsonDialog.item.open()
                            }
                        }
                    }
                }
                Loader {
                    active: root.activityPrepared
                    sourceComponent: Flickable {
                        contentWidth: width
                        contentHeight: personalActivity.implicitHeight
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        WorkActivityPanel {
                            id: personalActivity
                            width: parent.width
                            service: root.activityService
                            foreground: root.strongText
                            muted: root.mutedText
                            accent: root.accent
                            cardColor: root.cardColor
                            borderColor: root.borderColor
                            onAccountRequested: {
                                if (root.activityHost && root.activityHost.ensureLoaded())
                                    root.activityHost.item.open();
                            }
                        }
                        ScrollBar.vertical: ScrollBar {
                            policy: ScrollBar.AsNeeded
                        }
                    }
                }
            }
        }
    }
    LazyToolHost {
        id: iconHost
        toolSource: Qt.resolvedUrl("TaskIconPicker.qml")
        initialProperties: ({
                parent: panel.contentItem,
                timerService: root.timerService,
                panelColor: root.panelColor,
                cardColor: root.cardColor,
                borderColor: root.borderColor,
                foreground: root.strongText,
                muted: root.mutedText,
                accent: root.accent
            })
    }
    Connections {
        target: iconHost.item
        function onDraftSelected(icon) {
            taskDashboard.chooseDraftIcon(icon);
        }
    }

    DmeConfirmDialog {
        id: removeTimerConfirm
        title: "Delete timer"
        message: "Delete timer \"" + root.pendingTimerRemoval + "\", including its current run and recorded sessions?"
        onAccepted: {
            root.timerService.removeTaskTimer(root.pendingTimerRemoval);
            root.pendingTimerRemoval = "";
        }
    }

    LazyToolHost {
        id: csvDialog
        toolSource: Qt.resolvedUrl("WorkTimerExportDialog.qml")
        initialProperties: ({
                timerService: root.timerService,
                csv: true
            })
    }
    LazyToolHost {
        id: jsonDialog
        toolSource: Qt.resolvedUrl("WorkTimerExportDialog.qml")
        initialProperties: ({
                timerService: root.timerService,
                csv: false
            })
    }
}
