#ifndef BACKEND_H
#define BACKEND_H

#include <QObject>
#include <QQmlEngine>
#include <QJSEngine>
#include <QUrl>
#include <QFileInfo>
#include <QDateTime>
#include <QtQml/qqmlregistration.h>

#include "sprreader.h"
#include "clientloadservice.h"
#include "loadprofile.h"
#include "datreader.h"
#include "otbreader.h"
#include "otbmreader.h"
#include "otfireader.h"
#include "itemsxmlreader.h"
#include "documentmanager.h"
#include "filetools.h"
#include "tilesetstore.h"
#include "brushstore.h"
#include "uitheme.h"
#include "creaturestore.h"
#include "aimapassistant.h"
#include "aispritestudio.h"
#include "aiconnection.h"
#include "updateservice.h"
#include "worktimerservice.h"
#include "activityservice.h"
#include "hotkeysettings.h"
#include "luascriptengine.h"
#include "customgeneratorprofiles.h"
#include "tilemapgenbridge.h"
#include "tilemapgenprofiles.h"
#include "generationlibrary.h"

namespace ObjectEditor {
class EditorBackend;
}

class Backend : public QObject
{
    Q_OBJECT
    Q_PROPERTY(ClientLoadService *clientLoader READ clientLoader CONSTANT)
    QML_NAMED_ELEMENT(Backend)
    QML_SINGLETON
    Q_PROPERTY(SprReader *sprReader READ sprReader CONSTANT)
    Q_PROPERTY(DatReader *datReader READ datReader CONSTANT)
    Q_PROPERTY(OtbReader *otbReader READ otbReader CONSTANT)
    Q_PROPERTY(DocumentManager *docMgr READ docMgr CONSTANT)
    Q_PROPERTY(OtbmReader *otbmReader READ otbmReader NOTIFY otbmReaderChanged)
    Q_PROPERTY(FileTools *fileTools READ fileTools CONSTANT)
    Q_PROPERTY(TilesetStore *tilesetStore READ tilesetStore CONSTANT)
    Q_PROPERTY(BrushStore *brushStore READ brushStore CONSTANT)
    Q_PROPERTY(OtfiReader *otfiReader READ otfiReader CONSTANT)
    Q_PROPERTY(UiTheme *uiTheme READ uiTheme CONSTANT)
    Q_PROPERTY(CreatureStore *creatureStore READ creatureStore CONSTANT)
    Q_PROPERTY(ItemsXmlReader *itemsXml READ itemsXml CONSTANT)
    Q_PROPERTY(AiMapAssistant *aiMapAssistant READ aiMapAssistant CONSTANT)
    Q_PROPERTY(AiSpriteStudio *aiSpriteStudio READ aiSpriteStudio CONSTANT)
    Q_PROPERTY(AiConnection *aiConnection READ aiConnection CONSTANT)
    Q_PROPERTY(UpdateService *updateService READ updateService CONSTANT)
    Q_PROPERTY(WorkTimerService *workTimer READ workTimer CONSTANT)
    Q_PROPERTY(ActivityService *activity READ activity CONSTANT)
    Q_PROPERTY(HotkeySettings *hotkeys READ hotkeys CONSTANT)
    Q_PROPERTY(LuaScriptEngine *luaScripts READ luaScripts CONSTANT)
    Q_PROPERTY(GenerationLibrary *generationLibrary READ generationLibrary CONSTANT)
    Q_PROPERTY(TileMapGenBridge *tileMapGen READ tileMapGen CONSTANT)
    Q_PROPERTY(TileMapGenProfiles *tileMapGenProfiles READ tileMapGenProfiles CONSTANT)
    Q_PROPERTY(CustomGeneratorProfiles *generatorProfiles READ generatorProfiles CONSTANT)
    Q_PROPERTY(QObject *objectEditor READ objectEditor CONSTANT)

public:
    // An explicit parent makes QML use create() instead of constructing a second singleton.
    explicit Backend(QObject *parent);
    ~Backend() override;
    static Backend *create(QQmlEngine *engine, QJSEngine *scriptEngine);

    SprReader *sprReader() { return &m_sprReader; }
    DatReader *datReader() { return &m_datReader; }
    OtbReader *otbReader() { return &m_otbReader; }
    DocumentManager *docMgr() { return &m_docMgr; }
    OtbmReader *otbmReader() { return m_docMgr.current(); }
    FileTools *fileTools() { return &m_fileTools; }
    TilesetStore *tilesetStore() { return &m_tilesetStore; }
    BrushStore *brushStore() { return &m_brushStore; }
    OtfiReader *otfiReader() { return &m_otfiReader; }
    UiTheme *uiTheme() { return &m_uiTheme; }
    CreatureStore *creatureStore() { return &m_creatureStore; }
    ItemsXmlReader *itemsXml() { return &m_itemsXml; }
    AiMapAssistant *aiMapAssistant() { return &m_aiMapAssistant; }
    AiSpriteStudio *aiSpriteStudio() { return &m_aiSpriteStudio; }
    AiConnection *aiConnection() { return &m_aiConnection; }
    UpdateService *updateService() { return &m_updateService; }
    ClientLoadService *clientLoader() { return m_clientLoader; }
    WorkTimerService *workTimer() { return &m_workTimer; }
    ActivityService *activity() { return &m_activity; }
    HotkeySettings *hotkeys() { return &m_hotkeys; }
    LuaScriptEngine *luaScripts() { return &m_luaScripts; }
    GenerationLibrary *generationLibrary() { return &m_generationLibrary; }
    TileMapGenBridge *tileMapGen() { return &m_tileMapGen; }
    TileMapGenProfiles *tileMapGenProfiles() { return &m_tileMapGenProfiles; }
    CustomGeneratorProfiles *generatorProfiles() { return &m_generatorProfiles; }

    QObject *objectEditor() const;

    Q_INVOKABLE int preloadPaletteSprites() {
        LoadProfile::Scope timing(QStringLiteral("palette_visibility"));
        return m_sprReader.preloadItemImageSources(&m_datReader);
    }
    Q_INVOKABLE void traceLoadStage(const QString &stage) { LoadProfile::record(stage); }

    Q_INVOKABLE QString clientFingerprint(const QString &dat, const QString &spr,
                                          const QString &otb, int version,
                                          bool extended, bool alpha,
                                          bool frameDurations, bool frameGroups) const {
        return ClientLoadService::fingerprint(dat, spr, otb, version, extended, alpha,
                                              frameDurations, frameGroups);
    }

    Q_INVOKABLE QString previewScreenshotPath() const;
    Q_INVOKABLE QUrl spriteExportUrl(int serverId) const;
    // Returns an empty string on success, otherwise a user-visible error.
    Q_INVOKABLE QString exportSprite(int serverId, const QUrl &destination, bool doodad = false);
    Q_INVOKABLE QUrl obdExportUrl(int serverId) const;
    Q_INVOKABLE QString exportObd(int serverId, const QUrl &destination);
    Q_INVOKABLE QString exportGroundBrush(const QVariantList &cells, const QUrl &destination);
    Q_INVOKABLE QString exportWallBrush(const QVariantList &cells, const QUrl &destination);
    Q_INVOKABLE QString exportGroundBrushes(const QVariantList &brushes, const QUrl &destination);
    Q_INVOKABLE QString exportWallBrushes(const QVariantList &brushes, const QUrl &destination);
    /** Opens the loaded profile's DAT/SPR and items.otb/items.xml in the object editor.
     *  Returns an empty string on success, otherwise a user-visible error. */
    Q_INVOKABLE QString openObjectEditor();

signals:
    void otbmReaderChanged();

private:
    friend class ClientLoadService;
    ClientLoadService *m_clientLoader = nullptr;
    ObjectEditor::EditorBackend *m_objectEditor = nullptr;
    static Backend *s_instance;
    SprReader m_sprReader;
    DatReader m_datReader;
    ItemsXmlReader m_itemsXml;
    OtbReader m_otbReader;
    DocumentManager m_docMgr;
    FileTools m_fileTools;
    TilesetStore m_tilesetStore;
    BrushStore m_brushStore;
    CreatureStore m_creatureStore;
    OtfiReader m_otfiReader;
    UiTheme m_uiTheme;
    AiMapAssistant m_aiMapAssistant;
    AiSpriteStudio m_aiSpriteStudio;
    AiConnection m_aiConnection;
    UpdateService m_updateService;
    WorkTimerService m_workTimer;
    ActivityService m_activity;
    HotkeySettings m_hotkeys;
    LuaScriptEngine m_luaScripts;
    CustomGeneratorProfiles m_generatorProfiles;
    TileMapGenBridge m_tileMapGen;
    TileMapGenProfiles m_tileMapGenProfiles;
    GenerationLibrary m_generationLibrary;
};

#endif
