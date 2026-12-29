pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls as Controls
import QtQuick.Dialogs
import "../style"

DmeDialog {
    id: dialog
    objectName: "weatherRegionsDialog"
    required property var document
    required property var regionLayer
    required property var mapView
    required property var mapSettings
    property string loadedRegion: ""
    property bool stopAfter: false
    property bool autoStopTest: true
    property bool propertiesAdvanced: false
    property string timedSmokeState: ""
    readonly property bool testing: regionLayer.testingMap
    readonly property color fg: "#e0e0e0"
    title: "Weather — Regions & Map Test"
    parent: Controls.Overlay.overlay
    modal: false
    dim: false
    width: Math.min(550, Controls.Overlay.overlay ? Controls.Overlay.overlay.width - 24 : 550)
    height: Math.min(880, Controls.Overlay.overlay ? Controls.Overlay.overlay.height - 24 : 880)
    QtObject {
        id: draft
        property string weatherFogColor: "#D5E2E8"
        property real weatherFogOpacity: 100
        property real weatherFogScale: 1
        property real weatherFogSpeed: 1
        property real weatherFogTurbulence: 25
        property real weatherGustPeriod: 12
        property string weatherRainColor: "#B6D9F0"
        property real weatherRainLength: 12
        property real weatherRainOpacity: 70
        property real weatherRainSpeed: 1
        property real weatherRainThickness: 1
        property real weatherTransition: 5
        property real weatherVariation: 0
        property bool weatherEnabled: true
        property bool weatherPaused: false
        property real weatherRain: 0
        property real weatherStorm: 0
        property real weatherSnow: 0
        property real weatherFog: 0
        property real weatherLeaves: 0
        property real weatherFireflies: 0
        property real weatherWind: 0
        property int weatherQuality: 1
        property bool weatherRespectRoofs: true
    }
    function configuration() {
        const result = {
            enabled: draft.weatherEnabled,
            paused: draft.weatherPaused,
            rain: draft.weatherRain,
            storm: draft.weatherStorm,
            snow: draft.weatherSnow,
            fog: draft.weatherFog,
            leaves: draft.weatherLeaves,
            fireflies: draft.weatherFireflies,
            wind: draft.weatherWind,
            quality: draft.weatherQuality,
            respectRoofs: draft.weatherRespectRoofs
        };
        const defaults = {
            "fogOpacity": 100,
            "rainOpacity": 70,
            "rainSpeed": 1,
            "transition": 5,
            "gustPeriod": 12,
            "fogScale": 1,
            "fogTurbulence": 25,
            "variation": 0,
            "rainThickness": 1,
            "fogSpeed": 1,
            "rainColor": "#B6D9F0",
            "rainLength": 12,
            "fogColor": "#D5E2E8"
        };
        for (const key of Object.keys(defaults))
            result[key] = draft['weather' + key[0].toUpperCase() + key.slice(1)];
        result.indoorFog = !!(document && document.selected.indoorFog);
        result.indoorFireflies = !!(document && document.selected.indoorFireflies);
        return result;
    }
    function updatePreview() {
        if (testing)
            return;
        regionLayer.previewOverride = configuration();
        regionLayer.previewEnabled = true;
    }
    function loadDraft(force) {
        if (!document)
            return;
        if (!force && loadedRegion === document.selectedId)
            return;
        loadedRegion = document.selectedId;
        const p = document.preview;
        for (const key of ["rain", "storm", "snow", "fog", "leaves", "fireflies", "wind"])
            draft["weather" + key[0].toUpperCase() + key.slice(1)] = p[key] || 0;
        const defaults = {
            "fogOpacity": 100,
            "rainOpacity": 70,
            "rainSpeed": 1,
            "transition": 5,
            "gustPeriod": 12,
            "fogScale": 1,
            "fogTurbulence": 25,
            "variation": 0,
            "rainThickness": 1,
            "fogSpeed": 1,
            "rainColor": "#B6D9F0",
            "rainLength": 12,
            "fogColor": "#D5E2E8"
        };
        for (const key of Object.keys(defaults))
            draft['weather' + key[0].toUpperCase() + key.slice(1)] = p[key] === undefined ? defaults[key] : p[key];
        draft.weatherEnabled = true;
        draft.weatherPaused = false;
        draft.weatherRespectRoofs = p.respectRoofs !== false;
        minimum.value = p.minDurationSeconds || 600;
        maximum.value = p.maxDurationSeconds || 1800;
        stopAfter = !!p.stopAfter;
        const r = document.selected;
        regionName.text = r.name || "";
        priority.value = r.priority === undefined ? 10 : r.priority;
        indoorFog.checked = !!r.indoorFog;
        indoorFlies.checked = !!r.indoorFireflies;
        mixControls.syncPreset();
        updatePreview();
    }
    function setMode(test) {
        if (regionLayer.testingMap && !test) {
            stopTest();
        }
        regionLayer.testingMap = test;
        if (test) {
            regionLayer.stop(false);
            regionLayer.editing = false;
        }
        if (!test) {
            loadDraft(false);
            updatePreview();
        }
    }
    function openMode(mode) {
        setMode(mode === "test");
        open();
    }
    function saveWeather() {
        if (!document)
            return false;
        return document.applyWeather(configuration(), minimum.value, maximum.value, stopAfter);
    }
    function startTest() {
        mapSettings.weatherEnabled = true;
        mapSettings.weatherPaused = false;
        if (document)
            document.setTestTimeout(autoStopTest ? testDuration.value : 0);
    }
    function stopTest() {
        if (document)
            document.setTestTimeout(0);
        mapSettings.weatherEnabled = false;
    }
    function testChanged() {
        if (!testing) {
            updatePreview();
            return;
        }
        if (mapSettings.weatherEnabled && !mapSettings.weatherPaused && autoStopTest) {
            if (document)
                document.setTestTimeout(testDuration.value);
        } else if (document)
            document.setTestTimeout(0);
    }
    function smokePreview() {
        const previous = document.preview.rain || 0;
        mixControls.preset(1);
        if (regionLayer.previewWeather.rain <= 0 || (document.preview.rain || 0) !== previous)
            return false;
        minimum.value = 60;
        maximum.value = 60;
        stopAfter = true;
        if (!saveWeather() || document.preview.rain !== 55 || !document.preview.stopAfter)
            return false;
        const saved = JSON.stringify(document.preview);
        setMode(true);
        mixControls.preset(3);
        startTest();
        if (!mapSettings.weatherEnabled || mapSettings.weatherSnow !== 65 || JSON.stringify(document.preview) !== saved)
            return false;
        stopTest();
        setMode(false);
        return document.preview.rain === 55 && !mapSettings.weatherEnabled;
    }
    function startTimedSmoke() {
        timedSmokeState = JSON.stringify(document.preview);
        setMode(true);
        testDuration.value = 1;
        mixControls.preset(1);
        startTest();
    }
    function verifyTimedSmoke() {
        const valid = !mapSettings.weatherEnabled && JSON.stringify(document.preview) === timedSmokeState;
        setMode(false);
        return valid;
    }
    onAboutToShow: {
        loadDraft(false);
        if (!testing)
            updatePreview();
    }
    Connections {
        target: dialog.document
        function onSelectionChanged() {
            dialog.loadDraft(true);
        }
    }
    onDocumentChanged: {
        loadedRegion = "";
    }
    Connections {
        target: dialog.document
        function onTestTimedOut() {
            dialog.stopTest();
        }
    }
    FileDialog {
        id: importer
        title: "Import weather"
        nameFilters: ["Weather JSON (*.json)"]
        onAccepted: dialog.document.importFile(selectedFile.toString())
    }
    FileDialog {
        id: exporter
        title: "Export server weather"
        fileMode: FileDialog.SaveFile
        defaultSuffix: "json"
        nameFilters: ["Weather JSON (*.json)"]
        onAccepted: dialog.document.exportFile(selectedFile.toString())
    }
    FolderDialog {
        id: packageFolder
        property bool migrate: false
        title: migrate ? "Map copy: migrate weather to zones" : "Export server package"
        onAccepted: dialog.document.exportPackage(selectedFolder.toString(), migrate)
    }
    contentItem: Controls.ScrollView {
        id: scroll
        clip: true
        contentWidth: availableWidth
        Column {
            width: scroll.availableWidth
            spacing: 10
            DmeComboBox {
                width: parent.width
                model: ["Painted region weather", "Test weather across entire map"]
                currentIndex: dialog.testing ? 1 : 0
                onActivated: index => dialog.setMode(index === 1)
            }
            Text {
                width: parent.width
                wrapMode: Text.WordWrap
                color: dialog.fg
                text: dialog.testing ? "Local test, like Map weather. Sliders change weather across the entire map. No region definition is saved." : "Paint a region, then configure its weather and duration. Sliders preview the effect directly on the painted map area."
            }
            Column {
                visible: !dialog.testing
                width: parent.width
                spacing: 8
                DmeComboBox {
                    objectName: "weatherRegionPicker"
                    width: parent.width
                    model: dialog.document ? dialog.document.regions.map(r => (r.zoneId ? "#" + r.zoneId + " · " : "") + r.name + " (" + (r.tileCount || 0) + " tiles)") : []
                    currentIndex: dialog.document ? dialog.document.regions.findIndex(r => r.id === dialog.document.selectedId) : -1
                    onActivated: index => dialog.document.selectedId = dialog.document.regions[index].id
                }
                Row {
                    spacing: 8
                    DmeTextField {
                        id: newName
                        width: 250
                        placeholderText: "New region name"
                    }
                    DmeButton {
                        text: "Add region"
                        width: 150
                        enabled: !!dialog.document && dialog.document.path.length > 0
                        onClicked: dialog.document.createRegion("region_" + Date.now(), newName.text)
                    }
                }
                Row {
                    spacing: 8
                    DmeComboBox {
                        width: 185
                        model: ["Square", "Circle", "Rectangle", "Eraser"]
                        currentIndex: 0
                        onActivated: index => dialog.regionLayer.tool = ["square", "circle", "rectangle", "erase"][index]
                    }
                    DmeSpinBox {
                        width: 75
                        from: 0
                        to: 32
                        value: 2
                        onValueModified: dialog.regionLayer.radius = value
                    }
                    DmeButton {
                        text: "Paint region"
                        width: 140
                        enabled: !!dialog.document && dialog.document.selectedId.length > 0
                        onClicked: {
                            dialog.regionLayer.editing = true;
                            dialog.regionLayer.showRegions = true;
                            dialog.close();
                        }
                    }
                }
                Repeater {
                    model: dialog.document ? (dialog.document.regions.find(r => r.id === dialog.document.selectedId) || {}).areas || [] : []
                    delegate: DmeButton {
                        required property var modelData
                        width: parent.width
                        text: "Area · floor " + modelData.floor + " · " + modelData.tiles + " tiles — go to"
                        onClicked: dialog.mapView.centerOnTile(modelData.x, modelData.y, modelData.floor)
                    }
                }
                Text {
                    width: parent.width
                    wrapMode: Text.WordWrap
                    color: dialog.fg
                    text: "Ctrl erases, Shift draws a rectangle, Escape finishes painting. Weather remains visible on the selected region while painting."
                }
            }
            WeatherControls {
                id: mixControls
                width: parent.width
                settings: dialog.testing ? dialog.mapSettings : draft
                enabled: dialog.testing || (!!dialog.document && dialog.document.selectedId.length > 0)
                showRoofs: dialog.testing
                enabledLabel: dialog.testing ? "Enable weather test" : "Preview region weather"
                onMixChanged: dialog.testChanged()
            }
            Column {
                visible: !dialog.testing
                width: parent.width
                spacing: 8
                Text {
                    width: parent.width
                    wrapMode: Text.WordWrap
                    color: dialog.fg
                    text: "Server duration (seconds): minimum / maximum. Set both values equal for an exact duration."
                }
                Row {
                    spacing: 8
                    DmeSpinBox {
                        id: minimum
                        width: 145
                        from: 1
                        to: 604800
                        value: 600
                    }
                    DmeSpinBox {
                        id: maximum
                        width: 145
                        from: 1
                        to: 604800
                        value: 1800
                    }
                }
                DmeCheckBox {
                    text: "Turn off effects after this duration"
                    checked: dialog.stopAfter
                    onClicked: dialog.stopAfter = !checked
                }
                Text {
                    width: parent.width
                    wrapMode: Text.WordWrap
                    color: dialog.fg
                    text: dialog.stopAfter ? "After the duration elapses, the climate transitions to clear weather." : "Weather stays active. Duration does not disable effects unless the option above is checked."
                }
                Row {
                    spacing: 8
                    DmeButton {
                        text: "Save region weather"
                        width: 210
                        enabled: !!dialog.document && dialog.document.selectedId.length > 0
                        onClicked: dialog.saveWeather()
                    }
                    DmeButton {
                        text: "Show on map"
                        width: 170
                        onClicked: {
                            dialog.updatePreview();
                            dialog.close();
                        }
                    }
                }
                Row {
                    spacing: 8
                    DmeButton {
                        text: "Revert saved"
                        width: 180
                        onClicked: dialog.loadDraft(true)
                    }
                    DmeButton {
                        text: "Use global weather"
                        width: 200
                        enabled: !!dialog.document && dialog.document.selectedId.length > 0
                        onClicked: dialog.document.applyRegion({
                            inherit: true
                        })
                    }
                }
                Row {
                    spacing: 8
                    DmeButton {
                        text: "Undo settings"
                        width: 145
                        enabled: !!dialog.document && dialog.document.canUndo
                        onClicked: dialog.document.undo()
                    }
                    DmeButton {
                        text: "Redo settings"
                        width: 145
                        enabled: !!dialog.document && dialog.document.canRedo
                        onClicked: dialog.document.redo()
                    }
                    DmeCheckBox {
                        text: "Region colors"
                        checked: dialog.regionLayer.showRegions
                        onClicked: dialog.regionLayer.showRegions = !checked
                    }
                }
                DmeCheckBox {
                    text: "Additional region properties"
                    checked: dialog.propertiesAdvanced
                    onClicked: dialog.propertiesAdvanced = !checked
                }
                Column {
                    visible: dialog.propertiesAdvanced
                    width: parent.width
                    spacing: 8
                    DmeTextField {
                        id: regionName
                        width: parent.width
                        placeholderText: "Region name"
                    }
                    Row {
                        spacing: 8
                        Text {
                            text: "Priority"
                            color: dialog.fg
                        }
                        DmeSpinBox {
                            id: priority
                            width: 130
                            from: -1000000
                            to: 1000000
                            value: 10
                        }
                    }
                    DmeCheckBox {
                        id: indoorFog
                        text: "Fog indoors and underground"
                        onClicked: checked = !checked
                    }
                    DmeCheckBox {
                        id: indoorFlies
                        text: "Fireflies indoors and underground"
                        onClicked: checked = !checked
                    }
                    Row {
                        spacing: 8
                        DmeButton {
                            text: "Save properties"
                            width: 190
                            onClicked: dialog.document.applyRegion({
                                name: regionName.text,
                                priority: priority.value,
                                indoorFog: indoorFog.checked,
                                indoorFireflies: indoorFlies.checked
                            })
                        }
                        DmeButton {
                            text: "Delete region"
                            width: 140
                            onClicked: dialog.document.removeSelected()
                        }
                    }
                }
            }
            Column {
                visible: dialog.testing
                width: parent.width
                spacing: 8
                Row {
                    spacing: 8
                    Text {
                        text: "Test duration (seconds)"
                        color: dialog.fg
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    DmeSpinBox {
                        id: testDuration
                        width: 130
                        from: 1
                        to: 3600
                        value: 30
                    }
                }
                DmeCheckBox {
                    text: "Stop after this duration"
                    checked: dialog.autoStopTest
                    onClicked: dialog.autoStopTest = !checked
                }
                Row {
                    spacing: 8
                    DmeButton {
                        text: "Start test"
                        width: 150
                        onClicked: dialog.startTest()
                    }
                    DmeButton {
                        text: "Stop test"
                        width: 150
                        onClicked: dialog.stopTest()
                    }
                }
            }
            Row {
                visible: !dialog.testing
                spacing: 8
                DmeButton {
                    text: "Import JSON"
                    width: 140
                    onClicked: importer.open()
                }
                DmeButton {
                    text: "Export for server"
                    width: 160
                    onClicked: {
                        packageFolder.migrate = false;
                        packageFolder.open();
                    }
                }
            }
            DmeButton {
                visible: !dialog.testing
                text: "Migrate weather to shared zones (copy)"
                width: 440
                enabled: !dialog.document.busy
                onClicked: {
                    packageFolder.migrate = true;
                    packageFolder.open();
                }
            }
            DmeButton {
                visible: dialog.document.busy
                text: "Cancel export (" + dialog.document.progress + "%)"
                onClicked: dialog.document.cancelOperation()
            }
            Text {
                width: parent.width
                wrapMode: Text.WordWrap
                color: dialog.fg
                text: dialog.document.exportedPackage
            }
            Text {
                width: parent.width
                wrapMode: Text.WordWrap
                color: "#ed8c85"
                text: dialog.document ? dialog.document.error : ""
            }
            DmeButton {
                text: "Close"
                width: 100
                onClicked: dialog.close()
            }
        }
    }
}
