pragma Singleton
import QtQuick
QtObject {
    property QtObject clientLoader: QtObject {
        property int sequence:0
        property bool busy:false
        property int progress:0
        property string stage:""
        signal finished(int id,string key,string fingerprint,bool success,string error)
        signal validationFinished(int id,var result)
        function newProfileId(){return "profile-"+(++sequence);}
        function resolveProfile(p) {
            return {
                success: !!p.folder,
                paths: {
                    dat: p.folder + "/Tibia.dat",
                    spr: p.folder + "/Tibia.spr",
                    otb: p.folder + "/items.otb"
                },
                errors: {},
                fingerprint: JSON.stringify(p.files) + p.folder,
                flags: {}
            };
        }
        function validateProfile(p) {
            const id = ++sequence;
            const result = resolveProfile(p);
            Qt.callLater(() => validationFinished(id, result));
            return id;
        }
        function requestProfile(p) {
            const id = ++sequence;
            Qt.callLater(() => finished(id, p.id, resolveProfile(p).fingerprint, true, ""));
            return id;
        }
    }
    property QtObject workTimer: QtObject {
        property bool ready: true
        property bool loading: false
        function ensureLoaded() {}
    }
    property QtObject aiConnection: QtObject {
        property bool enabled: false
        property string error: ""
        property bool connected: false
        property string clientName: ""
        property string mode: "ask"
        property bool selectionOnly: true
        property bool allFloors: true
        property bool protectContent: true
        property var editArea: ({})
        property var proposal: ({})
        property bool proposalShown: false
        property var activity: []
        property string applyError: ""
        property var calls: []
        function setMapView(view) {}
        function setupText(app) { return "setup for " + app; }
        function applyProposal() {
            calls = calls.concat(["apply"]);
            proposal = {};
            return applyError;
        }
        function rejectProposal() {
            calls = calls.concat(["reject"]);
            proposal = {};
        }
    }
    property string screenshotPath: ""
    property var brushArchiveCalls: []
    property string brushArchiveError: ""
    function exportGroundBrushes(brushes, destination) {
        brushArchiveCalls = brushArchiveCalls.concat([
            { kind: "ground", brushes: JSON.parse(JSON.stringify(brushes)), destination: String(destination) }
        ]);
        return brushArchiveError;
    }
    function exportWallBrushes(brushes, destination) {
        brushArchiveCalls = brushArchiveCalls.concat([
            { kind: "wall", brushes: JSON.parse(JSON.stringify(brushes)), destination: String(destination) }
        ]);
        return brushArchiveError;
    }
    property var wallExportCalls: []
    property string wallExportError: ""
    function exportWallBrush(cells, destination) {
        wallExportCalls = wallExportCalls.concat([{cells: cells.slice(), destination: String(destination)}]);
        return wallExportError;
    }
    function previewScreenshotPath() { return screenshotPath; }
    property var spriteExportCalls: []
    function spriteExportUrl(serverId) { return Qt.resolvedUrl("../../../../build/tmp/sprite-" + serverId + ".png"); }
    function exportSprite(serverId, destination, doodad) {
        spriteExportCalls = spriteExportCalls.concat([{serverId: serverId, destination: String(destination), doodad: doodad}]);
        return "";
    }
    property var obdExportCalls: []
    function obdExportUrl(serverId) { return Qt.resolvedUrl("../../../../build/tmp/item-" + serverId + ".obd"); }
    function exportObd(serverId, destination) {
        obdExportCalls = obdExportCalls.concat([{serverId: serverId, destination: String(destination)}]);
        return "";
    }
    property QtObject generationLibrary: QtObject {
        signal stateChanged()
        onBusyChanged: stateChanged()
        property var entries: []
        property bool busy: false
        property int progress: 0
        property string status: "Ready"
        property var result: ({})
        property var lastBlueprint: ({})
        function selectProfile(profile) { return profile.length > 0; }
        function load(id) { return entries.find(e => e.id === id) || {}; }
        function capture(name,snapshot) {return {success:!!snapshot.success,id:"captured-example"};}
        function saveBlueprint(name,blueprint,id) { return {success:true}; }
        function remove(id) { return {success:true}; }
        property var learnedParameters: ({})
        property var learnedExamples: []
        function learnStyle(name, examples, prefabs, parameters) {
            learnedExamples = examples;
            learnedParameters = parameters;
            busy = true;
            result = {};
            return true;
        }
        function generate(style, blueprint, context) {
            lastBlueprint = blueprint;
            busy = true;
            result = {};
            return true;
        }
        function reviseStyle(id,roles) {return {success:false,error:"test"};}
        function saveRecipe(name,recipe) {return {success:true,id:"recipe"};}
        function attachRecipe(style,id,prefabs) {return {success:false,error:"test"};}
        function exportPackage(path) {return {success:true};}
        function importPackage(path) {return {success:true};}
        function cancel() { busy=false; }
        function importExample(name,path,region,materials) { return true; }
    }
    property QtObject tileMapGenProfiles: QtObject {
        property var profiles: []
        property int nextId: 1
        function load(id) { return profiles.find(p => p.id === id) || {}; }
        function save(profile, id) {
            const p = JSON.parse(JSON.stringify(profile));
            p.id = id || String(nextId++);
            const copy = profiles.filter(existing => existing.id !== p.id);
            copy.push(p);
            profiles = copy;
            return { success: true, profile: p };
        }
        function remove(id) {
            profiles = profiles.filter(p => p.id !== id);
            return { success: true };
        }
    }
    property QtObject tileMapGen: QtObject {
        property bool settlementAvailable: true
        property bool aiBusy: false
        property var aiStatus: ({configured:false,secure_storage:true,model:"gpt-6.1-sol"})
        signal aiPlanReady(var blueprint)
        signal aiFailed(string message)
        function refreshCapabilities() {}
        function setAiCredentials(key, remember) { aiStatus = {configured: key.length > 0, secure_storage:true, model:"gpt-6.1-sol"}; }
        function forgetAiCredentials() { aiStatus = {configured:false,secure_storage:true,model:"gpt-6.1-sol"}; }
        function requestAiPlan(prompt, options, model) { aiBusy = true; }
        function cancelAiPlan() { aiBusy = false; }
        property bool available: true
        property string generatorDirectory: "C:/github2/TileMapGenerator"
        property bool busy: false
        property bool previewReady: false
        property int progress: 0
        property int applied: 0
        property string status: ""
        property string errorDetails: ""
        property var lastOptions: ({})
        property var materialChoices: ({grounds: [{name:"cave floor",label:"cave floor",serverId:100,clientId:200,walking:true,blocking:false}, {name:"wooden floor",label:"wooden floor",serverId:102,clientId:202,walking:true,blocking:false}, {name:"rock",label:"rock",serverId:101,clientId:201,walking:false,blocking:true}], floors:["cave floor","wooden floor"], backgrounds:["rock"], walls:[], decorations:[], monsters:[]})
        signal changed()
        signal finished(bool success)
        function generationMaterials() { return materialChoices; }
        function generateMap(options, view) {
            lastOptions = options;
            busy = true;
        }
        function clearPreview() { previewReady = false; }
        function cancel() {
            busy = false;
            clearPreview();
        }
        function applyPreview() {
            ++applied;
            clearPreview();
            return "";
        }
        function exportAssets(path, down, up) { return ""; }
        function importMap(path, placement, view, x, y, z) { busy = true; }
    }
    property QtObject generatorProfiles: QtObject {
        property var profiles: []
        function load(id) { return profiles.find(p=>p.id===id); }
        function save(profile, id) {
            const p = Object.assign({}, profile);
            p.id = id || "new";
            profiles = [p];
            return { success: true, profile: p };
        }
        function remove(id) {
            profiles = [];
            return { success: true };
        }
        function importProfile(path) { return {success:false,error:"Test"}; }
        function exportProfile(profile,path) { return {success:true}; }
    }
    property QtObject luaScripts: QtObject {
        property bool busy: false
        property string lastMode: ""
        signal finished(var result)
        function generatorScripts(directory) { return ["test30.lua"]; }
        function run(path, mode, seed) {
            lastMode = mode;
            busy = true;
        }
        function runProfile(profile, info) {
            lastMode = "profile";
            busy = true;
        }
        function cancel() {
            busy = false;
            finished({ success: false, error: "Cancelled" });
        }
    }
    property var hotkeys: QtObject {
        property var commands: []
        property var bindings: ({})
        property var activeBindings: bindings
        property bool previewActive:false
        property bool capturing: false
        function resetAll() {}
        function resetShortcut(id) { return ""; }
        function setShortcut(id, shortcut) { return ""; }
        function shortcutFromKey(key, modifiers) { return ""; }
        function matches(id, key, modifiers) { return false; }
    }
    property QtObject otbmReader: QtObject {
        property bool canaryFormat: false
        function housesList() { return []; }
        function townsList() { return []; }
        property string filePath: ""
        property bool loading: false
        property int loadingProgress: 0
        property string loadingStage: ""
        property bool loaded: true
        property int undoCount: 0
        property int redoCount: 0
        property var fileHeader: ({success: false})
        function inspectFileHeader(path) { return fileHeader; }
        function reportLoadingProgress(value, stage) {
            loadingProgress = value;
            loadingStage = stage;
        }
        function finishLoading(success) { loading = false; }
        signal mapChanged()
    }
    property QtObject docMgr: QtObject {
        property string currentProfileKey: "test"
        property QtObject current:QtObject {}
        function setCurrentProfileKey(key){currentProfileKey=key;}
        signal autosaveFailed(string title, string error)
        property int undoLimit: 0
        function setUndoLimit(limit) { undoLimit = limit }
        property int recoveryCount: 0
        property var recoveries: []
        function indexOfPath(path) { return -1; }
    }
    property QtObject updateService: QtObject {
        property real downloadProgress: 0
        function cancel() { state = "available"; }
        property string currentVersion: "test"
        property string state: "upToDate"
        property string errorString:""
        property string latestVersion:""
        property bool updateAvailable: false
        function checkForUpdates() {}
    }
    property QtObject uiTheme: QtObject {
        property int uiScalePercent: 100
        property int activeUiScalePercent: 100
        readonly property bool uiScaleRestartRequired: uiScalePercent !== activeUiScalePercent
        property string style: "fluent-dark"
        property var styles: [{ id: "fluent-dark", name: "Fluent Dark" }, { id: "tibia-ui", name: "Tibia-UI" }]
        property var colorOverrides: ({})
        property string highlightedColor: ""
        signal colorsChanged()
        function classicItemTextLines(text) { return text.split("\n"); }
        function setUiColor(key, value) {
            if (!/^#[0-9a-fA-F]{6}([0-9a-fA-F]{2})?$/.test(value)) return false;
            const copy = Object.assign({}, colorOverrides);
            copy[key] = value;
            colorOverrides = copy;
            colorsChanged();
            return true;
        }
        function resetUiColor(key) {
            const copy = Object.assign({}, colorOverrides);
            delete copy[key];
            colorOverrides = copy;
            colorsChanged();
        }
        function resetUiColors() {
            colorOverrides = {};
            colorsChanged();
        }
    }
    property QtObject fileTools: QtObject {
        property string text: ""
        function findByExt(folder,ext,preferred){return folder+"/"+preferred;}
        function exists(path){return !!path && path.indexOf("missing")<0;}
        function fileName(path) { return path.split(/[\\/]/).pop(); }
        function toLocalFile(url) { return String(url); }
        function clipboardText() { return text }
        function setClipboard(value) { text = value }
    }
    property QtObject brushStore: QtObject {
        property int revision: 1
        signal brushesChanged()
        signal saveFailed(string error)
        function isPrefab(name) { return name === "Stone room" }
        function groundBrushNames() { return ["cave floor"] }
        function wallBrushNames() { return [] }
        function doodadBrushNames() { return ["rocks"] }
        function groundBrushEdit(name) { return {items: []} }
        function wallBrushEdit(name) { return [] }
        function advancedBrushNames(kind) { return [] }
        function advancedBrushEdit(kind, name) { return {} }
        function searchAliasesForServerId(id) { return [] }
        function prefabsForPalette(name) {
            return name === "Structures" ? [{name: "Stone room", lookid: 100}] : []
        }
        function prefabEdit(name) {
            return {name: name, palette: "Structures", width: 4, height: 3,
                    tiles: [{dx: 0, dy: 0, dz: 0, items: [100]}]}
        }
        function deletePrefab(name) { brushesChanged(); return true }
    }
    property QtObject tilesetStore: QtObject {
        property int revision: 1
        property string errorString: ""
        function namesFor(kind) { return kind === "doodad" ? ["Structures"] : [] }
        function isCustomOnly(kind, name) { return false }
        function itemsFor(kind, name) { return [] }
        function monstersFor(name) { return [] }
        function entriesFor(kind, name) { return itemsFor(kind, name) }
        function newTileset(kind, name) { return true }
        function deleteTileset(kind, name) { return true }
    }
    property var creatureStore: []
    property QtObject otbReader: QtObject {
        property bool generatorPreviewMetadata: false
        property bool loaded: true
        property int itemCount: 2
        function clientIdForServerId(id) { return 0 }
        function rowForServerId(id) { return generatorPreviewMetadata && (id === 100 || id === 101) ? id - 100 : -1 }
        function detailsAt(row) { return generatorPreviewMetadata ? {spriteIds:[1],itemWidth:1,itemHeight:1,layers:1} : {} }
    }
    property QtObject datReader: QtObject {
        property bool loaded: true
        property int outfitCount:0
        property bool previewSprites: false
        function outfitFramePreview(type,dir,walking,tick) { return {ids:previewSprites ? [1] : [],width:1,height:1}; }
        function outfitPreview(type) { return {ids: []}; }
    }
    property QtObject sprReader: QtObject {
        property bool generatorPreviewSprites: false
        function outfitImageSource(ids,masks,width,height,head,body,legs,feet) { return Qt.resolvedUrl("../../../../editor/qml/components/fonts/otclient-name.png"); }
        function outfitColor(index) { return "#888888"; }
        property bool loaded: true
        property int itemImagesRevision: 1
        function itemImageSourceForClientId(clientId) { return generatorPreviewSprites ? Qt.resolvedUrl("../../../../editor/ui/app-icon.png") : "" }
        function itemImageSource(spriteIds, width, height, layers) { return generatorPreviewSprites ? Qt.resolvedUrl("../../../../editor/ui/app-icon.png") : "" }
    }
    property QtObject objectEditor: QtObject {
        signal changed()
        signal objectRemoved(int category, int objectId)
        property bool loaded: true
        property int category: 0
        property int selected: 0
        property int serverId: -1
        property int revision: 1
        property bool textureEditPending: false
        property var info: ({folder: "test", version: 10.98, spriteDimension: "32x32", otb: false, durations: false})
        property var details: ({itemId: 3274, title: "Sword", itemWidth: 1, itemHeight: 1, layers: 1, frames: 1, patternX: 1, patternY: 1, patternZ: 1, spriteIds: [1], hasMarket: false, marketName: "", marketCategory: 0, marketTradeAs: 0, marketShowAs: 0, marketVocation: 0, marketLevel: 0})
        property var serverAttributes: ({})
        property var savedValuesCalls: []
        property var frameDurationData: ({})
        property var frameDurationCalls: []
        function frameDuration(category, objectId, group, frame) {
            const key = category + ":" + objectId + ":" + group + ":" + frame;
            return frameDurationData[key] || {minimum: 100, maximum: 100};
        }
        function setFrameDuration(category, objectId, group, frame, minimum, maximum) {
            const key = category + ":" + objectId + ":" + group + ":" + frame;
            let next = Object.assign({}, frameDurationData);
            next[key] = {minimum: minimum, maximum: maximum};
            frameDurationData = next;
            frameDurationCalls = frameDurationCalls.concat([{category: category, objectId: objectId, group: group, frame: frame, minimum: minimum, maximum: maximum}]);
            revision += 1;
            changed();
            return true;
        }
        function setValues(values) {
            savedValuesCalls = savedValuesCalls.concat([Object.assign({}, values)]);
            details = Object.assign({}, details, values);
            changed();
            return true;
        }
        function setValuesForObject(category, objectId, values) { return true; }
        function setServerAttributes(values) { return true; }
        property var serverCalls: []
        function setServerAttributesForClient(clientId, values) {
            serverCalls = serverCalls.concat([{clientId: clientId, values: values}]);
            return true;
        }
        function setTextureValue(group, field, value) { return true; }
        function setObjectBones(enabled, slot, x, y) {}
        function resetTextureEdit() {}
        function saveTextureEdit() { return true; }
        function createOtbFile() {}
        function createServerItem() {}
        function assignSpriteToCell(group, cell, spriteId) {}
        function beginPixelEdit(group, cell) {}
        function importObjectImage(url) {}
        function preview(category, objectId, frame, pattern, group, layer) { return ""; }
        function spriteSource(spriteId) { return ""; }
    }
}
