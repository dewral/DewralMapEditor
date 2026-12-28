import QtQuick
import QtTest
import Tibia 1.0
import "../../editor/qml/dialogs" as Dialogs

Item {
    id: root
    width: 1000
    height: 700

    property int behindClicks: 0

    Rectangle {
        id: behindControl
        x: 16
        y: 16
        width: 120
        height: 40
        color: "#21262D"

        MouseArea {
            anchors.fill: parent
            onClicked: root.behindClicks += 1
        }
    }

    QtObject {
        id: mockMapCtrl
        property int brushServerId: 100
        property int selectionCount: 2
        property var summaryItems: [
            { "serverId": 1000, "count": 4 },
            { "serverId": 1001, "count": 2 },
            { "serverId": 1002, "count": 1 }
        ]
        property var lastBatchRules: []
        property int batchCalls: 0

        signal selectionChanged

        property var mapRules: []
        function replaceItemsBatchOnMap(rules) {
            mapRules = mapRules.concat([rules]);
            return 7;
        }
        function replaceItemsOnSelection(fromId, toId) { return 0; }
        function selectionItemSummary() { return summaryItems; }
        function replaceItemsBatchOnSelection(rules) {
            batchCalls += 1;
            lastBatchRules = rules;
            var replaced = 0;
            var nextSummary = [];
            for (var i = 0; i < summaryItems.length; ++i) {
                var item = summaryItems[i];
                var targetId = item.serverId;
                for (var j = 0; j < rules.length; ++j) {
                    if (rules[j].fromId === item.serverId) {
                        targetId = rules[j].toId;
                        replaced += item.count;
                        break;
                    }
                }
                nextSummary.push({ "serverId": targetId, "count": item.count });
            }
            summaryItems = nextSummary;
            return replaced;
        }
    }

    Dialogs.SelectionItemDialog {
        id: dialog
        mode: "replace"
        scope: "map"
        mapCtrl: mockMapCtrl
    }

    TestCase {
        name: "SelectionItemDialog"
        when: windowShown

        function initTestCase() {
            Backend.uiTheme.style = "fluent-dark";
        }

        function cleanup() {
            dialog.close();
            dialog.mode = "replace";
            dialog.scope = "map";
            root.behindClicks = 0;
            mockMapCtrl.selectionCount = 2;
            mockMapCtrl.summaryItems = [
                { "serverId": 1000, "count": 4 },
                { "serverId": 1001, "count": 2 },
                { "serverId": 1002, "count": 1 }
            ];
            mockMapCtrl.lastBatchRules = [];
            mockMapCtrl.batchCalls = 0;
        }

        function test_nonModalAllowsInteractionBehind() {
            dialog.open();
            tryVerify(() => dialog.opened);

            compare(dialog.modal, false);
            compare(dialog.dim, false);

            mouseClick(behindControl, behindControl.width / 2, behindControl.height / 2);
            compare(root.behindClicks, 1);
            verify(dialog.opened);
        }

        function test_escapeClosesDialog() {
            dialog.open();
            tryVerify(() => dialog.opened);

            keyClick(Qt.Key_Escape);
            tryVerify(() => !dialog.opened);
        }

        function test_mapRulesAreAppliedTogether() {
            dialog.open();
            tryVerify(() => dialog.opened);
            const from = findChild(dialog.contentItem, "replaceFromField");
            const to = findChild(dialog.contentItem, "replaceToField");
            for (const ids of [[100, 200], [200, 100]]) {
                from.value = ids[0];
                to.value = ids[1];
                dialog.addRule();
            }
            dialog.executeRules();
            compare(mockMapCtrl.mapRules, [[{fromId: 100, toId: 200}, {fromId: 200, toId: 100}]]);
            compare(dialog.resultText, "Replaced: 7");
        }

        function test_selectionBatchListsUniqueItemsAndAppliesOptionalRemaps() {
            dialog.mode = "replace";
            dialog.scope = "selection";
            dialog.open();
            tryVerify(() => dialog.opened);

            var listView = findChild(dialog.contentItem, "selectionItemsView");
            var applyButton = findChild(dialog.contentItem, "selectionApplyButton");
            var resetButton = findChild(dialog.contentItem, "selectionResetButton");
            verify(listView !== null);
            verify(applyButton !== null);
            verify(resetButton !== null);

            compare(listView.count, 3);
            compare(dialog.pendingChangeCount, 0);
            compare(applyButton.enabled, false);
            compare(resetButton.enabled, false);

            // Remap only 1000 -> 2000; leave 1001 and 1002 untouched.
            tryVerify(() => findChild(listView.contentItem, "selectionTargetInput_1000") !== null);
            var input1000 = findChild(listView.contentItem, "selectionTargetInput_1000");
            input1000.text = "2000";

            compare(dialog.pendingChangeCount, 1);
            compare(applyButton.enabled, true);
            compare(resetButton.enabled, true);

            dialog.applySelectionBatch();

            compare(mockMapCtrl.batchCalls, 1);
            compare(mockMapCtrl.lastBatchRules.length, 1);
            compare(mockMapCtrl.lastBatchRules[0].fromId, 1000);
            compare(mockMapCtrl.lastBatchRules[0].toId, 2000);
            compare(dialog.resultText, "Replaced: 4 items");
            compare(dialog.pendingChangeCount, 0);
            compare(listView.count, 3);
            tryVerify(() => findChild(listView.contentItem, "selectionTargetInput_2000") !== null);
        }

        function test_selectionBatchResetAndLiveSelectionRefresh() {
            dialog.mode = "replace";
            dialog.scope = "selection";
            dialog.open();
            tryVerify(() => dialog.opened);

            var listView = findChild(dialog.contentItem, "selectionItemsView");
            verify(listView !== null);
            compare(listView.count, 3);

            dialog.updateRowTarget(0, "2050");
            dialog.updateRowTarget(1, "2051");
            compare(dialog.pendingChangeCount, 2);

            dialog.resetSelectionTargets();
            compare(dialog.pendingChangeCount, 0);

            // Selecting a new area while the non-modal dialog is open refreshes the list.
            mockMapCtrl.selectionCount = 1;
            mockMapCtrl.summaryItems = [
                { "serverId": 3000, "count": 5 }
            ];
            mockMapCtrl.selectionChanged();

            compare(listView.count, 1);
            tryVerify(() => findChild(listView.contentItem, "selectionTargetInput_3000") !== null);
        }
    }
}
