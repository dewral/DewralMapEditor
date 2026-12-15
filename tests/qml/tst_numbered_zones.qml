import QtQuick
import QtQuick.Window
import QtTest
import Tibia 1.0
import "../../editor/qml/dialogs" as Dialogs
Item {
    id: scene; width: 900; height: 800
    QtObject {
        id: reader
        property bool numberedZonesEnabled: false
        property bool canaryFormat: false
        property var names: ({})
        function canNameZones() { return true; }
        function zoneName(id) { return names[id] || ""; }
        function setZoneName(id, name) {
            names[id] = name.trim();
            return true;
        }
    }
    QtObject {
        id: map
        property int numberedZoneId: 42
        property bool showNumberedZones: true
        property bool eraseMode: true
        property bool selectionMode: true
        property int activeZone: 0
        property var calls: []
        property var position: null
        function findNumberedZoneAreas(id, selected) {
            calls.push([id,selected]);
            return [
                {x:100,y:200,z:7,name:reader.zoneName(42) || "Zone 42",tiles:100},
                {x:150,y:250,z:8,name:reader.zoneName(42) || "Zone 42",tiles:2}
            ];
        }
        function centerOnPosition(x,y,z) { position = [x,y,z]; }
    }
    Dialogs.NumberedZonesDialog { id: dialog; mapView: map; mapReader: reader }
    TestCase {
        name: "NumberedZones"; when: windowShown
        function locate(name) { return findChild(dialog.contentItem,name); }
        function initTestCase() {
            scene.Window.window.width = 900;
            scene.Window.window.height = 800;
        }
        function init() {
            Backend.uiTheme.style = "fluent-dark";
            reader.numberedZonesEnabled = false;
            reader.names = {};
            map.numberedZoneId = 42;
            map.selectionMode = true;
            map.activeZone = 0;
            map.calls = [];
            map.position = null;
            dialog.open();
            tryCompare(dialog, "visible", true);
            wait(40);
            if (!locate("allZoneIds").checked) locate("allZoneIds").clicked();
            if (locate("zonesSelectionOnly").checked) locate("zonesSelectionOnly").clicked();
        }
        function cleanup() {
            dialog.close();
            tryCompare(dialog, "visible", false);
        }
        function test_optInAndPaint() {
            compare(locate("paintZone").enabled, false);
            locate("zonesEnabled").clicked();
            compare(reader.numberedZonesEnabled, true);
            compare(locate("paintZone").enabled, true);
            locate("paintZone").clicked();
            compare(map.numberedZoneId, 42);
            compare(map.activeZone, 64);
            compare(map.eraseMode, false);
            compare(map.selectionMode, false);
            compare(dialog.visible, false);
        }
        function test_nameAndNavigate() {
            compare(dialog.results.length,2);
            const name = locate("zoneName");
            verify(name.enabled);
            name.text = "  Arena  ";
            name.accepted();
            compare(reader.zoneName(42),"Arena");
            compare(name.text,"Arena");
            compare(dialog.results[0].name,"Arena");
            const list = locate("zoneAreas");
            list.forceActiveFocus();
            keyClick(Qt.Key_Down);
            compare(list.currentIndex,1);
            keyClick(Qt.Key_Return);
            compare(map.position,[150,250,8]);
            compare(dialog.visible,false);
        }
        function test_searchScope() {
            compare(map.calls[0],[0,false]);
            locate("allZoneIds").clicked();
            locate("zonesSelectionOnly").clicked();
            locate("findZones").clicked();
            compare(map.calls[map.calls.length-1],[42,true]);
            locate("zoneId").value = 0;
            compare(map.calls[map.calls.length-1],[0,true]);
            verify(locate("allZoneIds").checked);
            verify(!locate("zoneName").enabled);
        }
        function test_themes_data() { return [{tag:"Fluent",style:"fluent-dark"},{tag:"Tibia",style:"tibia-ui"}]; }
        function test_themes(data) {
            Backend.uiTheme.style = data.style;
            wait(30);
            verify(dialog.contentItem.width <= dialog.width);
            verify(dialog.contentItem.height > 400);
            verify(locate("zoneId").visible);
        }
    }
}
