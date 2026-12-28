import "../themes/fluent/Colors.js" as Colors
import QtQuick
import Tibia 1.0
import QtQuick.Controls
import QtQuick.Layouts
import "../style"
import "../themes/tibia" as TibiaSkin

Item {
    id: inspector
    objectName: "objectInspector"
    property string selectedKey: ""
    property string projectKey: ""
    /** Unapplied client values of the objects that are not selected, by key. */
    property var pendingDrafts: ({})
    /** Unapplied server attributes of the items that are not selected, by key. */
    property var pendingServerDrafts: ({})
    readonly property bool isItem: Backend.objectEditor.category === 0
    readonly property bool isOutfit: Backend.objectEditor.category === 1
    readonly property bool editable: Backend.objectEditor.loaded && inspector.isItem && Backend.objectEditor.selected >= 0
    readonly property int spriteSize: Number(String(Backend.objectEditor.info.spriteDimension || "32x32").split("x")[0]) || 32
    function showProperties() {
        tabIndex = 0;
        forceActiveFocus();
    }
    /** Light and offset are DAT attributes of every object category; the other properties exist only on items. */
    readonly property var sharedAttributeFields: ["hasLight", "lightLevel", "lightColor", "hasOffset", "offsetX", "offsetY"]
    /** Clients before 7.55 store no pattern Z and always offset objects by 8 px. */
    readonly property bool legacyLayout: clientVersion < 755
    function fieldEditable(field) {
        if (legacyLayout && ["offsetX", "offsetY", "patternZ"].indexOf(field) >= 0)
            return false;
        if (editable)
            return true;
        return Backend.objectEditor.loaded && Backend.objectEditor.selected >= 0 && sharedAttributeFields.indexOf(field) >= 0;
    }
    readonly property bool clientChangesPending: (Backend.objectEditor.loaded && Backend.objectEditor.selected >= 0 && Object.keys(changes).length > 0) || Backend.objectEditor.textureEditPending
    readonly property bool serverChangesPending: Backend.objectEditor.serverId >= 0 && Object.keys(serverChanges).length > 0
    readonly property bool hasPendingChanges: clientChangesPending || serverChangesPending
    /** Keys ("category:clientId") of every object with unapplied edits, the selected one included. */
    readonly property var pendingObjectKeys: {
        let keys = {};
        for (const key in pendingDrafts)
            keys[key] = true;
        for (const key in pendingServerDrafts)
            keys[key] = true;
        if (hasPendingChanges && selectedKey.length)
            keys[selectedKey] = true;
        return keys;
    }
    readonly property int pendingObjectCount: Object.keys(pendingObjectKeys).length
    /** Applies the unapplied edits of the selected object and of every other edited item; false when one was rejected. */
    function applyPending() {
        if (clientChangesPending)
            saveDraft();
        if (saveError.length)
            return false;
        if (serverChangesPending)
            saveServer();
        if (saveError.length)
            return false;
        let remaining = Object.assign({}, pendingDrafts);
        for (const key in pendingDrafts) {
            const [category, objectId] = key.split(":").map(Number);
            if (!Backend.objectEditor.setValuesForObject(category, objectId, pendingDrafts[key])) {
                saveError = "Could not save the values of object " + objectId + ".";
                break;
            }
            delete remaining[key];
        }
        pendingDrafts = remaining;
        return saveError.length === 0 && applyServerDrafts();
    }
    function applyServerDrafts() {
        let remaining = Object.assign({}, pendingServerDrafts);
        for (const key in pendingServerDrafts) {
            const objectId = Number(key.split(":")[1]);
            if (!Backend.objectEditor.setServerAttributesForClient(objectId, pendingServerDrafts[key])) {
                saveError = "Could not save the server attributes of object " + objectId + ".";
                break;
            }
            delete remaining[key];
        }
        pendingServerDrafts = remaining;
        return saveError.length === 0;
    }
    /** Copy of `drafts` in which `key` holds `values`, or is left out when there are none. */
    function withDraft(drafts, key, values) {
        let next = Object.assign({}, drafts);
        if (Object.keys(values).length)
            next[key] = values;
        else
            delete next[key];
        return next;
    }
    /** Drops the unapplied edits of an object that no longer exists. */
    function discardDraft(key) {
        if (key === selectedKey) {
            changes = ({});
            serverChanges = ({});
            saveError = "";
        }
        pendingDrafts = withDraft(pendingDrafts, key, {});
        pendingServerDrafts = withDraft(pendingServerDrafts, key, {});
    }
    function syncSelection() {
        if (tabIndex === 1 && (!isItem || !Boolean(Backend.objectEditor.info.otb)))
            tabIndex = 0;
        let folder = String(Backend.objectEditor.info.folder || "");
        if (folder !== projectKey) {
            projectKey = folder;
            selectedKey = "";
            pendingDrafts = ({});
            pendingServerDrafts = ({});
            changes = ({});
            serverChanges = ({});
        }
        let key = Backend.objectEditor.category + ":" + (Backend.objectEditor.details.itemId ?? "");
        if (key !== selectedKey) {
            if (selectedKey.length) {
                pendingDrafts = withDraft(pendingDrafts, selectedKey, changes);
                pendingServerDrafts = withDraft(pendingServerDrafts, selectedKey, serverChanges);
            }
            selectedKey = key;
            changes = pendingDrafts[key] || ({});
            serverChanges = pendingServerDrafts[key] || ({});
            pendingDrafts = withDraft(pendingDrafts, key, {});
            pendingServerDrafts = withDraft(pendingServerDrafts, key, {});
            serverDraft = Object.assign({}, Backend.objectEditor.serverAttributes, serverChanges);
            saveError = "";
            previewFrame = 0;
            outfitGroup = 0;
            outfitLayer = 0;
            outfitDirection = 2;
            animate = false;
        }
        draft = Object.assign({}, Backend.objectEditor.details, changes);
    }
    Connections {
        target: Backend.objectEditor
        function onObjectRemoved(category, objectId) {
            inspector.discardDraft(category + ":" + objectId);
        }
        function onChanged() {
            inspector.syncSelection();
            inspector.syncDurationFields();
            if (Object.keys(inspector.serverChanges).length === 0 || Backend.objectEditor.serverId < 0)
                inspector.resetServer();
        }
    }
    Component.onCompleted: {
        syncSelection();
        syncDurationFields();
        resetServer();
    }
    property var draft: ({})
    property var changes: ({})
    property var serverDraft: ({})
    property var serverChanges: ({})
    /** 0: client (.dat) properties, 1: server (.otb) attributes. */
    property int tabIndex: 0
    /** The object workspace; holds the selected sprite and the sprite library toggle. */
    property var owner: null
    /** Puts the preview above the properties instead of beside them, for a narrow object workspace. */
    property bool stacked: false
    /** The texture fields take several rows when stacked, so they stay folded until asked for. */
    property bool textureFieldsOpen: false
    readonly property string previewSummary: {
        if (!Backend.objectEditor.loaded || Backend.objectEditor.selected < 0)
            return "";
        const group = inspector.activeFrameGroup;
        let parts = ["Zoom " + inspector.textureZoom + "×", (group.itemWidth || 1) + "×" + (group.itemHeight || 1) + " tiles", inspector.patternCount + " pattern(s)", (group.frames || 1) + " frame(s)"];
        if (inspector.draft.hasOffset)
            parts.push("offset " + (inspector.draft.offsetX || 0) + "," + (inspector.draft.offsetY || 0));
        parts.push(inspector.spriteSize + " px sprites");
        return parts.join(" · ");
    }
    readonly property string headerText: {
        if (Backend.objectEditor.selected < 0)
            return "";
        const name = String(inspector.serverDraft.name || "");
        let text = (name.length ? name : String(Backend.objectEditor.details.title || "")) + " · client " + (Backend.objectEditor.details.itemId ?? "");
        if (inspector.isItem && Backend.objectEditor.serverId >= 0)
            text += " · server " + Backend.objectEditor.serverId;
        return text;
    }
    readonly property var currentSpriteIds: {
        const revision = Backend.objectEditor.revision;
        return inspector.activeFrameGroup.spriteIds || [];
    }
    /** Fit picks the largest zoom that shows every displayed pattern; a fixed zoom turns it off. */
    property bool fitZoom: true
    property int manualZoom: 2
    readonly property int textureZoom: fitZoom ? fittedZoom : manualZoom
    readonly property int fittedZoom: {
        const tileWidth = Math.max(1, Number(inspector.activeFrameGroup.itemWidth) || 1) * inspector.spriteSize;
        const tileHeight = Math.max(1, Number(inspector.activeFrameGroup.itemHeight) || 1) * inspector.spriteSize;
        const rows = Math.ceil(inspector.shownPatternCount / inspector.previewColumns);
        const contentWidth = tileWidth * inspector.previewColumns;
        const contentHeight = tileHeight * rows;
        const availableWidth = previewFlick.width - 16;
        const availableHeight = previewFlick.height - 16;
        for (const zoom of [8, 4, 2]) {
            if (contentWidth * zoom <= availableWidth && contentHeight * zoom <= availableHeight)
                return zoom;
        }
        return 1;
    }
    property bool editPixelsMode: false
    property int previewFrame: 0
    property int outfitGroup: 0
    property int outfitLayer: 0
    property int outfitDirection: 2
    /** DAT stores bones as North, South, East, West; the direction arrows run North, East, South, West, as in Object Builder. */
    readonly property int boneSlot: [0, 2, 1, 3][outfitDirection]
    readonly property var activeFrameGroup: frameGroupOf(inspector.draft)
    readonly property var savedFrameGroup: frameGroupOf(Backend.objectEditor.details)
    readonly property int patternColumns: Math.max(1, Number(inspector.activeFrameGroup.patternX || 1))
    readonly property int patternCount: inspector.patternColumns * Math.max(1, Number(inspector.activeFrameGroup.patternY || 1)) * Math.max(1, Number(inspector.activeFrameGroup.patternZ || 1))
    readonly property int previewColumns: inspector.isOutfit ? 1 : inspector.patternColumns
    readonly property int shownPatternCount: inspector.isOutfit ? 1 : Math.min(256, inspector.patternCount)
    readonly property int savedPatternCount: {
        const group = inspector.savedFrameGroup;
        const patternX = Math.max(1, Number(group.patternX || 1));
        const patternY = Math.max(1, Number(group.patternY || 1));
        const patternZ = Math.max(1, Number(group.patternZ || 1));
        return patternX * patternY * patternZ;
    }
    /** Selected outfit frame group of an object's details, or the details themselves for other objects. */
    function frameGroupOf(details) {
        const groups = details.frameGroups;
        if (!inspector.isOutfit || !groups || !groups.length)
            return details;
        return groups[Math.min(inspector.outfitGroup, groups.length - 1)];
    }
    readonly property real patternCellWidth: Math.max(1, Number(inspector.activeFrameGroup.itemWidth) || 1) * inspector.spriteSize * inspector.textureZoom
    readonly property real patternCellHeight: Math.max(1, Number(inspector.activeFrameGroup.itemHeight) || 1) * inspector.spriteSize * inspector.textureZoom
    readonly property int outfitPattern: inspector.isOutfit ? Math.min(inspector.outfitDirection, Math.max(0, Number(inspector.activeFrameGroup.patternX || 1) - 1)) : 0
    property bool cropVisible: false
    property bool gridVisible: true
    property bool filmVisible: false
    property bool animate: false
    property string saveError: ""
    onPreviewFrameChanged: syncDurationFields()
    onOutfitGroupChanged: syncDurationFields()
    function syncDurationFields() {
        let data = Backend.objectEditor.frameDuration(Backend.objectEditor.category, Number(Backend.objectEditor.details.itemId || 0), inspector.isOutfit ? outfitGroup : 0, previewFrame);
        minimumDuration.value = Number(data.minimum || 100);
        maximumDuration.value = Number(data.maximum || 100);
    }
    function applyFrameDuration(changedField) {
        if (!Backend.objectEditor.loaded || !Boolean(Backend.objectEditor.info.durations))
            return;
        if (minimumDuration.value > maximumDuration.value) {
            if (changedField === "minimum")
                maximumDuration.value = minimumDuration.value;
            else
                minimumDuration.value = maximumDuration.value;
        }
        const objectId = Number(Backend.objectEditor.details.itemId || 0);
        const group = inspector.isOutfit ? outfitGroup : 0;
        if (!Backend.objectEditor.setFrameDuration(Backend.objectEditor.category, objectId, group, previewFrame, minimumDuration.value, maximumDuration.value))
            syncDurationFields();
    }
    function totalDuration(field) {
        let revision = Backend.objectEditor.revision;
        let frames = Math.max(1, Number(inspector.activeFrameGroup.frames || 1));
        let total = 0;
        for (let frame = 0; frame < frames; ++frame) {
            let duration = Backend.objectEditor.frameDuration(Backend.objectEditor.category, Number(Backend.objectEditor.details.itemId || 0), inspector.isOutfit ? outfitGroup : 0, frame);
            total += Number(duration[field] || 100);
        }
        return total;
    }
    readonly property int clientVersion: Math.round(Number(Backend.objectEditor.info.version || 0) * 100)
    function edit(key, value) {
        let next = Object.assign({}, draft);
        next[key] = value;
        draft = next;
        let pending = Object.assign({}, changes);
        pending[key] = value;
        changes = pending;
        saveError = "";
    }
    function resetDraft() {
        if (Backend.objectEditor.textureEditPending)
            Backend.objectEditor.resetTextureEdit();
        draft = Object.assign({}, Backend.objectEditor.details);
        changes = ({});
        saveError = "";
        previewFrame = Math.min(previewFrame, (draft.frames || 1) - 1);
    }
    function saveDraft() {
        if (Object.keys(changes).length && !Backend.objectEditor.setValues(changes)) {
            saveError = "Could not save these values. Check the selected DAT version and field limits.";
            return;
        }
        if (Backend.objectEditor.textureEditPending && !Backend.objectEditor.saveTextureEdit()) {
            saveError = "Could not save the texture changes.";
            return;
        }
        resetDraft();
    }
    function editServer(key, value) {
        let next = Object.assign({}, serverDraft);
        next[key] = value;
        serverDraft = next;
        let pending = Object.assign({}, serverChanges);
        pending[key] = value;
        serverChanges = pending;
        saveError = "";
    }
    function resetServer() {
        serverDraft = Object.assign({}, Backend.objectEditor.serverAttributes);
        serverChanges = ({});
        saveError = "";
    }
    function saveServer() {
        if (Backend.objectEditor.setServerAttributes(serverChanges))
            resetServer();
        else
            saveError = "Could not save server attributes.";
    }
    function paletteColor(value) {
        let n = Number(value);
        return n <= 0 || n >= 216 ? "#000000" : Qt.rgba(Math.floor(n / 36) % 6 / 5, Math.floor(n / 6) % 6 / 5, n % 6 / 5, 1);
    }
    function openColorPicker(field) {
        if (!inspector.fieldEditable(field) || (field !== "lightColor" && field !== "minimapColor"))
            return;
        colorPicker.field = field;
        colorPicker.selectedIndex = Math.max(0, Math.min(215, Number(inspector.draft[field] || 0)));
        colorPicker.open();
    }
    function placement(value) {
        edit("isGroundBorder", value === 1 && !legacyLayout);
        edit("isOnBottom", value === 2);
        edit("isOnTop", value === 3);
    }
    function leftFlags() {
        let flags = [["Container", "isContainer"], ["Stackable", "isStackable"], ["Force Use", "forceUse"], ["Multi Use", "isUseable"]];
        if (clientVersion >= 780 && clientVersion <= 854)
            flags.push(["Chargeable", "chargeable"]);
        return flags.concat([["Fluid Container", "isFluidContainer"], ["Fluid", "isFluid"], ["Unpassable", "isUnpassable"], ["Unmovable", "isUnmoveable"], ["Block Missile", "blocksMissiles"], ["Block Pathfinder", "blocksPathfinder"]]);
    }
    function rightFlags() {
        let flags = [];
        if (clientVersion >= 1010)
            flags.push(["No Move Animation", "noMoveAnimation"]);
        flags.push(["Pickupable", "isPickupable"]);
        if (clientVersion >= 740)
            flags.push(["Hangable", "isHangable"], ["Hook East", "isHorizontal"], ["Hook South", "isVertical"]);
        flags.push(["Rotatable", "isRotatable"]);
        if (clientVersion >= 780)
            flags.push(["Don't Hide", "dontHide"]);
        if (clientVersion >= 860)
            flags.push(["Translucent", "isTranslucent"]);
        flags.push(["Lying Object", "isLyingObject"], ["Full Ground", "fullGround"]);
        if (clientVersion >= 780)
            flags.push(["Ignore Look", "ignoreLook"]);
        if (clientVersion >= 710 && clientVersion <= 854)
            flags.push(["Floor Change", "floorChange"]);
        if (clientVersion >= 1021)
            flags.push(["Useable", "usable"]);
        if ((clientVersion >= 710 && clientVersion <= 792) || clientVersion >= 1092)
            flags.push(["Wrappable", "wrappable"], ["Unwrappable", "unwrappable"]);
        return flags;
    }
    Timer {
        interval: {
            let revision = Backend.objectEditor.revision;
            let duration = Backend.objectEditor.frameDuration(Backend.objectEditor.category, Number(Backend.objectEditor.details.itemId || 0), inspector.isOutfit ? inspector.outfitGroup : 0, inspector.previewFrame);
            return Math.max(1, Math.round((Number(duration.minimum || 150) + Number(duration.maximum || 150)) / 2));
        }
        repeat: true
        running: inspector.visible && inspector.animate && (inspector.activeFrameGroup.frames || 1) > 1
        onTriggered: inspector.previewFrame = (inspector.previewFrame + 1) % inspector.activeFrameGroup.frames
    }

    component NumberField: RowLayout {
        id: numberField
        property string caption
        property string field
        property int minimum: 0
        property int maximum: 65535
        property bool available: true
        property bool textureField: false
        property var dataSource: inspector.draft
        /** Caption width: -1 sizes it to the text, 0 hides the caption. */
        property int labelWidth: 120
        property int fieldWidth: 144
        spacing: 6
        Label {
            visible: numberField.labelWidth !== 0
            text: caption
            color: Colors.c("muted")
            Layout.preferredWidth: numberField.labelWidth > 0 ? numberField.labelWidth : implicitWidth
        }
        DmeSpinBox {
            id: numberSpin
            from: minimum
            to: maximum
            value: dataSource[field] ?? minimum
            enabled: available && (inspector.fieldEditable(numberField.field) || (textureField && Backend.objectEditor.loaded && Backend.objectEditor.selected >= 0))
            Layout.preferredWidth: numberField.fieldWidth
            onValueModified: {
                const value = numberSpin.value;
                numberSpin.value = Qt.binding(() => numberField.dataSource[numberField.field] ?? numberField.minimum);
                if (textureField && !inspector.isItem) {
                    if (Backend.objectEditor.setTextureValue(inspector.outfitGroup, field, value)) {
                        inspector.saveError = "";
                        if (field === "frameGroupCount" && inspector.outfitGroup >= value)
                            inspector.outfitGroup = 0;
                        if (field === "frames" && inspector.previewFrame >= value)
                            inspector.previewFrame = 0;
                        if (field === "layers" && inspector.outfitLayer >= value)
                            inspector.outfitLayer = 0;
                    } else
                        inspector.saveError = "Could not update the selected texture pattern.";
                } else
                    inspector.edit(field, value);
            }
        }
        Rectangle {
            objectName: numberField.field === "lightColor" ? "lightColorSwatch" : "automapColorSwatch"
            visible: numberField.field === "lightColor" || numberField.field === "minimapColor"
            implicitWidth: 26
            implicitHeight: 20
            color: inspector.paletteColor(inspector.draft[numberField.field] || 0)
            border.color: Colors.c("placeholder")
            opacity: numberField.available ? 1 : 0.4
            MouseArea {
                anchors.fill: parent
                enabled: inspector.fieldEditable(numberField.field) && numberField.available
                cursorShape: Qt.PointingHandCursor
                onClicked: inspector.openColorPicker(numberField.field)
            }
        }
    }
    component ChoiceField: RowLayout {
        id: choiceRow
        property string caption
        property string field
        property var choices
        property bool available: true
        property bool wide: false
        property int labelWidth: 120
        Layout.fillWidth: wide
        Label {
            visible: choiceRow.labelWidth !== 0
            text: choiceRow.caption
            color: Colors.c("muted")
            Layout.preferredWidth: choiceRow.labelWidth
        }
        DmeComboBox {
            id: choiceBox
            readonly property int storedValue: Number(inspector.draft[choiceRow.field] || 0)
            Layout.fillWidth: choiceRow.wide
            Layout.preferredWidth: 170
            enabled: inspector.editable && choiceRow.available
            model: choiceBox.storedValue < choiceRow.choices.length ? choiceRow.choices : choiceRow.choices.concat([String(choiceBox.storedValue)])
            currentIndex: Math.min(choiceBox.storedValue, model.length - 1)
            onActivated: index => {
                if (index < choiceRow.choices.length)
                    inspector.edit(choiceRow.field, index);
                currentIndex = Qt.binding(() => Math.min(choiceBox.storedValue, choiceBox.model.length - 1));
            }
        }
    }
    /** Square check box used for flags; with `field` set it edits that draft flag. */
    component FlagBox: DmeCheckBox {
        property string field: ""
        implicitHeight: 22
        enabled: field.length === 0 || inspector.fieldEditable(field)
        checked: field.length > 0 && Boolean(inspector.draft[field])
        onClicked: if (field.length > 0)
            inspector.edit(field, !checked)
        opacity: enabled ? 1 : 0.45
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
    /** One attribute: a flag that enables it, followed by its value fields. */
    component AttributeRow: RowLayout {
        id: attributeRow
        property string caption
        property string field
        default property alias fields: attributeFields.data
        spacing: 6
        FlagBox {
            text: attributeRow.caption
            field: attributeRow.field
            Layout.preferredWidth: 110
        }
        RowLayout {
            id: attributeFields
            spacing: 8
        }
    }

    SplitView {
        id: inspectorSplit
        anchors.fill: parent
        orientation: inspector.stacked ? Qt.Vertical : Qt.Horizontal
        handle: Rectangle {
            implicitWidth: 6
            implicitHeight: 6
            color: "transparent"
            Rectangle {
                anchors.centerIn: parent
                width: inspector.stacked ? 28 : 2
                height: inspector.stacked ? 2 : 28
                radius: 1
                color: SplitHandle.hovered ? Colors.c("accent") : Colors.c("border")
            }
        }
        Panel {
            id: previewPanel
            objectName: "objectPreviewPanel"
            title: "Preview" + (Backend.objectEditor.details.itemId !== undefined ? " — " + ["Item", "Outfit", "Effect", "Missile"][Backend.objectEditor.category] + " " + Backend.objectEditor.details.itemId : "")
            SplitView.fillWidth: true
            SplitView.minimumWidth: inspector.stacked ? 0 : 380
            SplitView.preferredHeight: inspector.height * 0.5
            SplitView.minimumHeight: inspector.stacked ? Math.min(previewLayout.implicitHeight + 46, inspector.height - 180) : 0
            ColumnLayout {
                id: previewLayout
                anchors.fill: parent
                spacing: 6
                Label {
                    Layout.fillWidth: true
                    text: inspector.previewSummary
                    color: Colors.c("muted")
                    elide: Text.ElideRight
                }
                Flow {
                    objectName: "objectPreviewOptions"
                    Layout.fillWidth: true
                    spacing: 6
                    Repeater {
                        model: inspector.isOutfit ? [["↑", "North"], ["→", "East"], ["↓", "South"], ["←", "West"]] : []
                        Tool {
                            required property int index
                            required property var modelData
                            text: modelData[0]
                            tip: modelData[1]
                            checked: inspector.outfitDirection === index
                            implicitWidth: 25
                            implicitHeight: 25
                            padding: 2
                            onClicked: inspector.outfitDirection = index
                        }
                    }
                    FlagBox {
                        text: "Grid"
                        checked: inspector.gridVisible
                        onClicked: inspector.gridVisible = !checked
                    }
                    FlagBox {
                        text: "Crop"
                        checked: inspector.cropVisible
                        onClicked: inspector.cropVisible = !checked
                    }
                    FlagBox {
                        text: "Frames"
                        checked: inspector.filmVisible
                        onClicked: inspector.filmVisible = !checked
                    }
                    FlagBox {
                        text: "Edit pixels"
                        enabled: Backend.objectEditor.loaded && Backend.objectEditor.selected >= 0
                        checked: inspector.editPixelsMode
                        onClicked: inspector.editPixelsMode = !checked
                    }
                    Item {
                        width: 8
                        height: 1
                    }
                    Row {
                        spacing: 4
                        Label {
                            text: "Zoom"
                            font.bold: true
                            color: Colors.c("text")
                            height: 24
                            verticalAlignment: Text.AlignVCenter
                        }
                        Tool {
                            text: "Fit"
                            tip: "Largest zoom that fits the preview"
                            implicitHeight: 24
                            checked: inspector.fitZoom
                            onClicked: inspector.fitZoom = true
                        }
                        Repeater {
                            model: [1, 2, 4, 8]
                            Tool {
                                required property int modelData
                                text: modelData + "×"
                                implicitWidth: 36
                                implicitHeight: 24
                                padding: 2
                                checked: !inspector.fitZoom && inspector.manualZoom === modelData
                                onClicked: {
                                    inspector.manualZoom = modelData;
                                    inspector.fitZoom = false;
                                }
                            }
                        }
                    }
                }
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumHeight: inspector.stacked ? 80 : 160
                    Checker {
                        anchors.fill: parent
                    }
                    Flickable {
                        id: previewFlick
                        anchors.fill: parent
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        contentWidth: Math.max(width, previewSurface.width)
                        contentHeight: Math.max(height, previewSurface.height)
                        function centerPreview() {
                            contentX = Math.max(0, (contentWidth - width) / 2);
                            contentY = Math.max(0, (contentHeight - height) / 2);
                        }
                        onContentWidthChanged: Qt.callLater(centerPreview)
                        onContentHeightChanged: Qt.callLater(centerPreview)
                        onWidthChanged: Qt.callLater(centerPreview)
                        onHeightChanged: Qt.callLater(centerPreview)
                        Item {
                            id: previewSurface
                            objectName: "patternPreviewSurface"
                            x: Math.max(0, (previewFlick.width - width) / 2)
                            y: Math.max(0, (previewFlick.height - height) / 2)
                            width: inspector.previewColumns * inspector.patternCellWidth
                            height: Math.ceil(inspector.shownPatternCount / inspector.previewColumns) * inspector.patternCellHeight
                            Repeater {
                                id: patternPreviewRepeater
                                objectName: "patternPreviewRepeater"
                                model: inspector.shownPatternCount
                                delegate: Item {
                                    required property int index
                                    readonly property int sourcePattern: inspector.isOutfit ? inspector.outfitPattern : index
                                    objectName: "patternPreviewTile"
                                    x: (index % inspector.previewColumns) * inspector.patternCellWidth
                                    y: Math.floor(index / inspector.previewColumns) * inspector.patternCellHeight
                                    width: inspector.patternCellWidth
                                    height: inspector.patternCellHeight
                                    Checker {
                                        anchors.fill: parent
                                        z: -1
                                    }
                                    Image {
                                        anchors.fill: parent
                                        source: {
                                            let revision = Backend.objectEditor.revision;
                                            if (parent.sourcePattern >= inspector.savedPatternCount)
                                                return "";
                                            const layer = inspector.isOutfit ? inspector.outfitLayer : -1;
                                            return Backend.objectEditor.preview(Backend.objectEditor.selected, inspector.previewFrame, parent.sourcePattern, inspector.outfitGroup, layer);
                                        }
                                        smooth: false
                                        cache: false
                                    }
                                    MouseArea {
                                        anchors.fill: parent
                                        z: 3
                                        enabled: inspector.editPixelsMode
                                        cursorShape: Qt.CrossCursor
                                        onClicked: function (mouse) {
                                            const cell = inspector.spriteSize * inspector.textureZoom;
                                            const x = Math.floor(mouse.x / cell);
                                            const y = Math.floor(mouse.y / cell);
                                            if (Backend.objectEditor.beginPixelEdit(inspector.outfitGroup, inspector.previewFrame, parent.sourcePattern, inspector.isOutfit ? inspector.outfitLayer : 0, x, y)) {
                                                inspector.editPixelsMode = false;
                                                pixelEditor.open();
                                            }
                                        }
                                    }
                                    Rectangle {
                                        anchors.right: parent.right
                                        anchors.bottom: parent.bottom
                                        width: Math.min(parent.width, (inspector.activeFrameGroup.cropSize || 32) * inspector.textureZoom)
                                        height: Math.min(parent.height, (inspector.activeFrameGroup.cropSize || 32) * inspector.textureZoom)
                                        visible: inspector.cropVisible
                                        color: "transparent"
                                        border.color: "#39d56f"
                                        border.width: 1
                                        z: 2
                                    }
                                }
                            }
                            Canvas {
                                anchors.fill: parent
                                visible: inspector.gridVisible
                                z: 1
                                onWidthChanged: requestPaint()
                                onHeightChanged: requestPaint()
                                onVisibleChanged: requestPaint()
                                onPaint: {
                                    let c = getContext("2d");
                                    c.clearRect(0, 0, width, height);
                                    const accent = Qt.color(Colors.c("accent"));
                                    c.strokeStyle = Qt.rgba(accent.r, accent.g, accent.b, 0.7);
                                    c.lineWidth = 1;
                                    c.beginPath();
                                    let cell = inspector.spriteSize * inspector.textureZoom;
                                    let columns = Math.max(1, Math.round(width / cell));
                                    let rows = Math.max(1, Math.round(height / cell));
                                    for (let column = 0; column <= columns; ++column) {
                                        let x = Math.min(width, column * cell);
                                        c.moveTo(x, 0);
                                        c.lineTo(x, height);
                                    }
                                    for (let row = 0; row <= rows; ++row) {
                                        let y = Math.min(height, row * cell);
                                        c.moveTo(0, y);
                                        c.lineTo(width, y);
                                    }
                                    c.stroke();
                                }
                            }
                            DropArea {
                                id: textureDropArea
                                objectName: "objectTextureDropArea"
                                anchors.fill: parent
                                z: 3
                                enabled: Backend.objectEditor.loaded && Backend.objectEditor.selected >= 0
                                onEntered: function (drag) {
                                    if (drag.hasUrls || (drag.source && drag.source.spriteId > 0) || drag.formats.indexOf("application/x-oteditor-sprite-id") >= 0)
                                        drag.accept(Qt.CopyAction);
                                    else
                                        drag.accepted = false;
                                }
                                onDropped: function (drop) {
                                    const group = inspector.isOutfit ? inspector.outfitGroup : 0;
                                    const layer = inspector.isOutfit ? inspector.outfitLayer : 0;
                                    const column = Math.floor(drop.x / inspector.patternCellWidth);
                                    const row = Math.floor(drop.y / inspector.patternCellHeight);
                                    const displayedPattern = row * inspector.previewColumns + column;
                                    if (displayedPattern < 0 || displayedPattern >= inspector.shownPatternCount) {
                                        drop.accepted = false;
                                        return;
                                    }
                                    const pattern = inspector.isOutfit ? inspector.outfitPattern : displayedPattern;
                                    const width = Math.max(1, Number(inspector.activeFrameGroup.itemWidth || 1));
                                    const height = Math.max(1, Number(inspector.activeFrameGroup.itemHeight || 1));
                                    const tileSize = inspector.spriteSize * inspector.textureZoom;
                                    const tileX = width - 1 - Math.floor((drop.x - column * inspector.patternCellWidth) / tileSize);
                                    const tileY = height - 1 - Math.floor((drop.y - row * inspector.patternCellHeight) / tileSize);
                                    let ok = false;
                                    if (drop.hasUrls && drop.urls.length)
                                        ok = Backend.objectEditor.importObjectImage(String(drop.urls[0]), group, inspector.previewFrame, pattern, layer, tileX, tileY);
                                    else {
                                        const spriteId = drop.source && drop.source.spriteId > 0 ? drop.source.spriteId : Number(drop.getDataAsString("application/x-oteditor-sprite-id"));
                                        if (spriteId > 0)
                                            ok = Backend.objectEditor.assignSpriteToCell(group, inspector.previewFrame, pattern, layer, tileX, tileY, spriteId);
                                    }
                                    if (ok)
                                        drop.accept(Qt.CopyAction);
                                    else
                                        drop.accepted = false;
                                }
                            }
                            Rectangle {
                                anchors.fill: parent
                                z: 4
                                visible: textureDropArea.containsDrag
                                color: "transparent"
                                border.color: Colors.c("accent")
                                border.width: 2
                            }
                        }
                    }
                }
                Label {
                    visible: !inspector.isOutfit && inspector.patternCount > inspector.shownPatternCount
                    text: "Showing first " + inspector.shownPatternCount + " of " + inspector.patternCount + " patterns"
                    color: Colors.c("muted")
                }
                ListView {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 70
                    visible: inspector.filmVisible
                    orientation: ListView.Horizontal
                    spacing: 5
                    clip: true
                    model: inspector.activeFrameGroup.frames || 1
                    delegate: Rectangle {
                        required property int index
                        width: 62
                        height: 66
                        color: inspector.previewFrame === index ? Colors.c("selected") : Colors.c("cell")
                        border.color: frameDropArea.containsDrag ? Colors.c("accent") : (inspector.previewFrame === index ? Colors.c("selectedBorder") : Colors.c("cellBorder"))
                        border.width: frameDropArea.containsDrag ? 2 : (Colors.isTibia() ? 0 : 1)
                        Loader {
                            anchors.fill: parent
                            active: Colors.isTibia()
                            sourceComponent: TibiaSkin.TibiaSlot {
                                selected: inspector.previewFrame === index
                            }
                        }
                        Image {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 3
                            width: 44
                            height: 44
                            fillMode: Image.PreserveAspectFit
                            smooth: false
                            source: {
                                let rev = Backend.objectEditor.revision;
                                return Backend.objectEditor.preview(Backend.objectEditor.selected, index, inspector.outfitPattern, inspector.outfitGroup, inspector.isOutfit ? inspector.outfitLayer : -1);
                            }
                        }
                        Label {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 48
                            text: index + 1
                            font.pixelSize: Colors.size(11)
                            color: Colors.c("text")
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                inspector.previewFrame = index;
                                inspector.animate = false;
                            }
                        }
                        DropArea {
                            id: frameDropArea
                            anchors.fill: parent
                            enabled: Backend.objectEditor.loaded && Backend.objectEditor.selected >= 0
                            onEntered: function (drag) {
                                if (drag.hasUrls)
                                    drag.accept(Qt.CopyAction);
                                else
                                    drag.accepted = false;
                            }
                            onDropped: function (drop) {
                                if (!drop.hasUrls || !drop.urls.length) {
                                    drop.accepted = false;
                                    return;
                                }
                                const group = inspector.isOutfit ? inspector.outfitGroup : 0;
                                const layer = inspector.isOutfit ? inspector.outfitLayer : 0;
                                const pattern = inspector.isOutfit ? inspector.outfitPattern : 0;
                                if (Backend.objectEditor.importObjectImage(String(drop.urls[0]), group, index, pattern, layer, 0, 0)) {
                                    inspector.previewFrame = index;
                                    inspector.animate = false;
                                    drop.accept(Qt.CopyAction);
                                } else {
                                    drop.accepted = false;
                                }
                            }
                        }
                    }
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 1
                    color: Colors.c("border")
                }
                Flow {
                    objectName: "objectPlaybackRow"
                    Layout.fillWidth: true
                    spacing: 6
                    Label {
                        text: "Frame"
                        font.bold: true
                        color: Colors.c("text")
                        height: 24
                        verticalAlignment: Text.AlignVCenter
                    }
                    Tool {
                        text: "◀"
                        tip: "Previous frame"
                        implicitWidth: 26
                        implicitHeight: 24
                        padding: 2
                        enabled: Number(inspector.activeFrameGroup.frames || 1) > 1
                        onClicked: {
                            inspector.animate = false;
                            inspector.previewFrame = (inspector.previewFrame + inspector.activeFrameGroup.frames - 1) % inspector.activeFrameGroup.frames;
                        }
                    }
                    Label {
                        text: (inspector.previewFrame + 1) + "/" + (inspector.activeFrameGroup.frames || 1)
                        color: Colors.c("text")
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        width: 44
                        height: 24
                    }
                    Tool {
                        text: "▶"
                        tip: "Next frame"
                        implicitWidth: 26
                        implicitHeight: 24
                        padding: 2
                        enabled: Number(inspector.activeFrameGroup.frames || 1) > 1
                        onClicked: {
                            inspector.animate = false;
                            inspector.previewFrame = (inspector.previewFrame + 1) % inspector.activeFrameGroup.frames;
                        }
                    }
                    Tool {
                        text: inspector.animate ? "Ⅱ" : "Play"
                        tip: inspector.animate ? "Pause animation" : "Play animation"
                        implicitHeight: 24
                        checked: inspector.animate
                        enabled: Number(inspector.activeFrameGroup.frames || 1) > 1
                        onClicked: inspector.animate = !inspector.animate
                    }
                    Tool {
                        objectName: "textureFieldsToggle"
                        visible: inspector.stacked
                        text: "Texture"
                        tip: "Show size, layers, patterns and frames"
                        implicitHeight: 24
                        checked: inspector.textureFieldsOpen
                        onClicked: inspector.textureFieldsOpen = !inspector.textureFieldsOpen
                    }
                    RowLayout {
                        objectName: "frameDurationControls"
                        visible: Boolean(Backend.objectEditor.info.durations) && Number(inspector.activeFrameGroup.frames || 1) > 1
                        spacing: 4
                        Label {
                            text: "ms"
                            color: Colors.c("muted")
                            ToolTip.visible: durationHover.hovered
                            ToolTip.text: "Frame duration range. Whole animation: " + inspector.totalDuration("minimum") + "–" + inspector.totalDuration("maximum") + " ms"
                            HoverHandler {
                                id: durationHover
                            }
                        }
                        DmeSpinBox {
                            id: minimumDuration
                            objectName: "minimumFrameDuration"
                            from: 1
                            to: 60000
                            value: 100
                            Layout.preferredWidth: 120
                            onValueModified: inspector.applyFrameDuration("minimum")
                        }
                        Label {
                            text: "–"
                            color: Colors.c("muted")
                        }
                        DmeSpinBox {
                            id: maximumDuration
                            objectName: "maximumFrameDuration"
                            from: 1
                            to: 60000
                            value: 100
                            Layout.preferredWidth: 120
                            onValueModified: inspector.applyFrameDuration("maximum")
                        }
                    }
                    RowLayout {
                        visible: inspector.isOutfit && Number(inspector.draft.frameGroupCount || 1) > 1
                        Label {
                            text: "Group"
                            color: Colors.c("muted")
                        }
                        DmeComboBox {
                            model: ["Idle / Stand", "Walking"]
                            currentIndex: inspector.outfitGroup
                            Layout.preferredWidth: 120
                            onActivated: index => {
                                inspector.outfitGroup = index;
                                inspector.outfitLayer = 0;
                                inspector.previewFrame = 0;
                                currentIndex = Qt.binding(() => inspector.outfitGroup);
                            }
                        }
                    }
                    RowLayout {
                        visible: inspector.isOutfit && Number(inspector.activeFrameGroup.layers || 1) > 1
                        Label {
                            text: "Layer"
                            color: Colors.c("muted")
                        }
                        DmeSpinBox {
                            id: layerSpin
                            from: 1
                            to: Math.max(1, Number(inspector.activeFrameGroup.layers || 1))
                            value: inspector.outfitLayer + 1
                            Layout.preferredWidth: 104
                            onValueModified: {
                                inspector.outfitLayer = layerSpin.value - 1;
                                layerSpin.value = Qt.binding(() => inspector.outfitLayer + 1);
                            }
                        }
                    }
                }
                Flow {
                    objectName: "objectTextureRow"
                    visible: !inspector.stacked || inspector.textureFieldsOpen
                    Layout.fillWidth: true
                    spacing: 10
                    Label {
                        text: "Texture"
                        font.bold: true
                        color: Colors.c("text")
                        height: 26
                        verticalAlignment: Text.AlignVCenter
                    }
                    Repeater {
                        model: {
                            const fields = [["width", "itemWidth", 1, 32], ["height", "itemHeight", 1, 32], ["crop", "cropSize", 1, 255], ["layers", "layers", 1, 16], ["pattern X", "patternX", 1, 32], ["Y", "patternY", 1, 32], ["Z", "patternZ", 1, 32], ["frames", "frames", 1, 255]];
                            if (inspector.isOutfit && Boolean(Backend.objectEditor.info.groups))
                                return [["groups", "frameGroupCount", 1, 2]].concat(fields);
                            return fields;
                        }
                        NumberField {
                            required property var modelData
                            caption: modelData[0]
                            field: modelData[1]
                            minimum: modelData[2]
                            maximum: modelData[3]
                            labelWidth: -1
                            fieldWidth: 108
                            textureField: true
                            dataSource: field === "frameGroupCount" ? inspector.draft : inspector.activeFrameGroup
                            available: field === "patternZ" ? !inspector.legacyLayout : field !== "cropSize" || dataSource.itemWidth > 1 || dataSource.itemHeight > 1
                        }
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    ListView {
                        id: spriteSlots
                        objectName: "objectSpriteSlots"
                        Layout.fillWidth: true
                        Layout.preferredHeight: 58
                        orientation: ListView.Horizontal
                        spacing: 4
                        clip: true
                        model: inspector.currentSpriteIds
                        delegate: Rectangle {
                            required property int index
                            required property var modelData
                            readonly property bool chosen: inspector.owner && inspector.owner.selectedSprite === Number(modelData) && Number(modelData) > 0
                            width: 54
                            height: 54
                            color: chosen ? Colors.c("selected") : Colors.c("cell")
                            border.color: chosen ? Colors.c("selectedBorder") : Colors.c("cellBorder")
                            border.width: Colors.isTibia() ? 0 : chosen ? 2 : 1
                            Loader {
                                anchors.fill: parent
                                active: Colors.isTibia()
                                sourceComponent: TibiaSkin.TibiaSlot {
                                    selected: chosen
                                }
                            }
                            Image {
                                anchors.horizontalCenter: parent.horizontalCenter
                                y: 3
                                width: 34
                                height: 34
                                smooth: false
                                fillMode: Image.PreserveAspectFit
                                source: {
                                    let rev = Backend.objectEditor.revision;
                                    return Number(modelData) > 0 ? Backend.objectEditor.spriteSource(Number(modelData)) : "";
                                }
                            }
                            Label {
                                anchors {
                                    horizontalCenter: parent.horizontalCenter
                                    bottom: parent.bottom
                                    bottomMargin: 2
                                }
                                text: Number(modelData) > 0 ? "#" + modelData : "—"
                                font.pixelSize: Colors.size(9)
                                color: Colors.c("muted")
                            }
                            MouseArea {
                                anchors.fill: parent
                                onClicked: if (inspector.owner && Number(modelData) > 0)
                                    inspector.owner.selectedSprite = Number(modelData)
                            }
                        }
                    }
                    Tool {
                        objectName: "spriteLibraryToggle"
                        text: "Sprite library"
                        tip: "Drag a sprite from the library, or a PNG file, onto a preview tile to replace it."
                        checkable: true
                        checked: inspector.owner ? inspector.owner.showSpritesPanel : false
                        onClicked: if (inspector.owner)
                            inspector.owner.showSpritesPanel = checked
                    }
                }
            }
        }
        Panel {
            id: propertiesPanel
            objectName: "objectPropertiesPanel"
            title: "Properties"
            SplitView.preferredWidth: 440
            SplitView.minimumWidth: inspector.stacked ? 0 : 340
            SplitView.fillHeight: true
            SplitView.minimumHeight: inspector.stacked ? 180 : 0
            ColumnLayout {
                anchors.fill: parent
                spacing: 8
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    Repeater {
                        model: ["Client (.dat)", "Server (.otb)"]
                        Tool {
                            required property int index
                            required property string modelData
                            objectName: index === 1 ? "serverAttributesTab" : "inspectorTab" + index
                            text: modelData
                            Layout.fillWidth: true
                            enabled: index === 0 || (inspector.isItem && Boolean(Backend.objectEditor.info.otb))
                            checked: inspector.tabIndex === index
                            implicitHeight: 28
                            onClicked: inspector.tabIndex = index
                        }
                    }
                }
                StackLayout {
                    currentIndex: inspector.tabIndex
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    ScrollView {
                        id: propertiesScroll
                        enabled: Backend.objectEditor.loaded && Backend.objectEditor.selected >= 0
                        clip: true
                        contentWidth: availableWidth
                        ScrollBar.vertical.policy: ScrollBar.AlwaysOff
                        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                        DmeScrollBar {
                            parent: propertiesScroll
                            anchors {
                                right: parent.right
                                top: parent.top
                                bottom: parent.bottom
                            }
                            flickable: propertiesScroll.contentItem
                        }
                        ColumnLayout {
                            width: propertiesScroll.availableWidth - 12
                            spacing: 6
                            Label {
                                objectName: "objectPropertiesHeader"
                                Layout.fillWidth: true
                                text: inspector.headerText
                                font.bold: true
                                color: Colors.c("heading")
                                elide: Text.ElideRight
                            }
                            GridLayout {
                                visible: inspector.isItem
                                Layout.fillWidth: true
                                columns: 2
                                columnSpacing: 10
                                rowSpacing: 4
                                Label {
                                    text: "Placement"
                                    color: Colors.c("muted")
                                    Layout.preferredWidth: 110
                                }
                                DmeComboBox {
                                    id: placementBox
                                    objectName: "objectPlacement"
                                    readonly property var values: inspector.clientVersion >= 755 ? [0, 1, 2, 3] : [0, 2, 3]
                                    readonly property int storedIndex: Math.max(0, values.indexOf(inspector.draft.isOnTop ? 3 : inspector.draft.isOnBottom ? 2 : inspector.draft.isGroundBorder ? 1 : 0))
                                    Layout.fillWidth: true
                                    enabled: inspector.editable
                                    model: inspector.clientVersion >= 755 ? ["Common", "Ground border", "Bottom", "Top"] : ["Common", "Bottom", "Top"]
                                    currentIndex: storedIndex
                                    onActivated: index => {
                                        inspector.placement(values[index]);
                                        currentIndex = Qt.binding(() => placementBox.storedIndex);
                                    }
                                }
                                FlagBox {
                                    text: "Ground"
                                    field: "isGround"
                                    Layout.preferredWidth: 110
                                }
                                NumberField {
                                    caption: "speed"
                                    field: "groundSpeed"
                                    labelWidth: -1
                                    fieldWidth: 110
                                    available: Boolean(inspector.draft.isGround)
                                    Layout.alignment: Qt.AlignLeft
                                }
                            }
                            SectionTitle {
                                text: "Flags"
                                visible: Backend.objectEditor.category !== 3
                            }
                            GridLayout {
                                visible: Backend.objectEditor.category !== 3
                                Layout.fillWidth: true
                                columns: 2
                                columnSpacing: 10
                                rowSpacing: 0
                                Repeater {
                                    model: inspector.isItem ? inspector.leftFlags().concat(inspector.rightFlags()) : inspector.isOutfit ? [["Animate always", "animateAlways"]] : []
                                    FlagBox {
                                        required property var modelData
                                        text: modelData[0]
                                        field: modelData[1]
                                        Layout.fillWidth: true
                                    }
                                }
                            }
                            SectionTitle {
                                text: "Attributes"
                            }
                            AttributeRow {
                                caption: "Light"
                                field: "hasLight"
                                NumberField {
                                    caption: "level"
                                    field: "lightLevel"
                                    maximum: 10
                                    labelWidth: -1
                                    fieldWidth: 84
                                    available: Boolean(inspector.draft.hasLight)
                                }
                                NumberField {
                                    caption: "color"
                                    field: "lightColor"
                                    maximum: 215
                                    labelWidth: -1
                                    fieldWidth: 84
                                    available: Boolean(inspector.draft.hasLight)
                                }
                            }
                            AttributeRow {
                                caption: "Offset"
                                field: "hasOffset"
                                NumberField {
                                    caption: "X"
                                    field: "offsetX"
                                    minimum: -256
                                    maximum: 256
                                    labelWidth: -1
                                    fieldWidth: 112
                                    available: Boolean(inspector.draft.hasOffset)
                                }
                                NumberField {
                                    caption: "Y"
                                    field: "offsetY"
                                    minimum: -256
                                    maximum: 256
                                    labelWidth: -1
                                    fieldWidth: 112
                                    available: Boolean(inspector.draft.hasOffset)
                                }
                            }
                            AttributeRow {
                                caption: "Elevation"
                                field: "hasElevation"
                                visible: inspector.isItem
                                NumberField {
                                    caption: ""
                                    field: "elevation"
                                    labelWidth: 0
                                    fieldWidth: 112
                                    available: Boolean(inspector.draft.hasElevation)
                                }
                            }
                            AttributeRow {
                                caption: "Minimap"
                                field: "hasMinimapColor"
                                visible: inspector.isItem
                                NumberField {
                                    caption: ""
                                    field: "minimapColor"
                                    labelWidth: 0
                                    fieldWidth: 112
                                    available: Boolean(inspector.draft.hasMinimapColor)
                                }
                            }
                            AttributeRow {
                                caption: "Equip"
                                field: "hasCloth"
                                visible: inspector.isItem && inspector.clientVersion >= 900
                                ChoiceField {
                                    caption: ""
                                    field: "clothSlot"
                                    labelWidth: 0
                                    available: Boolean(inspector.draft.hasCloth)
                                    choices: ["Two Hand Weapon", "Head", "Neck", "Backpack", "Body", "Right Hand", "Left Hand", "Legs", "Feet", "Finger", "Ammo", "Purse"]
                                }
                            }
                            AttributeRow {
                                caption: "Action"
                                field: "hasAction"
                                visible: inspector.isItem && inspector.clientVersion >= 1021
                                ChoiceField {
                                    caption: ""
                                    field: "defaultAction"
                                    labelWidth: 0
                                    available: Boolean(inspector.draft.hasAction)
                                    choices: ["None", "1", "2", "3", "4"]
                                }
                            }
                            RowLayout {
                                visible: inspector.isItem
                                spacing: 6
                                FlagBox {
                                    text: "Writable"
                                    Layout.preferredWidth: 110
                                    checked: Boolean(inspector.draft.isWritable)
                                    onClicked: {
                                        inspector.edit("isWritable", !checked);
                                        if (checked)
                                            inspector.edit("writableOnce", false);
                                    }
                                }
                                FlagBox {
                                    text: "once"
                                    enabled: inspector.editable && Boolean(inspector.draft.isWritable)
                                    checked: Boolean(inspector.draft.writableOnce)
                                    onClicked: inspector.edit("writableOnce", !checked)
                                }
                                NumberField {
                                    caption: "max length"
                                    field: "maxTextLength"
                                    labelWidth: -1
                                    fieldWidth: 112
                                    available: Boolean(inspector.draft.isWritable)
                                }
                            }
                            RowLayout {
                                visible: inspector.isItem
                                spacing: 6
                                FlagBox {
                                    text: "Lens help"
                                    Layout.preferredWidth: 110
                                    checked: (inspector.draft.lensHelp || 0) > 0
                                    onClicked: inspector.edit("lensHelp", checked ? 0 : 1100)
                                }
                                NumberField {
                                    caption: ""
                                    field: "lensHelp"
                                    labelWidth: 0
                                    fieldWidth: 112
                                    available: (inspector.draft.lensHelp || 0) > 0
                                }
                            }
                            SectionTitle {
                                text: "Market"
                                visible: inspector.isItem && inspector.clientVersion >= 940
                            }
                            GridLayout {
                                visible: inspector.isItem && inspector.clientVersion >= 940
                                Layout.fillWidth: true
                                columns: 2
                                columnSpacing: 10
                                rowSpacing: 4
                                FlagBox {
                                    text: "On market"
                                    field: "hasMarket"
                                    Layout.columnSpan: 2
                                }
                                Label {
                                    text: "Name"
                                    color: Colors.c("muted")
                                    Layout.preferredWidth: 110
                                }
                                DmeTextField {
                                    id: marketName
                                    Layout.fillWidth: true
                                    text: inspector.draft.marketName || ""
                                    enabled: inspector.editable && Boolean(inspector.draft.hasMarket)
                                    onTextChanged: if (text !== (inspector.draft.marketName || "")) {
                                        inspector.edit("marketName", text);
                                        text = Qt.binding(() => inspector.draft.marketName || "");
                                    }
                                }
                                Label {
                                    text: "Category"
                                    color: Colors.c("muted")
                                }
                                ChoiceField {
                                    caption: ""
                                    field: "marketCategory"
                                    labelWidth: 0
                                    wide: true
                                    available: Boolean(inspector.draft.hasMarket)
                                    choices: ["All", "Armors", "Amulets", "Boots", "Containers", "Decoration", "Food", "Helmets and Hats", "Legs", "Others", "Potions", "Rings", "Runes", "Shields", "Tools", "Valuables", "Ammunition", "Axes", "Clubs", "Distance Weapons", "Swords", "Wands and Rods", "Premium Scrolls", "Tibia Coins", "Creature Products"]
                                }
                                RowLayout {
                                    Layout.columnSpan: 2
                                    Layout.alignment: Qt.AlignLeft
                                    spacing: 8
                                    ColumnLayout {
                                        spacing: 4
                                        NumberField {
                                            objectName: "marketTradeAsField"
                                            caption: "Trade as"
                                            field: "marketTradeAs"
                                            labelWidth: 110
                                            fieldWidth: 110
                                            available: Boolean(inspector.draft.hasMarket)
                                        }
                                        NumberField {
                                            objectName: "marketShowAsField"
                                            caption: "Show as"
                                            field: "marketShowAs"
                                            labelWidth: 110
                                            fieldWidth: 110
                                            available: Boolean(inspector.draft.hasMarket)
                                        }
                                    }
                                    Tool {
                                        objectName: "marketUseClientIdButton"
                                        text: "Use client ID"
                                        tip: "Set Trade as and Show as to this item's client ID"
                                        Layout.alignment: Qt.AlignVCenter
                                        enabled: inspector.editable && Boolean(inspector.draft.hasMarket) && Number(inspector.draft.itemId || 0) > 0 && Number(inspector.draft.itemId || 0) <= 65535
                                        onClicked: {
                                            const clientId = Number(inspector.draft.itemId || 0);
                                            if (clientId > 0 && clientId <= 65535) {
                                                inspector.edit("marketTradeAs", clientId);
                                                inspector.edit("marketShowAs", clientId);
                                            }
                                        }
                                    }
                                }
                                Repeater {
                                    model: [["Vocation", "marketVocation"], ["Level", "marketLevel"]]
                                    delegate: NumberField {
                                        required property var modelData
                                        Layout.columnSpan: 2
                                        Layout.alignment: Qt.AlignLeft
                                        caption: modelData[0]
                                        field: modelData[1]
                                        labelWidth: 110
                                        fieldWidth: 110
                                        available: Boolean(inspector.draft.hasMarket)
                                    }
                                }
                            }
                            SectionTitle {
                                text: "Bones"
                                visible: inspector.clientVersion >= 780
                            }
                            GridLayout {
                                visible: inspector.clientVersion >= 780
                                Layout.fillWidth: true
                                columns: 2
                                columnSpacing: 10
                                rowSpacing: 4
                                FlagBox {
                                    text: "Has bones"
                                    Layout.columnSpan: 2
                                    checked: Boolean(Backend.objectEditor.details.hasBones)
                                    onClicked: Backend.objectEditor.setObjectBones(!checked, inspector.boneSlot, boneX.value, boneY.value)
                                }
                                Label {
                                    text: "Direction"
                                    color: Colors.c("muted")
                                    Layout.preferredWidth: 110
                                }
                                Row {
                                    objectName: "boneDirection"
                                    spacing: 4
                                    Repeater {
                                        model: [["↑", "North"], ["→", "East"], ["↓", "South"], ["←", "West"]]
                                        Tool {
                                            required property int index
                                            required property var modelData
                                            text: modelData[0]
                                            tip: modelData[1]
                                            checked: inspector.outfitDirection === index
                                            implicitWidth: 25
                                            implicitHeight: 25
                                            padding: 2
                                            onClicked: inspector.outfitDirection = index
                                        }
                                    }
                                }
                                Label {
                                    text: "Offset X"
                                    color: Colors.c("muted")
                                }
                                DmeSpinBox {
                                    id: boneX
                                    enabled: Boolean(Backend.objectEditor.details.hasBones)
                                    from: -1000
                                    to: 1000
                                    value: Number((Backend.objectEditor.details.boneOffsetX || [0, 0, 0, 0])[inspector.boneSlot] || 0)
                                    onValueModified: {
                                        Backend.objectEditor.setObjectBones(true, inspector.boneSlot, boneX.value, boneY.value);
                                        boneX.value = Qt.binding(() => Number((Backend.objectEditor.details.boneOffsetX || [0, 0, 0, 0])[inspector.boneSlot] || 0));
                                    }
                                }
                                Label {
                                    text: "Offset Y"
                                    color: Colors.c("muted")
                                }
                                DmeSpinBox {
                                    id: boneY
                                    enabled: Boolean(Backend.objectEditor.details.hasBones)
                                    from: -1000
                                    to: 1000
                                    value: Number((Backend.objectEditor.details.boneOffsetY || [0, 0, 0, 0])[inspector.boneSlot] || 0)
                                    onValueModified: {
                                        Backend.objectEditor.setObjectBones(true, inspector.boneSlot, boneX.value, boneY.value);
                                        boneY.value = Qt.binding(() => Number((Backend.objectEditor.details.boneOffsetY || [0, 0, 0, 0])[inspector.boneSlot] || 0));
                                    }
                                }
                            }
                        }
                    }
                    ScrollView {
                        id: serverScroll
                        clip: true
                        contentWidth: availableWidth
                        ScrollBar.vertical.policy: ScrollBar.AlwaysOff
                        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                        DmeScrollBar {
                            parent: serverScroll
                            anchors {
                                right: parent.right
                                top: parent.top
                                bottom: parent.bottom
                            }
                            flickable: serverScroll.contentItem
                        }
                        ColumnLayout {
                            width: serverScroll.availableWidth - 14
                            spacing: 10
                            Label {
                                text: {
                                    if (!Backend.objectEditor.info.otb)
                                        return "No items.otb in this project";
                                    if (Backend.objectEditor.serverId < 0)
                                        return "No OTB entry for this item";
                                    return "Server ID: " + Backend.objectEditor.serverId + "  ·  Client ID: " + (inspector.draft.itemId || "");
                                }
                                color: Colors.c("muted")
                                wrapMode: Text.Wrap
                                Layout.fillWidth: true
                            }
                            Tool {
                                text: "Create items.otb"
                                visible: Backend.objectEditor.loaded && inspector.isItem && !Boolean(Backend.objectEditor.info.otb)
                                onClicked: Backend.objectEditor.createOtbFile()
                            }
                            Tool {
                                text: "Create server item"
                                visible: inspector.isItem && Boolean(Backend.objectEditor.info.otb) && Backend.objectEditor.serverId < 0
                                enabled: inspector.editable && Number(inspector.draft.itemId || 0) <= 65535
                                onClicked: Backend.objectEditor.createServerItem()
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                visible: Backend.objectEditor.serverId >= 0
                                spacing: 6
                                Tool {
                                    objectName: "reloadSelectedOtbButton"
                                    text: "Reload from .dat"
                                    tip: "Sync this item's server (.otb) attributes from its client (.dat) properties"
                                    Layout.fillWidth: true
                                    enabled: inspector.editable && !Backend.objectEditor.compiling
                                    onClicked: {
                                        if (Backend.objectEditor.reloadSelectedOtbItem())
                                            inspector.resetServer();
                                    }
                                }
                                Tool {
                                    objectName: "reloadAllOtbButton"
                                    text: "Reload all from .dat"
                                    tip: "Sync all mismatched server (.otb) items from client (.dat) properties"
                                    Layout.fillWidth: true
                                    enabled: inspector.editable && !Backend.objectEditor.compiling
                                    onClicked: {
                                        Backend.objectEditor.reloadItemAttributes();
                                        inspector.resetServer();
                                    }
                                }
                            }
                            ServerAttributesPanel {
                                Layout.fillWidth: true
                                visible: Backend.objectEditor.serverId >= 0
                                editor: inspector
                            }
                            Label {
                                visible: Backend.objectEditor.serverId >= 0 && String(inspector.serverDraft.nameSource || "").length > 0
                                text: "Name source: " + inspector.serverDraft.nameSource + " · server ID " + Backend.objectEditor.serverId
                                color: Colors.c("muted")
                                Layout.fillWidth: true
                                wrapMode: Text.Wrap
                                ToolTip.visible: nameSourceArea.containsMouse
                                ToolTip.text: inspector.serverDraft.nameSource === "items.xml" ? String(Backend.objectEditor.info.itemsXmlPath || "") : String(Backend.objectEditor.info.otbPath || "")
                                MouseArea {
                                    id: nameSourceArea
                                    anchors.fill: parent
                                    hoverEnabled: true
                                }
                            }
                        }
                    }
                }
                Label {
                    visible: inspector.saveError.length > 0
                    text: inspector.saveError
                    color: "#e7b467"
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    Item {
                        Layout.fillWidth: true
                    }
                    Tool {
                        objectName: "inspectorResetButton"
                        text: "Discard"
                        implicitWidth: 84
                        enabled: inspector.tabIndex === 1 ? Object.keys(inspector.serverChanges).length > 0 : Object.keys(inspector.changes).length > 0 || Backend.objectEditor.textureEditPending
                        onClicked: inspector.tabIndex === 1 ? inspector.resetServer() : inspector.resetDraft()
                    }
                    Tool {
                        objectName: "inspectorSaveButton"
                        text: "Apply"
                        accent: true
                        implicitWidth: 84
                        tip: "Apply the changes to the object. Compile writes the client files."
                        enabled: inspector.tabIndex === 1 ? inspector.serverChangesPending : inspector.clientChangesPending
                        onClicked: inspector.tabIndex === 1 ? inspector.saveServer() : inspector.saveDraft()
                    }
                }
            }
        }
    }
    PaletteColorDialog {
        id: colorPicker
        objectName: "paletteColorPicker"
        owner: inspector
        anchors.centerIn: parent
    }
    PixelEditorDialog {
        id: pixelEditor
        backend: Backend.objectEditor
        anchors.centerIn: parent
    }
}
