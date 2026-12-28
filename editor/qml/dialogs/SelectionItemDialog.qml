import Tibia 1.0
import QtQuick
import QtQuick.Controls
import "../style"

DmeDialog {
    id: root

    property string mode: "find"
    property string scope: "selection"
    property var mapCtrl: null
    property int defaultFrom: (mapCtrl && mapCtrl.brushServerId > 0) ? mapCtrl.brushServerId : 100
    property string resultText: ""
    property int selectedRule: -1
    property string pickerTarget: "from"
    property int pickerRowIndex: -1
    property string filterText: ""
    property int pendingChangeCount: 0

    readonly property string scopeLabel: scope === "map" ? "map" : "selection"
    readonly property bool selectionBatchMode: mode === "replace" && scope === "selection"

    title: (mode === "find" ? "Find Item" : mode === "remove" ? "Remove Item" : "Replace Items")
           + (scope === "map" ? " (entire map)" : " on selection")
    width: selectionBatchMode ? 680 : (mode === "replace" ? 620 : 340)
    height: selectionBatchMode ? 560 : (mode === "replace" ? 520 : 170)
    modal: false
    dim: false

    function openItemPicker(target) {
        pickerRowIndex = -1;
        pickerTarget = target;
        itemPicker.openFor(target === "from" ? fromField.value : toField.value);
    }

    function openRowItemPicker(rowIndex) {
        if (rowIndex < 0 || rowIndex >= selectionItemsModel.count)
            return;
        var row = selectionItemsModel.get(rowIndex);
        pickerRowIndex = rowIndex;
        itemPicker.openFor(row.toId > 0 ? row.toId : row.fromId);
    }

    function parseTargetId(rawText, fromId) {
        var trimmed = (rawText || "").trim();
        if (!/^\d+$/.test(trimmed))
            return 0;
        var parsed = parseInt(trimmed, 10);
        if (isNaN(parsed) || parsed <= 0 || parsed > 65535 || parsed === fromId)
            return 0;
        return parsed;
    }

    function recalculatePendingChanges() {
        var changed = 0;
        for (var i = 0; i < selectionItemsModel.count; ++i) {
            var row = selectionItemsModel.get(i);
            if (row.toId > 0 && row.toId !== row.fromId)
                changed += 1;
        }
        pendingChangeCount = changed;
    }

    function updateRowTarget(rowIndex, rawText) {
        if (rowIndex < 0 || rowIndex >= selectionItemsModel.count)
            return;
        var row = selectionItemsModel.get(rowIndex);
        var textValue = rawText === undefined || rawText === null ? "" : String(rawText);
        var nextId = parseTargetId(textValue, row.fromId);
        selectionItemsModel.setProperty(rowIndex, "toIdText", textValue);
        selectionItemsModel.setProperty(rowIndex, "toId", nextId);
        selectionItemsModel.setProperty(rowIndex, "toName", nextId > 0 ? itemName(nextId) : "");
        selectionItemsModel.setProperty(rowIndex, "toIcon", nextId > 0 ? itemIcon(nextId) : "");
        recalculatePendingChanges();
    }

    function matchesFilter(fromId, fromName, toId, toName) {
        var query = filterText.trim().toLowerCase();
        if (query.length === 0)
            return true;
        if (String(fromId).indexOf(query) >= 0)
            return true;
        if (fromName && fromName.toLowerCase().indexOf(query) >= 0)
            return true;
        if (toId > 0 && String(toId).indexOf(query) >= 0)
            return true;
        if (toName && toName.toLowerCase().indexOf(query) >= 0)
            return true;
        return false;
    }

    function refreshSelectionItems() {
        selectionItemsModel.clear();
        pendingChangeCount = 0;
        if (!mapCtrl || typeof mapCtrl.selectionItemSummary !== "function")
            return;
        var summary = mapCtrl.selectionItemSummary();
        if (!summary)
            return;
        for (var i = 0; i < summary.length; ++i) {
            var entry = summary[i];
            var sid = entry.serverId || 0;
            if (sid <= 0)
                continue;
            selectionItemsModel.append({
                "fromId": sid,
                "count": entry.count || 0,
                "fromName": itemName(sid),
                "fromIcon": itemIcon(sid),
                "toIdText": "",
                "toId": 0,
                "toName": "",
                "toIcon": ""
            });
        }
    }

    function resetSelectionTargets() {
        for (var i = 0; i < selectionItemsModel.count; ++i) {
            selectionItemsModel.setProperty(i, "toIdText", "");
            selectionItemsModel.setProperty(i, "toId", 0);
            selectionItemsModel.setProperty(i, "toName", "");
            selectionItemsModel.setProperty(i, "toIcon", "");
        }
        pendingChangeCount = 0;
    }

    function applySelectionBatch() {
        if (!mapCtrl || selectionItemsModel.count === 0)
            return;
        var rules = [];
        for (var i = 0; i < selectionItemsModel.count; ++i) {
            var row = selectionItemsModel.get(i);
            if (row.toId > 0 && row.toId !== row.fromId) {
                rules.push({
                    "fromId": row.fromId,
                    "toId": row.toId
                });
            }
        }
        if (rules.length === 0)
            return;

        var total = 0;
        if (typeof mapCtrl.replaceItemsBatchOnSelection === "function") {
            total = mapCtrl.replaceItemsBatchOnSelection(rules);
        } else {
            for (var j = 0; j < rules.length; ++j)
                total += mapCtrl.replaceItemsOnSelection(rules[j].fromId, rules[j].toId);
        }
        resultText = total > 0
                ? ("Replaced: " + total + " item" + (total === 1 ? "" : "s"))
                : "No matching items replaced";
        refreshSelectionItems();
    }

    function itemName(serverId) {
        return (Backend.otbReader && typeof Backend.otbReader.nameForServerId === "function")
               ? Backend.otbReader.nameForServerId(serverId)
               : "";
    }

    function itemIcon(serverId) {
        if (!Backend.otbReader || !Backend.sprReader || serverId <= 0
                || typeof Backend.otbReader.rowForServerId !== "function"
                || typeof Backend.otbReader.detailsAt !== "function"
                || typeof Backend.sprReader.itemImageSource !== "function")
            return "";
        var row = Backend.otbReader.rowForServerId(serverId);
        if (row < 0)
            return "";
        var details = Backend.otbReader.detailsAt(row);
        return Backend.sprReader.itemImageSource(details.spriteIds,
                                                  details.itemWidth,
                                                  details.itemHeight,
                                                  details.layers);
    }

    function addRule() {
        if (fromField.value <= 0 || toField.value <= 0 || fromField.value === toField.value)
            return;

        for (var i = 0; i < replacementRules.count; ++i) {
            if (replacementRules.get(i).fromId === fromField.value) {
                replacementRules.set(i, {
                    "fromId": fromField.value,
                    "toId": toField.value,
                    "fromName": itemName(fromField.value),
                    "toName": itemName(toField.value),
                    "fromIcon": itemIcon(fromField.value),
                    "toIcon": itemIcon(toField.value)
                });
                selectedRule = i;
                return;
            }
        }

        replacementRules.append({
            "fromId": fromField.value,
            "toId": toField.value,
            "fromName": itemName(fromField.value),
            "toName": itemName(toField.value),
            "fromIcon": itemIcon(fromField.value),
            "toIcon": itemIcon(toField.value)
        });
        selectedRule = replacementRules.count - 1;
    }

    function removeSelectedRule() {
        if (selectedRule < 0 || selectedRule >= replacementRules.count)
            return;
        replacementRules.remove(selectedRule);
        selectedRule = Math.min(selectedRule, replacementRules.count - 1);
    }

    function executeRules() {
        if (!mapCtrl || replacementRules.count === 0)
            return;

        var rules = [];
        for (var i = 0; i < replacementRules.count; ++i) {
            var rule = replacementRules.get(i);
            rules.push({
                "fromId": rule.fromId,
                "toId": rule.toId
            });
        }
        resultText = "Replaced: " + (scope === "map"
                                     ? mapCtrl.replaceItemsBatchOnMap(rules)
                                     : mapCtrl.replaceItemsBatchOnSelection(rules));
    }

    onOpened: {
        fromField.value = defaultFrom;
        toField.value = defaultFrom;
        simpleFromField.value = defaultFrom;
        replacementRules.clear();
        selectedRule = -1;
        pickerRowIndex = -1;
        filterText = "";
        selectionFilterField.text = "";
        resultText = "";
        if (selectionBatchMode)
            refreshSelectionItems();
    }

    Connections {
        target: root.mapCtrl
        ignoreUnknownSignals: true

        function onSelectionChanged() {
            if (root.opened && root.selectionBatchMode) {
                root.resultText = "";
                root.refreshSelectionItems();
            }
        }
    }

    ListModel {
        id: replacementRules
    }

    ListModel {
        id: selectionItemsModel
    }

    ItemPickerDialog {
        id: itemPicker

        onItemSelected: function(serverId) {
            if (root.pickerRowIndex >= 0) {
                root.updateRowTarget(root.pickerRowIndex, String(serverId));
                root.pickerRowIndex = -1;
            } else if (root.pickerTarget === "from") {
                fromField.value = serverId;
            } else {
                toField.value = serverId;
            }
        }
    }

    contentItem: Item {
        implicitWidth: root.selectionBatchMode ? 648 : (root.mode === "replace" ? 588 : 308)
        implicitHeight: root.selectionBatchMode ? 470 : (root.mode === "replace" ? 430 : simpleContent.implicitHeight)

        Column {
            id: simpleContent
            visible: root.mode !== "replace"
            width: parent.width
            spacing: 8

            Text {
                text: root.mode === "remove"
                      ? ("Remove items by server ID from " + root.scopeLabel + ":")
                      : ("Find items by server ID in " + root.scopeLabel + ":")
                color: "#C9D1D9"
                font.pixelSize: 12
            }

            Row {
                spacing: 6

                Text {
                    width: 80
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Server ID"
                    color: "#8B949E"
                    font.pixelSize: 11
                }

                DmeSpinBox {
                    id: simpleFromField
                    width: 110
                    from: 100
                    to: 65535
                    value: root.defaultFrom
                }

                Text {
                    width: 100
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.itemName(simpleFromField.value)
                    color: "#8B949E"
                    font.pixelSize: 10
                    elide: Text.ElideRight
                }
            }

            Text {
                visible: root.resultText.length > 0
                text: root.resultText
                color: "#F0F6FC"
                font.pixelSize: 11
                font.bold: true
            }

            Row {
                spacing: 6

                DmeButton {
                    width: 100
                    text: root.mode === "find" ? "Count" : "Remove"
                    variant: root.mode === "remove" ? "danger" : "primary"
                    onClicked: {
                        if (!root.mapCtrl)
                            return;
                        var onMap = root.scope === "map";
                        if (root.mode === "find") {
                            var count = onMap
                                    ? Backend.otbmReader.countItemsOnMap(simpleFromField.value)
                                    : root.mapCtrl.countItemOnSelection(simpleFromField.value);
                            if (onMap && count > 0)
                                root.mapCtrl.jumpToItemOnMap(simpleFromField.value);
                            root.resultText = count > 0
                                    ? ("Found: " + count + (onMap ? " (jumped to first)" : ""))
                                    : "Not found";
                        } else {
                            var removed = onMap
                                    ? root.mapCtrl.removeItemsOnMap(simpleFromField.value)
                                    : root.mapCtrl.removeItemOnSelection(simpleFromField.value);
                            root.resultText = "Removed: " + removed;
                        }
                    }
                }

                DmeButton {
                    width: 100
                    text: "Close"
                    onClicked: root.close()
                }
            }
        }

        Column {
            id: replaceContent
            visible: root.mode === "replace" && !root.selectionBatchMode
            width: parent.width
            spacing: 12

            Rectangle {
                width: parent.width
                height: 276
                radius: 6
                color: "#0D1117"
                border.width: 1
                border.color: "#30363D"
                clip: true

                Text {
                    anchors.centerIn: parent
                    visible: replacementRules.count === 0
                    text: "No replacement rules.\nSelect two items below and click Add."
                    horizontalAlignment: Text.AlignHCenter
                    lineHeight: 1.35
                    color: "#7D8590"
                    font.pixelSize: 12
                }

                ListView {
                    id: rulesView
                    anchors.fill: parent
                    anchors.margins: 6
                    clip: true
                    spacing: 4
                    model: replacementRules
                    ScrollBar.vertical: ScrollBar {
                        policy: ScrollBar.AsNeeded
                    }

                    delegate: Rectangle {
                        required property int index
                        required property int fromId
                        required property int toId
                        required property string fromName
                        required property string toName
                        required property string fromIcon
                        required property string toIcon

                        width: rulesView.width - (rulesView.ScrollBar.vertical.visible ? 12 : 0)
                        height: 58
                        radius: 5
                        color: root.selectedRule === index ? ("#174D2B") : ruleMouse.containsMouse ? ("#21262D") : ("#161B22")
                        border.width: 1
                        border.color: root.selectedRule === index ? ("#3FB950") : ("#30363D")

                        Row {
                            anchors {
                                fill: parent
                                leftMargin: 12
                                rightMargin: 12
                            }
                            spacing: 12

                            ItemPreview {
                                anchors.verticalCenter: parent.verticalCenter
                                itemId: fromId
                                itemTitle: fromName
                                imageSource: fromIcon
                            }

                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: "\u2192"
                                color: "#3FB950"
                                font.pixelSize: 22
                            }

                            ItemPreview {
                                anchors.verticalCenter: parent.verticalCenter
                                itemId: toId
                                itemTitle: toName
                                imageSource: toIcon
                            }
                        }

                        MouseArea {
                            id: ruleMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: root.selectedRule = index
                            onDoubleClicked: {
                                fromField.value = fromId;
                                toField.value = toId;
                            }
                        }
                    }
                }
            }

            Row {
                width: parent.width
                height: 58
                spacing: 12

                ItemPreview {
                    anchors.verticalCenter: parent.verticalCenter
                    itemId: fromField.value
                    itemTitle: root.itemName(fromField.value)
                    imageSource: root.itemIcon(fromField.value)
                    clickable: true
                    onClicked: root.openItemPicker("from")
                }

                DmeSpinBox {
                    id: fromField
                    objectName: "replaceFromField"
                    anchors.verticalCenter: parent.verticalCenter
                    width: 96
                    height: 30
                    from: 100
                    to: 65535
                }

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "\u2192"
                    color: "#3FB950"
                    font.pixelSize: 22
                }

                ItemPreview {
                    anchors.verticalCenter: parent.verticalCenter
                    itemId: toField.value
                    itemTitle: root.itemName(toField.value)
                    imageSource: root.itemIcon(toField.value)
                    clickable: true
                    onClicked: root.openItemPicker("to")
                }

                DmeSpinBox {
                    id: toField
                    objectName: "replaceToField"
                    anchors.verticalCenter: parent.verticalCenter
                    width: 96
                    height: 30
                    from: 100
                    to: 65535
                }
            }

            Item {
                width: parent.width
                height: 34

                Row {
                    anchors.left: parent.left
                    spacing: 8

                    DmeButton {
                        width: 88
                        height: 32
                        text: "Add"
                        variant: "primary"
                        enabled: fromField.value !== toField.value
                        onClicked: root.addRule()
                    }

                    DmeButton {
                        width: 88
                        height: 32
                        text: "Remove"
                        enabled: root.selectedRule >= 0
                        onClicked: root.removeSelectedRule()
                    }
                }

                Row {
                    anchors.right: parent.right
                    spacing: 8

                    DmeButton {
                        width: 88
                        height: 32
                        text: "Execute"
                        variant: "primary"
                        enabled: replacementRules.count > 0
                        onClicked: root.executeRules()
                    }

                    DmeButton {
                        width: 88
                        height: 32
                        text: "Close"
                        onClicked: root.close()
                    }
                }
            }

            Text {
                visible: root.resultText.length > 0
                text: root.resultText
                color: "#F0F6FC"
                font.pixelSize: 11
                font.bold: true
            }
        }

        Column {
            id: selectionBatchContent
            objectName: "selectionBatchContent"
            visible: root.selectionBatchMode
            width: parent.width
            spacing: 10

            Item {
                width: parent.width
                height: 30

                Text {
                    anchors {
                        left: parent.left
                        verticalCenter: parent.verticalCenter
                    }
                    text: selectionItemsModel.count + " unique item"
                          + (selectionItemsModel.count === 1 ? "" : "s")
                          + (root.mapCtrl && root.mapCtrl.selectionCount > 0
                             ? (" across " + root.mapCtrl.selectionCount + " tile"
                                + (root.mapCtrl.selectionCount === 1 ? "" : "s"))
                             : "")
                    color: "#C9D1D9"
                    font.pixelSize: 12
                }

                DmeTextField {
                    id: selectionFilterField
                    objectName: "selectionFilterField"
                    anchors {
                        right: parent.right
                        verticalCenter: parent.verticalCenter
                    }
                    width: 220
                    height: 28
                    placeholderText: "Filter by ID or name..."
                    onTextChanged: root.filterText = text
                }
            }

            Rectangle {
                width: parent.width
                height: 356
                radius: 6
                color: "#0D1117"
                border.width: 1
                border.color: "#30363D"
                clip: true

                Text {
                    anchors.centerIn: parent
                    visible: selectionItemsModel.count === 0
                    text: root.mapCtrl && root.mapCtrl.selectionCount > 0
                          ? "No items found in the selected area."
                          : "No tiles selected.\nSelect an area on the map to list its unique items."
                    horizontalAlignment: Text.AlignHCenter
                    lineHeight: 1.35
                    color: "#7D8590"
                    font.pixelSize: 12
                }

                ListView {
                    id: selectionItemsView
                    objectName: "selectionItemsView"
                    anchors.fill: parent
                    anchors.margins: 6
                    clip: true
                    spacing: 0
                    model: selectionItemsModel
                    ScrollBar.vertical: ScrollBar {
                        policy: ScrollBar.AsNeeded
                    }

                    delegate: Item {
                        id: batchRow

                        required property int index
                        required property int fromId
                        required property int count
                        required property string fromName
                        required property string fromIcon
                        required property string toIdText
                        required property int toId
                        required property string toName
                        required property string toIcon

                        readonly property bool rowMatches: root.matchesFilter(fromId, fromName, toId, toName)
                        readonly property bool modified: toId > 0 && toId !== fromId

                        visible: rowMatches
                        width: selectionItemsView.width - (selectionItemsView.ScrollBar.vertical.visible ? 12 : 0)
                        height: rowMatches ? 62 : 0

                        onToIdTextChanged: {
                            if (targetIdInput.text !== toIdText)
                                targetIdInput.text = toIdText;
                        }

                        Rectangle {
                            anchors {
                                left: parent.left
                                right: parent.right
                                top: parent.top
                            }
                            height: 58
                            radius: 5
                            color: batchRow.modified ? "#132A1C" : "#161B22"
                            border.width: 1
                            border.color: batchRow.modified ? "#3FB950" : "#30363D"

                            Row {
                                anchors {
                                    fill: parent
                                    leftMargin: 10
                                    rightMargin: 10
                                }
                                spacing: 10

                                ItemPreview {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 196
                                    itemId: batchRow.fromId
                                    itemTitle: batchRow.fromName
                                    imageSource: batchRow.fromIcon
                                    countBadge: batchRow.count
                                }

                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: "\u2192"
                                    color: batchRow.modified ? "#3FB950" : "#484F58"
                                    font.pixelSize: 20
                                }

                                DmeTextField {
                                    id: targetIdInput
                                    objectName: "selectionTargetInput_" + batchRow.fromId
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 84
                                    height: 28
                                    placeholderText: "Keep"
                                    Component.onCompleted: text = batchRow.toIdText
                                    onTextChanged: {
                                        if (text !== batchRow.toIdText)
                                            root.updateRowTarget(batchRow.index, text);
                                    }
                                }

                                ItemPreview {
                                    objectName: "selectionTargetPicker_" + batchRow.fromId
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 210
                                    itemId: batchRow.modified ? batchRow.toId : 0
                                    itemTitle: batchRow.modified
                                               ? batchRow.toName
                                               : (batchRow.toIdText.trim().length > 0
                                                  ? "Invalid or same ID"
                                                  : "Keep unchanged")
                                    subtitleOverride: batchRow.modified
                                                      ? ("Server ID " + batchRow.toId)
                                                      : "Click to pick item..."
                                    imageSource: batchRow.modified ? batchRow.toIcon : ""
                                    clickable: true
                                    onClicked: root.openRowItemPicker(batchRow.index)
                                }

                                DmeButton {
                                    objectName: "selectionTargetClear_" + batchRow.fromId
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 28
                                    height: 28
                                    text: "\u00D7"
                                    enabled: batchRow.toIdText.length > 0
                                    onClicked: root.updateRowTarget(batchRow.index, "")
                                }
                            }
                        }
                    }
                }
            }

            Item {
                width: parent.width
                height: 34

                Row {
                    anchors {
                        left: parent.left
                        verticalCenter: parent.verticalCenter
                    }
                    spacing: 10

                    DmeButton {
                        objectName: "selectionResetButton"
                        width: 84
                        height: 32
                        text: "Reset"
                        enabled: root.pendingChangeCount > 0
                        onClicked: root.resetSelectionTargets()
                    }

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: root.resultText.length > 0
                              ? root.resultText
                              : (root.pendingChangeCount > 0
                                 ? (root.pendingChangeCount + " item type"
                                    + (root.pendingChangeCount === 1 ? "" : "s") + " to replace")
                                 : "Enter new IDs or click an item slot to remap")
                        color: root.resultText.length > 0 || root.pendingChangeCount > 0
                               ? "#F0F6FC" : "#8B949E"
                        font.pixelSize: 11
                        font.bold: root.resultText.length > 0 || root.pendingChangeCount > 0
                    }
                }

                Row {
                    anchors {
                        right: parent.right
                        verticalCenter: parent.verticalCenter
                    }
                    spacing: 8

                    DmeButton {
                        objectName: "selectionApplyButton"
                        width: 88
                        height: 32
                        text: "Apply"
                        variant: "primary"
                        enabled: root.pendingChangeCount > 0
                        onClicked: root.applySelectionBatch()
                    }

                    DmeButton {
                        width: 88
                        height: 32
                        text: "Close"
                        onClicked: root.close()
                    }
                }
            }
        }
    }

    component ItemPreview: Item {
        property int itemId: 0
        property string itemTitle: ""
        property string subtitleOverride: ""
        property string imageSource: ""
        property int countBadge: 0
        property bool clickable: false

        signal clicked

        width: 160
        height: 48

        Rectangle {
            id: iconFrame
            anchors {
                left: parent.left
                verticalCenter: parent.verticalCenter
            }
            width: 44
            height: 44
            radius: 5
            color: "#0D1117"
            border.width: 1
            border.color: previewMouse.containsMouse && clickable ? ("#3FB950") : ("#30363D")

            Image {
                anchors.centerIn: parent
                width: 36
                height: 36
                source: imageSource
                fillMode: Image.PreserveAspectFit
                smooth: false
            }
        }

        Column {
            anchors {
                left: iconFrame.right
                leftMargin: 8
                right: parent.right
                verticalCenter: parent.verticalCenter
            }
            spacing: 2

            Text {
                width: parent.width
                text: itemTitle.length > 0 ? itemTitle : (itemId > 0 ? ("Item " + itemId) : "")
                color: itemId > 0 ? "#F0F6FC" : "#8B949E"
                font.pixelSize: 11
                font.bold: itemId > 0
                elide: Text.ElideRight
            }

            Text {
                width: parent.width
                text: subtitleOverride.length > 0
                      ? subtitleOverride
                      : ("ID " + itemId + (countBadge > 0 ? ("  \u00B7  \u00D7" + countBadge) : ""))
                color: "#8B949E"
                font.pixelSize: 10
                elide: Text.ElideRight
            }
        }

        MouseArea {
            id: previewMouse
            anchors.fill: parent
            enabled: clickable
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: parent.clicked()
        }
    }
}
