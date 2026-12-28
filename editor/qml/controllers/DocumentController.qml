import QtQuick
import Tibia 1.0

Item {
    id: controller
    visible: false
    width: 0
    height: 0

    required property var settings
    required property var profiles
    required property var palettes
    required property var mapView
    required property var appWindow
    required property var startupWindow
    required property var versionFolderDialog
    required property var saveDialog
    required property var closeTabConfirm
    required property var appCloseConfirm

    property int newMapGeneration: 0
    property bool started: false
    property var recentMaps: []
    property string pendingMapPath: ""
    property string pendingKey: ""
    property var pendingNewMap: null
    property string savedToast: ""
    property string activeLoadPath: ""
    property string activePreferredProfileKey: ""
    property int activeLoadOrigin: -1
    property bool waitingForAtlas: false
    property string atlasCompletionPath: ""
    property bool recoveringSession: false
    property var recoveryQueue: []
    property var activeRecovery: null
    property var recoveryFailures: []

    property bool appCloseAllowed: false
    property var appCloseSaveQueue: []
    property bool appCloseSaveAsPending: false
    signal quitRequested()

    Connections {
        target: controller.mapView
        function onMapLoadFinished(success, path, error) {
            if (path !== controller.activeLoadPath)
                return;
            const preferred = controller.activePreferredProfileKey;
            controller.activeLoadPath = "";
            controller.activePreferredProfileKey = "";
            if (!success) {
                controller.closeFailedLoadTab();
                const message = error || "Could not load map.";
                if (controller.skipFailedRecovery(message)) return;
                if (!controller.started && startupWindow && typeof startupWindow.showError === "function")
                    startupWindow.showError(message);
                else
                    controller.showToast(message);
                return;
            }
            controller.completeLoadedMap(path, preferred);
        }
        function onAtlasBuildFinished(success, error) {
            if (!controller.waitingForAtlas)
                return;
            controller.waitingForAtlas = false;
            var path = controller.atlasCompletionPath;
            controller.atlasCompletionPath = "";
            if (!success) {
                if (Backend.otbmReader.loading)
                    Backend.otbmReader.finishLoading(false);
                const message = error || "Could not build the sprite atlas";
                if (!controller.skipFailedRecovery(message)) controller.showToast(message);
                return;
            }
            controller.finalizeLoadedMap(path);
        }
        function onInitialViewReady() {
            if (Backend.otbmReader.loading)
                Backend.otbmReader.finishLoading(true);
        }
    }

    function initialize() {
        loadRecent();
        if (!profiles.catalogLoaded) profiles.load();
        palettes.load();
        Backend.docMgr.configureAutosave(settings.autosaveEnabled,
                                         settings.autosaveIntervalMinutes);
        Backend.docMgr.setUndoLimit(settings.undoLimit);
    }

    function recoverPreviousSession() {
        recoveryQueue = Backend.docMgr.recoveries.slice();
        if (recoveryQueue.length === 0)
            return;
        recoveryFailures = [];
        recoveringSession = true;
        recoverNextDocument();
    }

    function recoverNextDocument() {
        if (recoveryQueue.length === 0) {
            activeRecovery = null;
            recoveringSession = false;
            started = true;
            if (recoveryFailures.length > 0) showToast(recoveryFailures.join("\n"), 10000);
            return;
        }
        var queue = recoveryQueue.slice();
        activeRecovery = queue.shift();
        recoveryQueue = queue;
        startupWindow.beginRecoveryLoad(activeRecovery.recoveryPath);
        if (!loadEverything(activeRecovery.recoveryPath,
                            activeRecovery.profileKey || ""))
            skipFailedRecovery(savedToast);
    }

    /**
     * Moves on to the next recovered map when the current one cannot be opened; returns false outside recovery.
     * The recovery copy stays on disk, so it is offered again at the next start. The editor window
     * is still hidden here, so the reason is shown once the whole recovery has finished.
     */
    function skipFailedRecovery(reason) {
        if (!activeRecovery) return false;
        recoveryFailures = recoveryFailures.concat(
            "Could not recover " + activeRecovery.title + (reason ? ": " + reason : ""));
        activeRecovery = null;
        Qt.callLater(recoverNextDocument);
        return true;
    }

    function discardPreviousSession() {
        Backend.docMgr.discardRecoveries();
    }

    function loadRecent() {
        try {
            recentMaps = JSON.parse(settings.recentMapsJson) || [];
        } catch (e) {
            recentMaps = [];
        }
    }

    function removeRecent(path) {
        recentMaps = recentMaps.filter(p => p !== path);
        settings.recentMapsJson = JSON.stringify(recentMaps);
    }
    function addRecent(path) {
        var list = recentMaps.slice();
        var index = list.indexOf(path);
        if (index >= 0)
            list.splice(index, 1);
        list.unshift(path);
        if (list.length > 12)
            list = list.slice(0, 12);
        recentMaps = list;
        settings.recentMapsJson = JSON.stringify(list);
    }

    function showToast(message, duration = 1800) {
        savedToast = message;
        toastTimer.interval = duration;
        toastTimer.restart();
    }

    function createNewMap(key, width, height) {
        if (saving) return false;
        const generation = ++newMapGeneration;
        profiles.prepareClientVersion(key, function (success, error) {
            if (generation !== newMapGeneration) return;
            if (!success) {
                showToast(error || "Repair the client profile.");
                startupWindow.loadingMap = false;
                startupWindow.chooseClientProfile(
                    profiles.profileVer(key),
                    error || "Choose a configured client profile.",
                    function (replacement) {
                        if (replacement) controller.createNewMap(replacement, width, height);
                    }
                );
                return;
            }
            if (Backend.otbmReader.loaded || Backend.otbmReader.filePath !== "") Backend.docMgr.newDocument();
            Backend.otbmReader.newMap(
                width,
                height,
                profiles.profileVer(key),
                Backend.otbReader.majorVersion,
                Backend.otbReader.minorVersion,
                profiles.profile(key).canary ? 1 : 0
            );
            Backend.docMgr.setCurrentProfileKey(String(key));
            profiles.bindCurrentDocument(String(key));
            mapView.centerOnTile(Math.floor(width / 2), Math.floor(height / 2), 7);
            started = true;
        });
        return true;
    }

    function loadEverything(mapPath, preferredProfileKey) {
        if (saving) return false;
        if (mapPath === "") return false;
        if (activeLoadPath === mapPath) return true;

        var existing = Backend.docMgr.indexOfPath(mapPath);
        if (existing >= 0) {
            if (existing !== Backend.docMgr.currentIndex) Backend.docMgr.currentIndex = existing;
            if (Backend.docMgr.current.loaded) return completeLoadedMap(mapPath, preferredProfileKey);
        }

        const header = Backend.otbmReader.inspectFileHeader(mapPath);
        if (!header.success) {
            showToast(header.error || "Could not inspect map header.");
            return false;
        }
        if (profiles.needsProfileChoice(header.clientVersion, mapPath, preferredProfileKey)) {
            startupWindow.chooseClientProfile(
                header.clientVersion,
                "Choose a client profile for this map.",
                function (key) {
                    if (key) {
                        profiles.rememberMapProfile(mapPath, key);
                        controller.loadEverything(mapPath, key);
                    } else controller.skipFailedRecovery("No client profile was chosen.");
                }
            );
            return true;
        }
        activeLoadPath = mapPath;
        activePreferredProfileKey =
            preferredProfileKey === undefined || preferredProfileKey === null
                ? ""
                : String(preferredProfileKey);
        profiles.prepareClientForMap(
            header.clientVersion,
            mapPath,
            preferredProfileKey,
            function (success, error) {
                if (activeLoadPath !== mapPath) return;
                if (!success) {
                    activeLoadPath = "";
                    activePreferredProfileKey = "";
                    showToast(error || "Client loading failed.");
                    startupWindow.chooseClientProfile(
                        header.clientVersion,
                        error || "Repair or choose a client profile.",
                        function (key) {
                            if (key) {
                                profiles.rememberMapProfile(mapPath, key);
                                controller.loadEverything(mapPath, key);
                            } else controller.skipFailedRecovery(error);
                        }
                    );
                    return;
                }
                if (
                    !!header.canary !==
                    !!(profiles.activeConfiguration && profiles.activeConfiguration.canary)
                ) {
                    activeLoadPath = "";
                    activePreferredProfileKey = "";
                    startupWindow.loadingMap = false;
                    const message =
                        "The map format and the profile Canary option do not match. Choose a compatible profile.";
                    if (!skipFailedRecovery(message)) showToast(message);
                    return;
                }
                activeLoadOrigin = -1;
                if (Backend.otbmReader.loaded && Backend.otbmReader.filePath !== mapPath) {
                    activeLoadOrigin = Backend.docMgr.currentIndex;
                    Backend.docMgr.newDocument();
                }
                if (!mapView.loadMap(mapPath)) {
                    activeLoadPath = "";
                    activePreferredProfileKey = "";
                    closeFailedLoadTab();
                    startupWindow.loadingMap = false;
                    if (!skipFailedRecovery("Could not begin loading map.")) showToast("Could not begin loading map.");
                }
            }
        );
        return true;
    }

    /** Drops the tab that was opened for a map that could not be read and returns to the previous map. */
    function closeFailedLoadTab() {
        const origin = activeLoadOrigin;
        activeLoadOrigin = -1;
        if (origin < 0 || Backend.docMgr.current.loaded) return;
        const failed = Backend.docMgr.currentIndex;
        Backend.docMgr.currentIndex = origin;
        Backend.docMgr.closeDocument(failed);
    }

    function requestClientFolder(mapPath, preferredProfileKey, version) {
        if (Backend.otbmReader.loading)
            Backend.otbmReader.finishLoading(false);
        pendingMapPath = mapPath;
        var detectedVersion = version > 0 ? version : 772;
        var requestedKey = preferredProfileKey === undefined || preferredProfileKey === null ? "" : String(preferredProfileKey);
        pendingKey = requestedKey !== "" && profiles.profileMatchesVersion(requestedKey, detectedVersion)
                     ? requestedKey : profiles.resolveKeyForVersion(detectedVersion);
        if (started)
            versionFolderDialog.open();
        else
            startupWindow.openVersionFolderDialog();
    }

    function completeLoadedMap(mapPath, preferredProfileKey) {
        const reader = Backend.otbmReader;
        profiles.prepareClientLoaded(reader, preferredProfileKey, function(success, error) {
            if (Backend.otbmReader !== reader || reader.filePath !== mapPath) return;
            if (!success) {
                if (skipFailedRecovery(error || "Client loading failed.")) return;
                showToast(error || "Client loading failed.");
                requestClientFolder(mapPath, preferredProfileKey, reader.suggestedClientVersion());
                return;
            }
            if (mapView.atlasBuilding) {
                waitingForAtlas = true;
                atlasCompletionPath = mapPath;
            } else finalizeLoadedMap(mapPath);
        });
        return true;
    }

    function finalizeLoadedMap(mapPath) {
        if (activeRecovery && activeRecovery.recoveryPath === mapPath) {
            var recovery = activeRecovery;
            Backend.docMgr.adoptCurrentRecovery(recovery.id,
                                                recovery.originalPath || "");
            Backend.docMgr.setCurrentProfileKey(profiles.loadedClientKey);
            if (recovery.originalPath) {
                profiles.rememberMapProfile(recovery.originalPath,
                                            profiles.loadedClientKey);
                addRecent(recovery.originalPath);
            }
            if (Backend.otbmReader.loading)
                Backend.otbmReader.finishLoading(true);
            activeRecovery = null;
            Qt.callLater(recoverNextDocument);
            return true;
        }
        profiles.rememberMapProfile(mapPath, profiles.loadedClientKey);
        Backend.docMgr.setCurrentProfileKey(profiles.loadedClientKey);
        addRecent(mapPath);
        started = true;
        if (Backend.otbmReader.loading) {
            Backend.otbmReader.reportLoadingProgress(99, "Rendering initial view...");
            mapView.awaitInitialView();
        }
        return true;
    }

    function onVersionFolderPicked(folderUrl) {
        var folder = Backend.fileTools.toLocalFile(folderUrl);
        if (!folder)
            return;
        var pickedKey = pendingKey;
        profiles.setVersionFolder(pickedKey, folder);
        var mapPath = pendingMapPath;
        pendingMapPath = "";
        pendingKey = "";
        if (mapPath !== "") {
            if (Backend.otbmReader.loaded && Backend.otbmReader.filePath === mapPath)
                completeLoadedMap(mapPath, pickedKey);
            else
                loadEverything(mapPath, pickedKey);
        } else if (pendingNewMap) {
            var newMap = pendingNewMap;
            pendingNewMap = null;
            createNewMap(newMap.key, newMap.w, newMap.h);
        }
    }

    property bool saving: false
    property string savingFileName: ""
    property var pendingSaveAction: null
    property var pendingSaveAbort: null
    property var saveFrameToken: 0

    /**
     * Writes the map once the saving overlay is on screen. Missing client files do not block it, because
     * the map is already in memory; only a first-generation OTBM needs its own item definitions to be written.
     */
    function queueSave(reader, path, completed) {
        if (saving) return false;
        savingFileName = Backend.fileTools.fileName(path);
        saving = true;
        let finished = false;
        const finish = function (success, error) {
            if (finished) return;
            finished = true;
            pendingSaveAction = null;
            pendingSaveAbort = null;
            saveFrameToken = 0;
            saving = false;
            completed(success, error || "");
        };
        pendingSaveAbort = finish;
        profiles.prepareClientLoaded(reader, undefined, function (success, error) {
            if (Backend.otbmReader !== reader) {
                finish(false, "The active document changed before saving.");
                return;
            }
            const clientReady = success || profiles.hasLoadedClientFor(reader);
            if (!clientReady && reader.otbmVersion === 0) {
                finish(false, error || "Client loading failed.");
                return;
            }
            const version = profiles.loadedClientVersion;
            const major = Backend.otbReader.majorVersion,
                minor = Backend.otbReader.minorVersion;
            pendingSaveAction = function () {
                if (Backend.otbmReader !== reader) {
                    finish(false, "The active document changed before saving.");
                    return;
                }
                try {
                    if (clientReady) reader.applyClientVersions(version, major, minor);
                    const saved = reader.saveFile(path);
                    if (saved && clientReady) profiles.rememberMapProfile(path, profiles.loadedClientKey);
                    finish(saved, saved ? "" : reader.errorString || "Could not save map.");
                } catch (error) {
                    finish(false, String(error));
                }
            };
            saveFrameToken = appWindow.requestPresentedFrame();
            if (!saveFrameToken) finish(false, "Restore the editor window before saving.");
        });
        return true;
    }

    function afterPresentedFrame(token) {
        if (!saving || !pendingSaveAction || token !== saveFrameToken) return;
        if (appWindow.editorPresented === false) {
            saveFrameToken = appWindow.requestPresentedFrame();
            if (!saveFrameToken) pendingSaveAbort(false, "Restore the editor window before saving.");
            return;
        }
        const action = pendingSaveAction;
        pendingSaveAction = null;
        saveFrameToken = 0;
        action();
    }

    function saveMap() {
        if (saving) return false;
        const reader = Backend.otbmReader;
        if (reader.filePath === "") {
            saveDialog.open();
            return true;
        }
        const path = reader.filePath;
        return queueSave(reader, path, function (success, error) {
            showToast(success ? "Saved: " + Backend.fileTools.fileName(path) : error);
        });
    }

    function handleSaveAsAccepted(fileUrl) {
        if (saving) return;
        const reader = Backend.otbmReader;
        const path = Backend.fileTools.toLocalFile(fileUrl);
        queueSave(reader, path, function(success, error) {
            if (success) {
                addRecent(path);
                showToast("Saved: " + Backend.fileTools.fileName(path));
                if (appCloseSaveAsPending) {
                    appCloseSaveAsPending = false;
                    Qt.callLater(saveNextAndClose);
                }
            } else if (appCloseSaveAsPending) abortSaveAllAndClose(error);
            else showToast(error);
        });
    }

    function handleSaveAsRejected() {
        if (appCloseSaveAsPending)
            abortSaveAllAndClose("");
    }

    function closeTab(index) {
        if (saving) return;
        var tab = Backend.docMgr.tabs[index];
        if (tab && tab.dirty) {
            closeTabConfirm.tabIndex = index;
            closeTabConfirm.message = "Map \"" + tab.title + "\" has unsaved changes.\nClose without saving?";
            closeTabConfirm.open();
        } else {
            doCloseTab(index);
        }
    }

    function doCloseTab(index) {
        if (saving) return;
        if (Backend.docMgr.closeDocument(index)) started = false;
        else
            profiles.prepareClientLoaded(Backend.docMgr.current, undefined, function (success, error) {
                if (!success) controller.showToast(error);
            });
    }

    function dirtyTabIndices() {
        var result = [];
        var tabs = Backend.docMgr.tabs;
        for (var i = 0; i < tabs.length; ++i)
            if (tabs[i].dirty)
                result.push(i);
        return result;
    }

    function appCloseMessage(indices) {
        var tabs = Backend.docMgr.tabs;
        var names = [];
        var shown = Math.min(indices.length, 8);
        for (var i = 0; i < shown; ++i) names.push("- " + tabs[indices[i]].title);
        if (indices.length > shown) names.push("- ... and " + (indices.length - shown) + " more");
        return (
            "Unsaved changes exist in " +
            indices.length +
            (indices.length === 1 ? " map:" : " maps:") +
            "\n\n" +
            names.join("\n") +
            "\n\nWhat would you like to do?"
        );
    }

    function requestAppClose() {
        if (saving || appCloseAllowed || appCloseConfirm.visible || appCloseSaveAsPending)
            return;
        var dirty = dirtyTabIndices();
        if (dirty.length === 0) {
            finishAppClose();
            return;
        }
        appCloseConfirm.message = appCloseMessage(dirty);
        appCloseConfirm.open();
    }

    function finishAppClose() {
        if (appCloseAllowed) return;
        appCloseAllowed = true;
        appWindow.close();
        // A floating preview or tool window can prevent implicit application exit.
        quitRequested();
    }

    function abortSaveAllAndClose(message) {
        appCloseSaveQueue = [];
        appCloseSaveAsPending = false;
        if (message && message.length > 0)
            showToast(message);
    }

    function beginSaveAllAndClose() {
        if (saving) return;
        appCloseSaveQueue = dirtyTabIndices();
        saveNextAndClose();
    }

    function saveNextAndClose() {
        if (appCloseSaveQueue.length === 0) {
            finishAppClose();
            return;
        }

        var queue = appCloseSaveQueue.slice();
        var index = queue.shift();
        appCloseSaveQueue = queue;
        var tab = Backend.docMgr.tabs[index];
        if (!tab || !tab.dirty) {
            Qt.callLater(saveNextAndClose);
            return;
        }

        Backend.docMgr.currentIndex = index;
        var reader = Backend.docMgr.current;
        if (!reader) {
            abortSaveAllAndClose("Not all maps were saved");
            return;
        }
        if (reader.filePath === "") {
            appCloseSaveAsPending = true;
            saveDialog.open();
            return;
        }
        queueSave(reader, reader.filePath, function (success, error) {
            if (!success) {
                abortSaveAllAndClose(error || "Not all maps were saved");
                return;
            }
            Qt.callLater(saveNextAndClose);
        });
    }

    Connections {
        target: Backend.docMgr
        function onCurrentChanged() {
            if (Backend.docMgr.current && Backend.docMgr.current.loaded)
                controller.profiles.prepareClientLoaded(
                    Backend.docMgr.current,
                    undefined,
                    function (success, error) {
                        if (!success) controller.showToast(error);
                    }
                );
        }
        function onAutosaveFailed(title, error) {
            controller.showToast("Autosave failed"
                                 + (title ? " for " + title : "")
                                 + ": " + error);
        }
    }

    Connections {
        target: Backend.tilesetStore
        function onErrorStringChanged() {
            if (Backend.tilesetStore.errorString.length > 0)
                controller.showToast(Backend.tilesetStore.errorString);
        }
    }

    Connections {
        target: Backend.brushStore
        function onSaveFailed(error) { controller.showToast(error, 5000); }
    }

    Timer {
        id: toastTimer
        interval: 1800
        onTriggered: controller.savedToast = ""
    }
}
