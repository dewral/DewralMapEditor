import "../themes/fluent/Colors.js" as Colors
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import Tibia 1.0
import "../style"

/**
 * Generates a new sprite for the selected object with AI Sprite Studio.
 *
 * The service accepts text only, so the description is prefilled from the
 * object's name, flags and the colours of its current sprite. Every option is
 * a separate paid generation; results stay in the service's history folder
 * even after the dialog closes. Replacing stages a texture edit exactly like
 * dropping a PNG on the preview, so Apply, Undo and Compile client work as
 * for any other object change.
 */
DmeDialog {
    id: dialog
    objectName: "aiSpriteDialog"

    property var backend
    property var owner
    readonly property var service: Backend.aiSpriteStudio
    readonly property var details: backend ? backend.details : ({})
    readonly property int spriteSize: owner ? owner.spriteSize : 32
    readonly property int frameWidth: Number(details.itemWidth || 1) * spriteSize
    readonly property int frameHeight: Number(details.itemHeight || 1) * spriteSize
    readonly property var models: service.models
    property int modelIndex: 0
    readonly property var model: models[modelIndex] || ({})
    property int options: 2
    property string colorWords: ""
    property string itemName: ""
    property var sourceTags: []
    property bool editingRequest: true
    property bool accountExpanded: false
    property string selectedJob: ""
    property string fitMode: "keep"
    property bool cleanAlpha: true
    property string backdrop: "grass"
    property int zoom: 2
    property string statusText: ""
    /** "category:clientId" of the object the current options were generated for. */
    property string jobsTarget: ""
    readonly property string objectKey: backend ? backend.category + ":" + Number(details.itemId || 0) : ""
    property bool statusError: false
    readonly property var jobs: service.jobs
    readonly property var selected: jobs.find(job => job.id === selectedJob) || null
    readonly property int cost: (model.credits || 0) * options
    readonly property bool enoughCredits: service.credits < 0 || service.credits >= cost
    readonly property string fullPrompt: description.text.trim()
    readonly property bool canApply: selected !== null && selected.state === "completed" && backend.category !== 1
                                     && jobsTarget === objectKey

    title: "AI Sprite Studio"
    width: Math.min(720, (parent ? parent.width : 720) - 40)

    function objectKind() {
        const kinds = [];
        if (details.isGround) kinds.push("ground tile");
        if (details.isGroundBorder) kinds.push("ground border");
        if (details.isHorizontal || details.isVertical) kinds.push("wall");
        if (details.isContainer) kinds.push("container");
        if (details.isFluidContainer) kinds.push("liquid container");
        if (details.isHangable) kinds.push("wall decoration");
        return kinds;
    }
    function refill() {
        const xml = backend.xmlAttributes();
        const server = backend.serverAttributes || {};
        itemName = String(xml.name || server.name || "").trim();
        colorWords = service.colorWords(owner.currentImage);
        const parts = [];
        const tags = [];
        if (itemName.length) {
            parts.push(itemName);
            tags.push("name “" + itemName + "”");
        }
        const kinds = objectKind();
        if (kinds.length) {
            parts.push(kinds.join(", "));
            tags.push("flags: " + kinds.join(", "));
        }
        if (colorWords.length) {
            parts.push(colorWords.replace(/, ([^,]*)$/, " and $1"));
            tags.push("sprite colours: " + colorWords);
        }
        sourceTags = tags;
        description.text = parts.join(", ");
    }
    function suggestedIndex() {
        const id = service.suggestModel(details);
        return Math.max(0, models.findIndex(entry => entry.id === id));
    }
    function defaultFit(job) {
        if (job.width === frameWidth && job.height === frameHeight)
            return "keep";
        return job.modelId === "grounds" ? "crop" : "scale";
    }
    function selectJob(job) {
        selectedJob = job.id;
        fitMode = defaultFit(job);
    }
    function generate() {
        const error = service.generate(fullPrompt, model.id, options);
        statusError = error.length > 0;
        statusText = error;
        if (!statusError) {
            jobsTarget = objectKey;
            selectedJob = "";
            editingRequest = false;
        }
    }
    function apply(asNewObject) {
        if (!canApply)
            return;
        const imported = service.prepareImport(selected.id, frameWidth, frameHeight, fitMode, cleanAlpha);
        if (!imported.length) {
            statusError = true;
            statusText = "Cannot prepare the image.";
            return;
        }
        if (asNewObject)
            backend.create(true);
        const fitsFrame = fitMode !== "keep" || (selected.width === frameWidth && selected.height === frameHeight);
        const ok = fitsFrame
                ? backend.importObjectFrameImage(imported, 0, owner.frame, owner.pattern, 0)
                : backend.importObjectImage(imported, 0, 0, 0, 0, 0, 0);
        statusError = !ok;
        statusText = ok ? backend.status + " Press Apply, then Compile client to save it." : backend.status;
    }

    onOpened: {
        statusText = "";
        statusError = false;
        accountExpanded = !service.configured;
        const sameObject = jobsTarget === objectKey;
        if (!sameObject && !service.busy) {
            service.clearFinished();
            selectedJob = "";
        }
        editingRequest = !sameObject || (!service.busy && jobs.length === 0);
        if (!sameObject && service.busy)
            statusText = "Options for another object are still being generated; you can start new ones when they finish.";
        modelIndex = suggestedIndex();
        refill();
        if (service.configured && service.credits < 0)
            service.refreshCredits();
        description.forceActiveFocus();
    }

    Connections {
        target: dialog.service
        function onJobFinished(localId, success) {
            if (success && dialog.selectedJob === "") {
                const job = dialog.jobs.find(entry => entry.id === localId);
                if (job)
                    dialog.selectJob(job);
            }
        }
    }

    Shortcut {
        sequences: ["Ctrl+Return", "Ctrl+Enter"]
        enabled: dialog.visible && dialog.editingRequest
        onActivated: dialog.generate()
    }

    component Caption: Text {
        color: Colors.c("muted")
        font.family: Colors.family()
        font.pixelSize: Colors.size(11)
        wrapMode: Text.WordWrap
    }
    component Heading: Text {
        color: Colors.c("text")
        font.family: Colors.family()
        font.pixelSize: Colors.size(12)
        font.bold: true
    }
    component Tag: Rectangle {
        property alias text: tagText.text
        implicitWidth: tagText.implicitWidth + 14
        implicitHeight: tagText.implicitHeight + 4
        radius: Colors.isTibia() ? 0 : height / 2
        color: Colors.c("pressed")
        border.color: Colors.c("accent")
        Text {
            id: tagText
            anchors.centerIn: parent
            color: Colors.c("text")
            font.family: Colors.family()
            font.pixelSize: Colors.size(11)
        }
    }
    component Field: Rectangle {
        radius: Colors.isTibia() ? 0 : 4
        color: Colors.c("field")
        border.width: 1
        border.color: Colors.c("border")
    }
    component SpritePreview: Checker {
        id: previewBox
        property string source: ""
        property string background: "checker"
        property int scale: 2
        Rectangle {
            anchors.fill: parent
            visible: previewBox.background !== "checker"
            color: previewBox.background === "grass" ? "#5b7d2c" : previewBox.background === "dark" ? "#161616" : "#d8d8d8"
        }
        Image {
            id: previewImage
            anchors.centerIn: parent
            source: previewBox.source
            smooth: false
            cache: false
            width: Math.min(parent.width - 8, implicitWidth * previewBox.scale)
            height: Math.min(parent.height - 8, implicitHeight * previewBox.scale)
            fillMode: Image.PreserveAspectFit
        }
    }

    contentItem: ColumnLayout {
        spacing: 8

        Field {
            Layout.fillWidth: true
            implicitHeight: accountColumn.implicitHeight + 12
            ColumnLayout {
                id: accountColumn
                anchors.fill: parent
                anchors.margins: 6
                spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Rectangle {
                        width: 8
                        height: 8
                        radius: 4
                        color: !dialog.service.configured ? "#d29922" : dialog.service.accountError.length ? "#f85149" : "#3fb950"
                    }
                    Text {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        color: Colors.c("text")
                        font.family: Colors.family()
                        font.pixelSize: Colors.size(12)
                        text: {
                            if (!dialog.service.configured)
                                return "No API key";
                            if (dialog.service.accountError.length)
                                return dialog.service.accountError;
                            return dialog.service.keySource === "environment"
                                    ? "Connected · key from AISPRITESTUDIO_API_KEY"
                                    : "Connected · key from " + dialog.service.keyStorage;
                        }
                    }
                    Text {
                        visible: dialog.service.configured
                        color: Colors.c("text")
                        font.family: Colors.family()
                        font.pixelSize: Colors.size(12)
                        font.bold: true
                        text: dialog.service.checkingAccount ? "checking…"
                                                             : dialog.service.credits >= 0 ? dialog.service.credits + " credits" : ""
                    }
                    DmeButton {
                        text: "↻"
                        visible: dialog.service.configured
                        enabled: !dialog.service.checkingAccount
                        onClicked: dialog.service.refreshCredits()
                    }
                    DmeButton {
                        text: dialog.accountExpanded ? "Hide account" : "Account…"
                        onClicked: dialog.accountExpanded = !dialog.accountExpanded
                    }
                }
                GridLayout {
                    visible: dialog.accountExpanded
                    Layout.fillWidth: true
                    columns: 4
                    columnSpacing: 6
                    rowSpacing: 6

                    Caption { text: "AI Sprite Studio API Key" }
                    Field {
                        Layout.fillWidth: true
                        implicitHeight: 24
                        TextField {
                            id: keyField
                            objectName: "aiSpriteKeyField"
                            anchors.fill: parent
                            echoMode: TextInput.Password
                            placeholderText: dialog.service.keySource === "saved" ? "Saved. Paste a new key to replace it." : "Paste your AI Sprite Studio API key"
                            color: Colors.c("text")
                            placeholderTextColor: Colors.c("placeholder")
                            font.family: Colors.family()
                            font.pixelSize: Colors.size(12)
                            background: null
                            onAccepted: saveKey.clicked()
                        }
                    }
                    DmeButton {
                        id: saveKey
                        text: "Save"
                        enabled: keyField.text.trim().length > 0
                        onClicked: {
                            if (dialog.service.saveApiKey(keyField.text))
                                keyField.text = "";
                        }
                    }
                    DmeButton {
                        text: "Forget"
                        enabled: dialog.service.keySource === "saved"
                        onClicked: dialog.service.forgetApiKey()
                    }

                    Caption { text: "Gemini API Key" }
                    Field {
                        Layout.fillWidth: true
                        implicitHeight: 24
                        TextField {
                            id: geminiKeyField
                            objectName: "aiSpriteGeminiKeyField"
                            anchors.fill: parent
                            echoMode: TextInput.Password
                            placeholderText: dialog.service.geminiKeySource === "saved"
                                             ? "Saved. Paste a new key to replace it."
                                             : dialog.service.geminiKeySource === "environment"
                                               ? "Using GEMINI_API_KEY from environment"
                                               : "Paste your Gemini API key (optional)"
                            color: Colors.c("text")
                            placeholderTextColor: Colors.c("placeholder")
                            font.family: Colors.family()
                            font.pixelSize: Colors.size(12)
                            background: null
                            onAccepted: saveGeminiKey.clicked()
                        }
                    }
                    DmeButton {
                        id: saveGeminiKey
                        text: "Save"
                        enabled: geminiKeyField.text.trim().length > 0
                        onClicked: {
                            if (dialog.service.saveGeminiApiKey(geminiKeyField.text))
                                geminiKeyField.text = "";
                        }
                    }
                    DmeButton {
                        text: "Forget"
                        enabled: dialog.service.geminiKeySource === "saved"
                        onClicked: dialog.service.forgetGeminiApiKey()
                    }
                }
                Caption {
                    visible: dialog.accountExpanded
                    Layout.fillWidth: true
                    textFormat: Text.StyledText
                    linkColor: Colors.c("accent")
                    text: "Get keys at <a href=\"https://aispritestudio.com/settings/api\">aispritestudio.com/settings/api</a> "
                          + "and <a href=\"https://aistudio.google.com/apikey\">aistudio.google.com/apikey</a>. "
                          + "Stored in " + dialog.service.keyStorage + "; AISPRITESTUDIO_API_KEY and GEMINI_API_KEY win when set."
                    onLinkActivated: link => Qt.openUrlExternally(link)
                }
            }
        }

        RowLayout {
            visible: dialog.editingRequest
            Layout.fillWidth: true
            spacing: 8
            Heading { text: "Model" }
            DmeComboBox {
                id: modelBox
                objectName: "aiSpriteModel"
                Layout.preferredWidth: 290
                model: dialog.models.map(entry => entry.label + " · " + entry.width + "×" + entry.height + " · " + entry.credits + " credits")
                currentIndex: dialog.modelIndex
                onActivated: index => dialog.modelIndex = index
            }
            Item { Layout.fillWidth: true }
            Heading { text: "Options" }
            DmeSpinBox {
                objectName: "aiSpriteOptions"
                from: 1
                to: 4
                value: dialog.options
                onValueModified: dialog.options = value
            }
        }
        RowLayout {
            visible: dialog.editingRequest
            Layout.fillWidth: true
            spacing: 6
            Tag {
                visible: dialog.modelIndex === dialog.suggestedIndex()
                text: "✓ Suggested"
            }
            Caption {
                Layout.fillWidth: true
                elide: Text.ElideRight
                wrapMode: Text.NoWrap
                text: dialog.model.width === dialog.frameWidth && dialog.model.height === dialog.frameHeight
                      ? "Output " + dialog.model.width + "×" + dialog.model.height + " fits without scaling."
                      : "Output " + dialog.model.width + "×" + dialog.model.height + " → object " + dialog.frameWidth + "×"
                        + dialog.frameHeight + "; you choose how to fit it."
            }
            Caption {
                color: dialog.enoughCredits ? Colors.c("text") : "#f85149"
                font.bold: true
                wrapMode: Text.NoWrap
                text: "Cost " + dialog.cost + " credits"
                      + (dialog.service.credits >= 0 ? " · balance after " + (dialog.service.credits - dialog.cost) : "")
                      + (dialog.enoughCredits ? "" : " · not enough credits")
            }
        }

        RowLayout {
            visible: dialog.editingRequest
            Layout.fillWidth: true
            spacing: 14

            ColumnLayout {
                Layout.preferredWidth: 170
                Layout.alignment: Qt.AlignTop
                spacing: 6
                Heading { text: "Current sprite" }
                SpritePreview {
                    Layout.preferredWidth: 170
                    Layout.preferredHeight: 128
                    source: dialog.owner ? dialog.owner.currentImage : ""
                    scale: dialog.frameWidth > 32 ? 2 : 3
                }
                Caption {
                    Layout.fillWidth: true
                    text: dialog.frameWidth + "×" + dialog.frameHeight + " · " + (dialog.details.frames || 1) + " frame(s)\n"
                          + "Not sent: AI Sprite Studio accepts text only."
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                spacing: 6
                RowLayout {
                    Layout.fillWidth: true
                    Heading { text: "Visual Description" }
                    Item { Layout.fillWidth: true }
                    Caption { text: "English works best · " + dialog.fullPrompt.length + " / 2000" }
                }
                Field {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 96
                    border.color: description.activeFocus ? Colors.c("accent") : Colors.c("border")
                    TextArea {
                        id: description
                        objectName: "aiSpriteDescription"
                        anchors.fill: parent
                        anchors.margins: 2
                        wrapMode: TextEdit.Wrap
                        color: Colors.c("text")
                        placeholderText: "What to draw: shape, material, colours"
                        placeholderTextColor: Colors.c("placeholder")
                        font.family: Colors.family()
                        font.pixelSize: Colors.size(12)
                        background: null
                        selectByMouse: true
                    }
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 4
                    Caption { text: "Filled from:" }
                    Repeater {
                        model: dialog.sourceTags
                        Tag { required property string modelData; text: modelData }
                    }
                    DmeButton {
                        text: "↺ Refill"
                        onClicked: dialog.refill()
                    }
                }
            }
        }

        Field {
            visible: dialog.editingRequest
            Layout.fillWidth: true
            implicitHeight: promptText.implicitHeight + 10
            Text {
                id: promptText
                anchors.fill: parent
                anchors.margins: 5
                text: "Prompt sent: " + (dialog.fullPrompt.length ? dialog.fullPrompt : "—")
                color: Colors.c("muted")
                wrapMode: Text.Wrap
                font.family: "Consolas"
                font.pixelSize: Colors.size(11)
            }
        }

        Field {
            visible: !dialog.editingRequest
            Layout.fillWidth: true
            implicitHeight: 32
            RowLayout {
                anchors.fill: parent
                anchors.margins: 4
                anchors.leftMargin: 8
                Caption {
                    Layout.fillWidth: true
                    elide: Text.ElideRight
                    wrapMode: Text.NoWrap
                    text: "“" + dialog.fullPrompt + "” · " + (dialog.model.label || "")
                }
                DmeButton {
                    text: "✎ Edit request"
                    enabled: !dialog.service.busy
                    onClicked: dialog.editingRequest = true
                }
            }
        }

        RowLayout {
            visible: !dialog.editingRequest
            Layout.fillWidth: true
            spacing: 4
            Heading { text: "Choose an option" }
            Item { Layout.fillWidth: true }
            Caption { text: "Background" }
            Repeater {
                model: ["checker", "grass", "dark", "light"]
                DmeButton {
                    required property string modelData
                    text: modelData.charAt(0).toUpperCase() + modelData.slice(1)
                    checked: dialog.backdrop === modelData
                    onClicked: dialog.backdrop = modelData
                }
            }
            Item { width: 8 }
            Repeater {
                model: [1, 2, 4]
                DmeButton {
                    required property int modelData
                    text: modelData + "×"
                    checked: dialog.zoom === modelData
                    onClicked: dialog.zoom = modelData
                }
            }
        }

        Flow {
            visible: !dialog.editingRequest
            Layout.fillWidth: true
            spacing: 8
            Field {
                width: 160
                height: 176
                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 6
                    Caption { text: "Current" }
                    SpritePreview {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        source: dialog.owner ? dialog.owner.currentImage : ""
                        background: dialog.backdrop
                        scale: dialog.zoom
                    }
                    Caption { text: dialog.frameWidth + "×" + dialog.frameHeight + " · in client" }
                }
            }
            Repeater {
                model: dialog.jobs
                Field {
                    id: card
                    required property var modelData
                    required property int index
                    width: 160
                    height: 176
                    border.color: dialog.selectedJob === modelData.id ? Colors.c("accent") : Colors.c("border")
                    border.width: dialog.selectedJob === modelData.id ? 2 : 1
                    MouseArea {
                        anchors.fill: parent
                        enabled: card.modelData.state === "completed"
                        cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: dialog.selectJob(card.modelData)
                    }
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 6
                        RowLayout {
                            Heading { text: "Option " + (card.index + 1) }
                            Item { Layout.fillWidth: true }
                            Caption {
                                text: card.modelData.state === "completed" ? "✓ done"
                                      : card.modelData.state === "failed" ? "failed"
                                      : card.modelData.state === "cancelled" ? "cancelled" : "⟳ " + card.modelData.state
                                color: card.modelData.state === "completed" ? "#3fb950"
                                       : card.modelData.state === "failed" ? "#f85149" : Colors.c("accent")
                            }
                        }
                        SpritePreview {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            source: card.modelData.image
                            background: dialog.backdrop
                            scale: dialog.zoom
                            Rectangle {
                                visible: card.modelData.image === ""
                                anchors.centerIn: parent
                                width: parent.width - 30
                                height: 4
                                radius: 2
                                color: Colors.c("border")
                                Rectangle {
                                    width: parent.width * card.modelData.progress / 100
                                    height: parent.height
                                    radius: 2
                                    color: Colors.c("accent")
                                }
                            }
                        }
                        RowLayout {
                            Caption {
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                                wrapMode: Text.NoWrap
                                text: card.modelData.message || (card.modelData.progress + " %")
                            }
                            DmeButton {
                                visible: card.modelData.cancellable
                                text: "Cancel"
                                onClicked: dialog.service.cancel(card.modelData.id)
                            }
                        }
                    }
                }
            }
        }

        RowLayout {
            visible: !dialog.editingRequest
            Layout.fillWidth: true
            spacing: 4
            Heading { text: "Fit into the object" }
            Item { width: 6 }
            Repeater {
                model: [
                    { mode: "keep", label: "Keep size" },
                    { mode: "scale", label: "Scale to " + dialog.frameWidth + "×" + dialog.frameHeight },
                    { mode: "crop", label: "Crop centre to " + dialog.frameWidth + "×" + dialog.frameHeight }
                ]
                DmeButton {
                    required property var modelData
                    text: modelData.label
                    checked: dialog.fitMode === modelData.mode
                    onClicked: dialog.fitMode = modelData.mode
                }
            }
            Item { Layout.fillWidth: true }
        }
        DmeCheckBox {
            visible: !dialog.editingRequest
            text: "Remove semi-transparent pixels (alpha below 50%)"
            checked: dialog.cleanAlpha
            onClicked: dialog.cleanAlpha = !dialog.cleanAlpha
        }

        Caption {
            Layout.fillWidth: true
            visible: text.length > 0
            color: dialog.statusError ? "#f85149" : Colors.c("muted")
            text: dialog.statusText.length ? dialog.statusText
                  : dialog.backend.category === 1 && !dialog.editingRequest ? "Outfits are not supported yet; save the PNG instead." : ""
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            DmeButton {
                visible: !dialog.editingRequest
                text: "Save PNG…"
                enabled: dialog.selected !== null && dialog.selected.state === "completed"
                onClicked: saveDialog.open()
            }
            DmeButton {
                visible: !dialog.editingRequest
                text: "↻ Generate again"
                enabled: !dialog.service.busy
                onClicked: dialog.generate()
            }
            Caption {
                visible: dialog.editingRequest
                Layout.fillWidth: true
                text: "Results stay in the history folder if you close this window."
            }
            Item { Layout.fillWidth: true; visible: !dialog.editingRequest }
            DmeButton {
                text: "Close"
                onClicked: dialog.close()
            }
            DmeButton {
                visible: !dialog.editingRequest
                objectName: "aiSpriteCreateNew"
                text: "Create as new object"
                enabled: dialog.canApply && dialog.backend.category === 0
                onClicked: dialog.apply(true)
            }
            DmeButton {
                visible: !dialog.editingRequest
                objectName: "aiSpriteReplace"
                text: "Replace sprite"
                variant: "primary"
                enabled: dialog.canApply
                onClicked: dialog.apply(false)
            }
            DmeButton {
                visible: dialog.editingRequest
                objectName: "aiSpriteGenerate"
                text: "Generate · " + dialog.cost + " credits"
                variant: "primary"
                enabled: dialog.service.configured && !dialog.service.busy && dialog.enoughCredits
                         && dialog.fullPrompt.length > 0 && dialog.fullPrompt.length <= 2000
                onClicked: dialog.generate()
            }
        }
    }

    FileDialog {
        id: saveDialog
        title: "Save generated PNG"
        fileMode: FileDialog.SaveFile
        nameFilters: ["PNG image (*.png)"]
        defaultSuffix: "png"
        onAccepted: {
            const error = dialog.service.exportResult(dialog.selectedJob, selectedFile.toString());
            dialog.statusError = error.length > 0;
            dialog.statusText = error.length ? error : "Saved " + selectedFile.toString();
        }
    }
}
