import QtQuick
import QtTest
import Tibia 1.0
import "../../editor/qml/dialogs" as Dialogs

Item {
    id: root
    width: 1100; height: 850
    QtObject {
        id: definitions
        property bool loaded: true
        property var spriteState: ({id: 1})
        function itemIdAt(row) { return 100 + row; }
        function detailsAt(row) {
            return row < 0 ? {} : {clientId: itemIdAt(row), frames: 2, patternX: 3, patternY: 1,
                                   patternZ: 1, rows: [{name: "Flags", value: "Writable"}]};
        }
        function itemAssetPreview(row, frame, x, y, z) {
            return row < 0 ? {} : {ids: [10 + row + frame * 10 + x], width: 1, height: 1,
                                   layers: 1, frame: frame, frames: 2};
        }
        function animationIds(missile) { return missile ? [2] : [1, 3]; }
        function previewGroundIds() { return [100, 101]; }
        function groundTilePreview(id, x, y) { return {ids: [1], width: 1, height: 1, layers: 1}; }
        function animationPreview(missile, id, elapsed, direction, forced) {
            if ((missile ? [2] : [1, 3]).indexOf(id) < 0) return {};
            const phase = forced >= 0 ? forced : Math.floor(elapsed / 100) % 3;
            return {ids: [spriteState.id], width: missile ? 1 : 2, height: 2, layers: 1, frames: 3,
                    frame: phase, frameStartMs: phase * 100, cycleMs: 300, offsetX: 0, offsetY: 0};
        }
    }
    QtObject {
        id: sprites
        property bool loaded: true
        function itemImageSource(ids, w, h, layers) { return ""; }
    }
    QtObject {
        id: mapping
        property bool loaded: true
        property bool largeCatalog: false
        function assetItemRows(query) {
            if (largeCatalog && query === "") return Array.from({length: 240}, (_, index) => index);
            return query === "" ? [0, 1] : query === "board" || query === "587" ? [1] : [];
        }
        function assetItemName(id) { return id === 101 ? "Board" : ""; }
        function findItems(query) {
            return {results: query.clientId === 101 ? [{serverId: 587, group: "Writeable"}] : []};
        }
    }
    Component {
        id: previewComponent
        Dialogs.AnimationPreviewDialog { datReader: definitions; sprReader: sprites; otbReader: mapping }
    }
    TestCase {
        name: "AnimationPreview"
        when: windowShown
        property var dialog
        property string oldTheme
        function child(name) { return findChild(dialog, name); }
        function init() {
            oldTheme = Backend.uiTheme.style;
            definitions.loaded = true;
            sprites.loaded = true;
            definitions.spriteState = { id: 1 };
            dialog = previewComponent.createObject(root);
            verify(dialog !== null);
            dialog.playing = false;
        }
        function cleanup() {
            dialog.close();
            dialog.destroy();
            dialog = null;
            mapping.largeCatalog = false;
            Backend.uiTheme.style = oldTheme;
            root.width = 1100;
            root.height = 850;
            root.Window.window.width = 1100;
            root.Window.window.height = 850;
            wait(0);
        }
        function test_playback_data() { return [{tag: "fluent", theme: "fluent-dark"}, {tag: "tibia", theme: "tibia-ui"}]; }
        function test_playback(data) {
            Backend.uiTheme.style = data.theme;
            dialog.open();
            tryCompare(dialog, "opened", true);
            compare(dialog.assetIds, [1, 3]);
            compare(dialog.groundId, 100);
            compare(dialog.preview.frame, 0);
            mouseClick(child("animationStep"));
            compare(dialog.preview.frame, 1);
            compare(dialog.elapsedMs, 100);
            mouseClick(child("animationStep"));
            compare(dialog.preview.frame, 2);
            mouseClick(child("animationStep"));
            compare(dialog.preview.frame, 0);
            dialog.elapsedMs = 150;
            mouseClick(child("animationPlayPause"));
            compare(dialog.playing, true);
            mouseClick(child("animationPlayPause"));
            compare(dialog.playing, false);
            const paused = dialog.elapsedMs;
            wait(40);
            compare(dialog.elapsedMs, paused);
            mouseClick(child("animationRestart"));
            compare(dialog.elapsedMs, 0);
            child("animationAssets").forceActiveFocus();
            keyClick(Qt.Key_Right);
            compare(dialog.selectedId, 3);
            keyClick(Qt.Key_Left);
            compare(dialog.selectedId, 1);
            keyClick(Qt.Key_Escape);
            tryCompare(dialog, "visible", false);
            verify(!dialog.clockRunning);
        }
        function test_categoryPicker_data() { return test_playback_data(); }
        function test_categoryPicker(data) {
            Backend.uiTheme.style = data.theme;
            dialog.category = 2;
            dialog.open();
            tryCompare(dialog, "opened", true);
            const picker = child("objectCategoryPicker");
            compare(picker.currentText, "Items");
            wait(0);
            picker.openPopup();
            tryCompare(picker, "open", true);
            keyClick(Qt.Key_Escape);
            tryCompare(picker, "open", false);
            verify(dialog.opened);
            picker.handleActivation(1);
            compare(dialog.category, 1);
            compare(picker.currentText, "Missiles");
            dialog.category = 0;
            compare(picker.currentText, "Effects");
        }
        function test_missileAndReload() {
            dialog.open();
            tryCompare(dialog, "opened", true);
            child("objectCategoryPicker").handleActivation(1);
            compare(dialog.missile, true);
            compare(dialog.selectedId, 2);
            compare(dialog.assetIds, [2]);
            child("missileDirection").handleActivation(7);
            compare(dialog.direction, 7);
            dialog.elapsedMs = 300;
            compare(dialog.flight, 0.5);
            dialog.elapsedMs = 800;
            verify(!child("animationSprite").visible);
            dialog.elapsedMs = 1000;
            verify(child("animationSprite").visible);
            definitions.loaded = false;
            compare(dialog.assetIds.length, 0);
            verify(!dialog.preview.ids);
            definitions.loaded = true;
            compare(dialog.selectedId, 2);
            compare(dialog.elapsedMs, 0);
            sprites.loaded = false;
            verify(!dialog.ready);
            compare(dialog.groundIds.length, 0);
            sprites.loaded = true;
            compare(dialog.groundIds.length, 2);
            // Production publication emits loadedChanged even when already loaded.
            // A paused preview at time zero must replace its images for the new client.
            definitions.spriteState.id = 42;
            compare(dialog.preview.ids[0], 1);
            definitions.loadedChanged();
            compare(dialog.preview.ids[0], 42);
        }
        function test_objectGridRevealsSelection() {
            mapping.largeCatalog = true;
            Backend.uiTheme.style = "tibia-ui";
            dialog.open();
            tryCompare(dialog, "opened", true);
            child("objectCategoryPicker").handleActivation(2);
            const grid = child("animationAssets");
            tryCompare(grid, "count", 240);
            verify(grid.columns >= 2);
            tryCompare(dialog, "selectionIndex", 0);
            wait(0);
            verify(child("objectCatalogScrollBar").visible);
            grid.forceActiveFocus();
            keyClick(Qt.Key_Down);
            compare(dialog.selectedItemRow, grid.columns);
            dialog.selectedItemRow = 220;
            tryVerify(() => grid.contentY > grid.height);
            child("objectItemSearch").text = "board";
            tryCompare(dialog, "selectedItemRow", 1);
            tryCompare(grid, "count", 1);
            tryVerify(() => Math.abs(grid.contentY - grid.originY) < 1);
            verify(!child("objectCatalogScrollBar").visible);
        }
        function test_objectItemsSearchAndPreview() {
            dialog.open();
            tryCompare(dialog, "opened", true);
            child("objectCategoryPicker").handleActivation(2);
            compare(dialog.itemRows, [0, 1]);
            compare(dialog.itemDetails.clientId, 100);
            compare(dialog.serverMappings, []);
            compare(dialog.preview.ids, [10]);
            verify(child("objectItemInspector").visible);
            mouseClick(child("animationStep"));
            compare(dialog.preview.ids, [20]);
            dialog.patternX = 2;
            compare(dialog.preview.ids, [22]);
            child("objectItemSearch").text = "board";
            tryCompare(dialog, "selectedItemRow", 1);
            compare(dialog.itemName, "Board");
            compare(dialog.serverMappings[0].serverId, 587);
            compare(dialog.preview.ids, [11]);
            child("objectItemSearch").text = "missing";
            tryCompare(dialog, "selectedItemRow", -1);
            verify(!dialog.preview.ids);
            child("objectCategoryPicker").handleActivation(0);
            compare(dialog.assetIds, [1, 3]);
            verify(!child("objectItemInspector").visible);
        }
        function test_resizeAndScale() {
            root.width = 760;
            root.height = 600;
            root.Window.window.width = 760;
            root.Window.window.height = 600;
            dialog.open();
            tryCompare(dialog, "opened", true);
            tryVerify(() => dialog.width <= 760 && dialog.height <= 600);
            verify(child("animationViewport").width > 300);
            compare(child("animationSprite").width, 64);
            dialog.selectedId = 2;
            verify(!dialog.preview.ids);
            dialog.selectAdjacent(1);
            compare(dialog.selectedId, 1);
        }
    }
}
