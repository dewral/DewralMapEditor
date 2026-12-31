#ifndef MAPVIEW_H
#define MAPVIEW_H

#include <QQuickItem>
#include <QtQml/qqmlregistration.h>
#include <QHash>
#include <QSet>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QRandomGenerator>
#include <QPointF>
#include <QRect>
#include <QElapsedTimer>
#include <QVariantList>
#include <QVector>
#include <QVector3D>
#include <QFuture>
#include <algorithm>
#include <vector>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <atomic>
#include <functional>
#include <optional>
#include <set>
#include <map>
#include <tuple>
#include <utility>

#include "otbmreader.h"
#include "otbreader.h"
#include "datreader.h"
#include "sprreader.h"
#include "brushstore.h"
#include "creaturestore.h"
#include "mapservices.h"
#include "wheelsteps.h"
#include "mappathbuilder.h"
#include "mapterraingenerator.h"
#include "mapterrainprofile.h"
#include "mapdungeongenerator.h"
#include "mapgroundclustergenerator.h"

class QTimer;
struct AiOperation;

class MapView : public QQuickItem
{
    Q_OBJECT
    QML_NAMED_ELEMENT(MapView)
    Q_PROPERTY(OtbmReader *otbm READ otbm WRITE setOtbm NOTIFY readersChanged)
    Q_PROPERTY(OtbReader *otb READ otb WRITE setOtb NOTIFY readersChanged)
    Q_PROPERTY(DatReader *dat READ dat WRITE setDat NOTIFY readersChanged)
    Q_PROPERTY(SprReader *spr READ spr WRITE setSpr NOTIFY readersChanged)
    Q_PROPERTY(int floor READ floor WRITE setFloor NOTIFY floorChanged)
    Q_PROPERTY(int tileSize READ tileSize WRITE setTileSize NOTIFY tileSizeChanged)
    Q_PROPERTY(int spriteCount READ spriteCount NOTIFY atlasChanged)
    Q_PROPERTY(bool atlasBuilding READ atlasBuilding NOTIFY atlasBuildingChanged)
    Q_PROPERTY(QVariantMap hotkeyBindings MEMBER m_hotkeyBindings NOTIFY hotkeyBindingsChanged)
    Q_PROPERTY(bool commandHotkeysEnabled MEMBER m_commandHotkeysEnabled NOTIFY hotkeyBindingsChanged)

    Q_PROPERTY(bool showLowerFloors READ showLowerFloors WRITE setShowLowerFloors NOTIFY showLowerFloorsChanged)

    Q_PROPERTY(bool showShade READ showShade WRITE setShowShade NOTIFY showShadeChanged)

    Q_PROPERTY(bool placeEffect READ placeEffect WRITE setPlaceEffect NOTIFY placeEffectChanged)

    Q_PROPERTY(int brushSize READ brushSize WRITE setBrushSize NOTIFY brushParamsChanged)

    Q_PROPERTY(QString brushShape READ brushShape WRITE setBrushShape NOTIFY brushParamsChanged)
    Q_PROPERTY(int selectionCount READ selectionCount NOTIFY selectionChanged)
    Q_PROPERTY(bool queryBusy READ queryBusy NOTIFY queryBusyChanged)
    Q_PROPERTY(int queryProgress READ queryProgress NOTIFY queryProgressChanged)
    Q_PROPERTY(bool hasClipboard READ hasClipboard NOTIFY clipboardChanged)

    Q_PROPERTY(bool pasting READ pasting NOTIFY pastingChanged)

    Q_PROPERTY(bool automagic READ automagic WRITE setAutomagic NOTIFY automagicChanged)
    Q_PROPERTY(bool optionalBorderMode READ optionalBorderMode WRITE setOptionalBorderMode NOTIFY optionalBorderModeChanged)
    Q_PROPERTY(bool pathPreserveGround MEMBER m_pathPreserveGround NOTIFY pathBuilderChanged)
    Q_PROPERTY(QString hoverText READ hoverText NOTIFY hoverChanged)
    Q_PROPERTY(int hoverX READ hoverX NOTIFY hoverChanged)
    Q_PROPERTY(int hoverY READ hoverY NOTIFY hoverChanged)

    Q_PROPERTY(int brushServerId READ brushServerId WRITE setBrushServerId NOTIFY brushChanged)
    Q_PROPERTY(QString doodadBrush READ doodadBrush NOTIFY brushChanged)
    Q_PROPERTY(int doodadRotation READ doodadRotation WRITE setDoodadRotation NOTIFY brushChanged)

    Q_PROPERTY(QString creatureBrush READ creatureBrush WRITE setCreatureBrush NOTIFY brushChanged)
    Q_PROPERTY(bool creatureBrushIsNpc READ creatureBrushIsNpc NOTIFY brushChanged)
    Q_PROPERTY(bool spawnBrush READ spawnBrush WRITE setSpawnBrush NOTIFY brushChanged)
    Q_PROPERTY(int creatureSpawntime READ creatureSpawntime WRITE setCreatureSpawntime NOTIFY brushChanged)
    Q_PROPERTY(int spawnBrushRadius READ spawnBrushRadius WRITE setSpawnBrushRadius NOTIFY brushChanged)

    Q_PROPERTY(int houseBrush READ houseBrush WRITE setHouseBrush NOTIFY brushChanged)
    Q_PROPERTY(bool houseExitMode READ houseExitMode WRITE setHouseExitMode NOTIFY brushChanged)

    Q_PROPERTY(bool torchOn READ torchOn WRITE setTorchOn NOTIFY torchChanged)
    Q_PROPERTY(int lightAmbientColor READ lightAmbientColor WRITE setLightAmbientColor NOTIFY torchChanged)
    Q_PROPERTY(int lightAmbient READ lightAmbient WRITE setLightAmbient NOTIFY torchChanged)

    Q_PROPERTY(bool showAnimations READ showAnimations WRITE setShowAnimations NOTIFY showAnimationsChanged)
    Q_PROPERTY(bool minimapOn READ minimapOn WRITE setMinimapOn NOTIFY minimapOnChanged)

    Q_PROPERTY(bool showGrid READ showGrid WRITE setShowGrid NOTIFY viewFlagsChanged)
    Q_PROPERTY(bool showWallOutlines READ showWallOutlines WRITE setShowWallOutlines NOTIFY viewFlagsChanged)
    Q_PROPERTY(bool showPathing READ showPathing WRITE setShowPathing NOTIFY viewFlagsChanged)
    Q_PROPERTY(bool showCreatures READ showCreatures WRITE setShowCreatures NOTIFY viewFlagsChanged)
    Q_PROPERTY(bool showSpawns READ showSpawns WRITE setShowSpawns NOTIFY viewFlagsChanged)
    Q_PROPERTY(bool showHouses READ showHouses WRITE setShowHouses NOTIFY viewFlagsChanged)
    Q_PROPERTY(bool showZones READ showZones WRITE setShowZones NOTIFY viewFlagsChanged)
    Q_PROPERTY(bool modernZones READ modernZones WRITE setModernZones NOTIFY viewFlagsChanged)
    Q_PROPERTY(QColor selectionColor READ selectionColor WRITE setSelectionColor NOTIFY viewFlagsChanged)
    Q_PROPERTY(double selectionOpacity READ selectionOpacity WRITE setSelectionOpacity NOTIFY viewFlagsChanged)
    Q_PROPERTY(QVariantList zoneColors READ zoneColors WRITE setZoneColors NOTIFY viewFlagsChanged)
    Q_PROPERTY(QVariantList zoneOpacities READ zoneOpacities WRITE setZoneOpacities NOTIFY viewFlagsChanged)
    Q_PROPERTY(int visibleZoneMask READ visibleZoneMask WRITE setVisibleZoneMask NOTIFY viewFlagsChanged)
    Q_PROPERTY(double tilesOpacity READ tilesOpacity WRITE setTilesOpacity NOTIFY viewFlagsChanged)
    Q_PROPERTY(double itemsOpacity READ itemsOpacity WRITE setItemsOpacity NOTIFY viewFlagsChanged)
    Q_PROPERTY(double houseOpacity READ houseOpacity WRITE setHouseOpacity NOTIFY viewFlagsChanged)

    Q_PROPERTY(bool showZonesAlways READ showZonesAlways WRITE setShowZonesAlways NOTIFY viewFlagsChanged)

    Q_PROPERTY(bool pixelPerfectSelection READ pixelPerfectSelection WRITE setPixelPerfectSelection NOTIFY selectionOptionsChanged)
    Q_PROPERTY(int selectionFloors READ selectionFloors WRITE setSelectionFloors NOTIFY selectionOptionsChanged)

    Q_PROPERTY(bool compensatedSelect READ compensatedSelect WRITE setCompensatedSelect NOTIFY selectionOptionsChanged)

    Q_PROPERTY(bool selectionMode READ selectionMode WRITE setSelectionMode NOTIFY selectionModeChanged)
    Q_PROPERTY(bool lassoMode READ lassoMode WRITE setLassoMode NOTIFY lassoModeChanged)

    Q_PROPERTY(int numberedZoneId READ numberedZoneId WRITE setNumberedZoneId NOTIFY brushParamsChanged)
    Q_PROPERTY(bool showNumberedZones READ showNumberedZones WRITE setShowNumberedZones NOTIFY viewFlagsChanged)
    Q_PROPERTY(int activeZone READ activeZone WRITE setActiveZone NOTIFY activeZoneChanged)

    Q_PROPERTY(bool eraseMode READ eraseMode WRITE setEraseMode NOTIFY eraseModeChanged)
    Q_PROPERTY(bool pathBuilderActive READ pathBuilderActive NOTIFY pathBuilderChanged)
    Q_PROPERTY(bool pathBuilderDrawing READ pathBuilderDrawing NOTIFY pathBuilderChanged)
    Q_PROPERTY(int pathPreviewCount READ pathPreviewCount NOTIFY pathBuilderChanged)
    Q_PROPERTY(bool terrainPreviewActive READ terrainPreviewActive NOTIFY terrainGeneratorChanged)
    Q_PROPERTY(int generationPaintMode MEMBER m_generationPaintMode NOTIFY generationMaskChanged)
    Q_PROPERTY(bool generationInputBlocked MEMBER m_generationInputBlocked NOTIFY generationBrushChanged)
    Q_PROPERTY(int generationBrushWidth MEMBER m_generationBrushWidth NOTIFY generationBrushChanged)
    Q_PROPERTY(int generationBrushRoughness MEMBER m_generationBrushRoughness NOTIFY generationBrushChanged)
    Q_PROPERTY(uint generationBrushSeed MEMBER m_generationBrushSeed NOTIFY generationBrushChanged)
    Q_PROPERTY(bool generationConnectRooms MEMBER m_generationConnectRooms NOTIFY generationBrushChanged)
    Q_PROPERTY(QVariantList generationMask READ generationMask NOTIFY generationMaskChanged)
    Q_PROPERTY(QVariantList generationPaths READ generationPaths NOTIFY generationMaskChanged)
    Q_PROPERTY(bool generationPreviewActive READ generationPreviewActive NOTIFY generationPreviewChanged)
    Q_PROPERTY(quint64 generationRevision READ generationRevision NOTIFY generationInvalidated)
    Q_PROPERTY(bool luaPreviewActive READ luaPreviewActive NOTIFY luaPreviewChanged)
    Q_PROPERTY(int terrainPreviewCount READ terrainPreviewCount NOTIFY terrainGeneratorChanged)
    Q_PROPERTY(bool groundClusterStampActive READ groundClusterStampActive NOTIFY groundClusterStampChanged)
    Q_PROPERTY(uint groundClusterStampSeed READ groundClusterStampSeed NOTIFY groundClusterStampChanged)
    Q_PROPERTY(bool terrainLearningBusy READ terrainLearningBusy NOTIFY terrainLearningChanged)
    Q_PROPERTY(bool dungeonPreviewActive READ dungeonPreviewActive NOTIFY dungeonGeneratorChanged)
    Q_PROPERTY(int dungeonPreviewCount READ dungeonPreviewCount NOTIFY dungeonGeneratorChanged)
    Q_PROPERTY(QString activeMaterialBrush READ activeMaterialBrush NOTIFY brushChanged)
    Q_PROPERTY(QString activeGroundBrush READ activeGroundBrush NOTIFY brushChanged)

public:
    explicit MapView(QQuickItem *parent = nullptr);
    ~MapView() override;

    OtbmReader *otbm() const { return m_otbm; }
    OtbReader *otb() const { return m_otb; }
    DatReader *dat() const { return m_dat; }
    SprReader *spr() const { return m_spr; }
    int floor() const { return m_navigationController.floor(); }
    int tileSize() const { return m_navigationController.tileSize(); }
    int spriteCount() const { return m_atlasService.spriteCount(); }
    bool atlasBuilding() const { return m_atlasBuilding; }
    int selectionCount() const { return m_selectionController.selected().size(); }
    bool queryBusy() const { return m_queryBusy; }
    int queryProgress() const { return m_queryProgress.load(std::memory_order_relaxed); }
    QString hoverText() const { return m_hoverText; }
    int hoverX() const { return m_hoverX; }
    int hoverY() const { return m_hoverY; }
    int brushServerId() const { return m_brushController.serverId(); }
    QString doodadBrush() const { return m_brushController.doodadBrush(); }
    int doodadRotation() const { return m_brushController.doodadRotation(); }
    bool selectionMode() const { return m_editController.selectionMode(); }
    void setSelectionMode(bool on);
    bool lassoMode() const { return m_selectionController.lassoMode(); }
    void setLassoMode(bool on);
    int numberedZoneId() const { return m_numberedZoneId; }
    void setNumberedZoneId(int id) {
        id = std::clamp(id, 0, 65535);
        if (m_numberedZoneId == id) return;
        m_numberedZoneId = id;
        ++m_metadataOverlayVersion;
        emit brushParamsChanged(); emit contentUpdated(); update();
    }
    bool showNumberedZones() const { return m_showNumberedZones; }
    void setShowNumberedZones(bool on) {
        if (m_showNumberedZones == on) return;
        m_showNumberedZones = on;
        ++m_metadataOverlayVersion;
        emit viewFlagsChanged(); emit contentUpdated(); update();
    }
    Q_INVOKABLE QVariantList findNumberedZoneAreas(int id = 0, bool selectionOnly = false) const;
    void renderCollectNumberedZones(std::array<std::vector<float>, 8> &out,
                                    std::array<std::vector<float>, 8> *borders = nullptr) const;
    int activeZone() const { return static_cast<int>(m_editController.activeZone()); }
    void setActiveZone(int zone);
    bool eraseMode() const { return m_editController.eraseMode(); }
    bool pathBuilderActive() const { return m_pathBuilder.active(); }
    bool pathBuilderDrawing() const { return m_pathBuilder.drawing(); }
    int pathPreviewCount() const { return m_pathBuilder.placements().size(); }
    bool terrainPreviewActive() const {
        return !m_terrainPreview.isEmpty() || !m_terrainDecorationPreview.isEmpty();
    }
    int terrainPreviewCount() const { return m_terrainPreview.size(); }
    bool luaPreviewActive() const { return !m_luaPreviewTiles.isEmpty(); }
    bool groundClusterStampActive() const { return m_groundClusterStampActive; }
    uint groundClusterStampSeed() const { return m_groundClusterStampSeed; }
    bool terrainLearningBusy() const { return m_terrainLearningBusy; }
    bool dungeonPreviewActive() const { return !m_dungeonPreview.isEmpty(); }
    int dungeonPreviewCount() const { return m_dungeonPreview.size(); }
    void setEraseMode(bool on);
    Q_INVOKABLE void toggleSelectionMode() {
        if (m_editController.selectionMode()) {
            setSelectionMode(false);
        } else {
            setLassoMode(false);
            setSelectionMode(true);
        }
    }

    void setBrushServerId(int serverId) { applyBrushServerId(serverId, false); }

    Q_INVOKABLE void useGroundBrush(int serverId) { applyBrushServerId(serverId, true); }
    Q_INVOKABLE bool useGroundBrushName(const QString &name);
    Q_INVOKABLE QString typedBrushName(const QString &kind, int serverId) const;
    Q_INVOKABLE bool useTypedBrush(const QString &kind, int serverId);
    Q_INVOKABLE bool useNamedPaletteBrush(const QString &kind, const QString &name, int serverId);
    QString activeMaterialBrush() const;
    Q_INVOKABLE void useDoodadBrush(const QString &name);
    Q_INVOKABLE void setDoodadRotation(int quarterTurns);
    Q_INVOKABLE void rotateDoodadBrush();

    Q_INVOKABLE void setBrushStore(BrushStore *bs);
    OtbmItemTypes mapItemTypes() const;

    Q_INVOKABLE void setCreatureStore(CreatureStore *cs);

    Q_INVOKABLE QString brushForServerId(int serverId) const {
        if (!m_brushController.store() || serverId <= 0) return QString();
        QString n = m_brushController.store()->groundBrushForServerId(serverId);
        if (n.isEmpty()) n = m_brushController.store()->wallBrushForServerId(serverId);
        if (n.isEmpty()) n = m_brushController.store()->doodadBrushForServerId(serverId);
        if (n.isEmpty()) n = m_brushController.store()->carpetBrushForServerId(serverId);
        if (n.isEmpty()) n = m_brushController.store()->tableBrushForServerId(serverId);
        return n;
    }

    QString creatureBrush() const { return m_brushController.creatureBrush(); }
    bool creatureBrushIsNpc() const { return m_brushController.creatureBrushIsNpc(); }
    void setCreatureBrush(const QString &name);
    Q_INVOKABLE void selectCreatureBrush(const QString &name, bool isNpc);
    bool spawnBrush() const { return m_brushController.spawnBrush(); }
    void setSpawnBrush(bool on);
    int creatureSpawntime() const { return m_brushController.creatureSpawntime(); }
    void setCreatureSpawntime(int s) {
        s = std::clamp(s, 1, 86400);
        if (m_brushController.creatureSpawntime() == s) return;
        m_brushController.creatureSpawntime() = s;
        emit brushChanged();
    }
    bool showAnimations() const { return m_showAnimations; }

    void setShowAnimations(bool on);

    void animTick();
    bool minimapOn() const { return m_minimapOn; }
    void setMinimapOn(bool on) {
        if (m_minimapOn == on) return;
        m_minimapOn = on;
        emit minimapOnChanged();
    }

    bool showGrid() const { return m_showGrid; }
    void setShowGrid(bool on) {
        if (m_showGrid == on) return;
        m_showGrid = on;
        ++m_dataVersion;
        emit viewFlagsChanged();
        emit contentUpdated(); update();
    }
    bool showWallOutlines() const { return m_showWallOutlines; }
    void setShowWallOutlines(bool on) {
        if (m_showWallOutlines == on) return;
        m_showWallOutlines = on;
        ++m_dataVersion;
        emit viewFlagsChanged();
        emit contentUpdated(); update();
    }
    bool showPathing() const { return m_showPathing; }
    void setShowPathing(bool on) {
        if (m_showPathing == on) return;
        m_showPathing = on;
        ++m_dataVersion;
        emit viewFlagsChanged();
        emit contentUpdated(); update();
    }
    bool showSpawns() const { return m_showSpawns; }
    void setShowSpawns(bool on) {
        if (m_showSpawns == on) return;
        m_showSpawns = on;
        ++m_metadataOverlayVersion;
        ++m_dataVersion;
        emit viewFlagsChanged();
        emit contentUpdated(); update();
    }
    bool showCreatures() const { return m_showCreatures; }
    void setShowCreatures(bool on) { setBakedViewFlag(m_showCreatures, on); }
    bool showHouses() const { return m_showHouses; }
    void setShowHouses(bool on) { setBakedViewFlag(m_showHouses, on); }
    bool showZones() const { return m_showZones; }
    bool modernZones() const { return m_modernZones; }
    double tilesOpacity() const { return m_tilesOpacity; }
    double itemsOpacity() const { return m_itemsOpacity; }
    double houseOpacity() const { return m_houseOpacity; }
    void setHouseOpacity(double value) { setLayerOpacity(m_houseOpacity, value); }
    void setTilesOpacity(double value) { setLayerOpacity(m_tilesOpacity, value); }
    void setItemsOpacity(double value) { setLayerOpacity(m_itemsOpacity, value); }
    void setModernZones(bool on) { setBakedViewFlag(m_modernZones, on); }
    QColor selectionColor() const { return m_selectionColor; }
    void setSelectionColor(const QColor &color) {
        if (!color.isValid() || color == m_selectionColor) return;
        m_selectionColor = QColor(color.red(), color.green(), color.blue());
        emit viewFlagsChanged(); emit contentUpdated(); update();
    }
    double selectionOpacity() const { return m_selectionOpacity; }
    /** The tint would hide the colours of a waiting AI proposal, which has its own outline. */
    double renderSelectionOpacity() const { return m_aiProposal ? 0.0 : m_selectionOpacity; }
    void setSelectionOpacity(double value) {
        if (!std::isfinite(value)) return;
        value = qBound(0.0, value, 1.0);
        if (value == m_selectionOpacity) return;
        m_selectionOpacity = value;
        emit viewFlagsChanged(); emit contentUpdated(); update();
    }
    QVariantList zoneColors() const { return m_zoneColors; }
    void setZoneColors(const QVariantList &values) {
        if (values.size() != 5) return;
        QVariantList clean;
        for (const auto &value : values) {
            const QColor color(value.toString());
            if (!color.isValid()) return;
            clean.append(color.name(QColor::HexRgb));
        }
        if (clean == m_zoneColors) return;
        m_zoneColors = clean;
        m_zoneLabelCacheVersion = ~quint64(0);
        ++m_metadataOverlayVersion;
        emit viewFlagsChanged(); emit contentUpdated(); update();
    }
    QVariantList zoneOpacities() const { return m_zoneOpacities; }
    void setZoneOpacities(const QVariantList &values) {
        if (values.size() != 4) return;
        QVariantList clean;
        for (const auto &value : values) {
            bool ok = false;
            const double alpha = value.toDouble(&ok);
            if (!ok || !std::isfinite(alpha)) return;
            clean.append(qBound(0.0, alpha, 1.0));
        }
        if (clean == m_zoneOpacities) return;
        m_zoneOpacities = clean;
        ++m_metadataOverlayVersion;
        emit viewFlagsChanged(); emit contentUpdated(); update();
    }
    int visibleZoneMask() const { return m_visibleZoneMask; }
    void setVisibleZoneMask(int mask) {
        mask &= 29;
        if (mask == m_visibleZoneMask) return;
        m_visibleZoneMask = mask;
        ++m_metadataOverlayVersion;
        emit viewFlagsChanged(); emit contentUpdated(); update();
    }
    void setShowZones(bool on) { setBakedViewFlag(m_showZones, on); }
    bool showZonesAlways() const { return m_showZonesAlways; }
    void setShowZonesAlways(bool on) {
        if (m_showZonesAlways == on) return;
        m_showZonesAlways = on;
        ++m_metadataOverlayVersion;
        ++m_dataVersion;
        emit viewFlagsChanged();
        emit contentUpdated(); update();
    }
    bool torchOn() const { return m_torchOn; }
    void setTorchOn(bool on) {
        if (m_torchOn == on) return;
        m_torchOn = on;

        emit torchChanged();
        emit contentUpdated(); update();
    }
    int lightAmbientColor() const { return m_lightAmbientColor; }
    void setLightAmbientColor(int value) {
        value = std::clamp(value, 0, 215);
        if (m_lightAmbientColor == value) return;
        m_lightAmbientColor = value;

        emit torchChanged();
        emit contentUpdated(); update();
    }
    int lightAmbient() const { return m_lightAmbient; }
    void setLightAmbient(int value) {
        value = std::clamp(value, 0, 255);
        if (m_lightAmbient == value) return;
        m_lightAmbient = value;

        emit torchChanged();
        emit contentUpdated(); update();
    }

    bool pixelPerfectSelection() const { return m_selectionController.pixelPerfect; }
    void setPixelPerfectSelection(bool value) {
        if (m_selectionController.pixelPerfect == value) return;
        m_selectionController.pixelPerfect = value;
        emit selectionOptionsChanged();
    }
    int selectionFloors() const { return m_selectionController.floorMode(); }
    void setSelectionFloors(int m) {
        m = std::clamp(m, 0, 2);
        if (m_selectionController.floorMode() == m) return;
        m_selectionController.floorMode() = m;
        emit selectionOptionsChanged();
    }
    bool compensatedSelect() const { return m_selectionController.compensated(); }
    void setCompensatedSelect(bool on) {
        if (m_selectionController.compensated() == on) return;
        m_selectionController.compensated() = on;
        emit selectionOptionsChanged();
    }

    int houseBrush() const { return m_brushController.houseBrush(); }
    void setHouseBrush(int id);
    bool houseExitMode() const { return m_brushController.houseExitMode(); }
    void setHouseExitMode(bool on);
    Q_INVOKABLE bool setHouseExitAt(int x, int y, int z);
    bool canSetHouseExitAt(int x, int y, int z) const;

    int spawnBrushRadius() const { return m_brushController.spawnRadius(); }
    void setSpawnBrushRadius(int r) {
        r = std::clamp(r, 1, 15);
        if (m_brushController.spawnRadius() == r) return;
        m_brushController.spawnRadius() = r;
        emit brushChanged();
    }

    Q_INVOKABLE QString doodadPreviewSource(int serverId) const;
    Q_INVOKABLE QString doodadPreviewSourceForName(const QString &name) const;

    QString activeGroundBrush() const { return m_brushController.groundBrush(); }
    bool showLowerFloors() const { return m_showLowerFloors; }
    void setShowLowerFloors(bool on);
    bool showShade() const { return m_showShade; }
    void setShowShade(bool on) {
        if (m_showShade == on) return;
        m_showShade = on;
        emit showShadeChanged();
        emit contentUpdated(); update();
    }

    bool renderShowShade() const { return m_showShade; }
    bool placeEffect() const { return m_placeEffect; }
    void setPlaceEffect(bool on) { if (m_placeEffect != on) { m_placeEffect = on; emit placeEffectChanged(); } }
    int brushSize() const { return m_brushController.size(); }
    void setBrushSize(int size) {
        if (m_brushController.setSize(size)) {
            emit brushParamsChanged();
            emit contentUpdated();
            update();
        }
    }
    QString brushShape() const { return m_brushController.shape(); }
    void setBrushShape(const QString &s) {
        if (m_brushController.setShape(s)) {
            emit brushParamsChanged();
            emit contentUpdated();
            update();
        }
    }

    bool brushCovers(int dx, int dy) const {
        return m_brushController.covers(dx, dy);
    }

    const QImage &minimapImage();
    const QImage &minimapImageForFloor(int z, MapMinimapService &cache) { return cache.image(z,m_chunkStore.tiles(),m_otb,m_dat); }
    int minimapOriginX() const { return m_minimapService.originX(); }
    int minimapOriginY() const { return m_minimapService.originY(); }
    quint32 minimapVersion() const { return m_minimapService.version(); }

    int renderAtlasGeneration() const { return m_atlasService.generation(); }
    MapAtlasService::Upload renderAtlasUpload(quint64 epoch, int count) const {
        return m_atlasService.uploadSince(epoch, count);
    }
    Q_INVOKABLE double renderOriginX() const { return m_navigationController.originX(); }
    Q_INVOKABLE QVariantList visibleZoneLabels() const;
    Q_INVOKABLE bool zoneLabelEditInProgress() const {
        return m_brushController.painting() || m_selectionController.moving();
    }
    Q_INVOKABLE double renderOriginY() const { return m_navigationController.originY(); }
    double renderPointerVisualOffsetX() const;
    double renderPointerVisualOffsetY() const;
    bool navigationActive() const {
        return !m_navigationController.heldArrows().isEmpty();
    }
    bool advanceNavigationFrame();
    bool pointerMovePending() const { return m_pointerMovePending; }
    bool advancePointerFrame();
    int renderBottomFloor() const {
        if (!m_showLowerFloors) return m_navigationController.floor();
        return (m_navigationController.floor() < 8) ? 7 : std::min(15, m_navigationController.floor() + 2);
    }

    int renderQuadCacheVersion() const {
        return m_chunkStore.cacheVersion().load(std::memory_order_relaxed);
    }
    int renderChunkCacheResetVersion() const {
        return m_chunkStore.resetVersion().load(std::memory_order_relaxed);
    }
    void renderTakeDirtyChunks(QVector<QPair<int, quint64>> &out);

    quint64 renderContentVersion() const;
    /** Content version for the light grid: animation and selection changes leave it alone. */
    quint64 renderLightVersion() const;
    quint64 renderMetadataOverlayVersion() const;
    quint64 renderPointerOverlayVersion() const;

    static constexpr quint32 kChunkEmpty   = 0;
    static constexpr quint32 kChunkPending = 0xFFFFFFFFu;

    quint32 renderChunkVersion(int z, quint64 chunkKey);

    void renderRequestChunk(int z, quint64 chunkKey) { requestChunkQuads(z, chunkKey); }

    quint32 renderCollectChunkInstances(int z, quint64 chunkKey, bool groundOnly,
                                    std::vector<float> &out);

    void renderCollectEffectInstances(std::vector<float> &out);

    bool hasActiveEffects() const { return !m_activeEffects.empty(); }
    bool editingStrokeActive() const { return m_brushController.painting(); }

    void renderCollectBrushCursorInstances(std::vector<float> &out,
                                       std::vector<float> &outBorder);

    void renderCollectSpawnMarkInstances(std::vector<float> &out, std::vector<float> &outSel, std::vector<float> *fill = nullptr);

    void renderBuildPreviewLightGrid(int firstFloor, int lastFloor,
                                 int tx, int ty, int tw, int th,
                                 qreal playerX, qreal playerY, int playerZ,
                                 int ambientLevel,
                                 std::vector<uint32_t> &out) const;

    void renderCollectGhostInstances(std::vector<float> &out);
    void renderCollectGridInstances(std::vector<float> &out);

    void renderCollectWallOutlineInstances(std::vector<float> &out);
    void renderCollectPathingInstances(std::vector<float> &out);
    void renderCollectFloorChangeInstances(std::vector<float> &outDown,
                                       std::vector<float> &outUp);
    void renderCollectTerrainPreviewInstances(std::vector<float> &outLand,
                                          std::vector<float> &outBeach,
                                          std::vector<float> &outWater,
                                          std::vector<float> &outMountain);
    void renderCollectTerrainSpritePreviewInstances(std::vector<float> &out);
    void renderCollectDungeonPreviewInstances(std::vector<float> &outRooms,
                                          std::vector<float> &outCorridors,
                                          std::vector<float> &outEntrance,
                                          std::vector<float> &outBoss,
                                          std::vector<float> &outWalls);

    void renderCollectZoneMarkInstances(std::vector<float> &outHouse,
                                    std::vector<float> &outSelectedHouse,
                                    std::vector<float> &outPz,
                                    std::vector<float> &outNoPvp,
                                    std::vector<float> &outNoLogout,
                                    std::vector<float> &outPvp, std::array<std::vector<float>, 6> &outBorders);

    bool renderRubberBandRect(double &x0, double &y0, double &x1, double &y1) const {
        if (!m_selectionController.selecting()) return false;
        x0 = std::min(m_selectionController.anchorX(), m_selectionController.rubberX()) * kSprite;
        y0 = std::min(m_selectionController.anchorY(), m_selectionController.rubberY()) * kSprite;
        x1 = (std::max(m_selectionController.anchorX(), m_selectionController.rubberX()) + 1) * kSprite;
        y1 = (std::max(m_selectionController.anchorY(), m_selectionController.rubberY()) + 1) * kSprite;
        return true;
    }

    bool renderBrushRect(double &x0, double &y0, double &x1, double &y1) const {
        if (m_selectionController.moving() || m_selectionController.selecting() || m_editController.selectionMode()
            || m_hoverX < 0) return false;
        if (m_brushController.serverId() <= 0 && m_editController.activeZone() == 0
            && !m_editController.eraseMode() && !m_brushController.optionalBorderBrush()) return false;
        const int r = m_brushController.size();
        x0 = static_cast<double>((m_hoverX - r) * kSprite);
        y0 = static_cast<double>((m_hoverY - r) * kSprite);
        x1 = static_cast<double>((m_hoverX + r + 1) * kSprite);
        y1 = static_cast<double>((m_hoverY + r + 1) * kSprite);
        return true;
    }

    void setOtbm(OtbmReader *reader);
    void setOtb(OtbReader *reader);
    void setDat(DatReader *reader);
    void setSpr(SprReader *reader);
    void setFloor(int floor);
    void setTileSize(int size);

    Q_INVOKABLE bool loadMap(const QString &path);
    Q_INVOKABLE void setClientAtlasIdentity(const QString &identity);
    Q_INVOKABLE void awaitInitialView();
    quint64 initialViewToken() const { return m_initialViewToken.load(); }
    void completeInitialView(quint64 token);
    Q_INVOKABLE QVariantMap importMap(const QString &path, int offsetX, int offsetY,
                                      int offsetZ,
                                      bool importHouses, bool importSpawns,
                                      int collisionMode);
    Q_INVOKABLE QVariantMap cleanupMap(bool invalidItems, bool emptyTiles,
                                       bool invalidHouses, bool duplicateUniqueIds,
                                       bool unusedHouses);
    Q_INVOKABLE QVariantMap exportMinimap(const QString &path,
                                          const QString &mode,
                                          int specificFloor);

    Q_INVOKABLE void rebuildAtlas();
    Q_INVOKABLE void centerOnContent();

    Q_INVOKABLE void centerOnTile(int x, int y, int z);

    Q_INVOKABLE void resetZoomAt(qreal px, qreal py);
    Q_INVOKABLE void zoomSteps(int steps) {
        zoomAt(steps, width() / 2.0, height() / 2.0);
    }
    Q_INVOKABLE void clearSelection();

    Q_INVOKABLE QVariantMap contextInfo() const;
    Q_INVOKABLE QVariantList stackAt(int x, int y, int z) const;
    Q_INVOKABLE bool setContextFromSelection();
    Q_INVOKABLE bool setContextAt(int x, int y, int z, int index);
    Q_INVOKABLE bool setContextStackIndex(int index);
    Q_INVOKABLE bool removeStackItemAt(int x, int y, int z, int index);
    Q_INVOKABLE bool moveStackItemAt(int x, int y, int z, int index, int targetIndex);
    Q_INVOKABLE bool rotateContextItem();
    Q_INVOKABLE bool switchContextDoor();
    Q_INVOKABLE QVariantMap searchItems(const QString &type, bool selectionOnly) const;
    Q_INVOKABLE QVariantMap findItemLocations(int itemId, bool clientId) const;
    Q_INVOKABLE QVariantMap analyzeMap() const;
    Q_INVOKABLE bool startItemSearch(const QString &type, bool selectionOnly);
    Q_INVOKABLE bool startItemLocationSearch(int itemId, bool clientId);
    Q_INVOKABLE bool startMapAnalysis();
    Q_INVOKABLE void cancelMapQuery();
    Q_INVOKABLE QVariantList mapOverlayData(bool includeTooltips,
                                       bool includeWaypoints,
                                       bool includeHouses = false,
                                       bool includeLightSources = false) const;
    Q_INVOKABLE QVariantList contextItemPath() const;
    Q_INVOKABLE QVariantList contextContainerItems(const QVariantList &path) const;
    Q_INVOKABLE bool addContextContainerItem(const QVariantList &path, int serverId);
    Q_INVOKABLE bool removeContextContainerItem(const QVariantList &path, int childIndex);
    Q_INVOKABLE bool moveContextContainerItem(const QVariantList &path,
                                              int childIndex, int delta);

    Q_INVOKABLE bool setContextItemCount(int count);

    Q_INVOKABLE bool setContextCreatureSpawntime(int seconds);
    Q_INVOKABLE bool applyContextCreatureProperties(int seconds, int direction);

    Q_INVOKABLE bool setContextSpawnCreatureSpawntime(int seconds);

    Q_INVOKABLE bool setContextSpawnRadius(int radius);
    Q_INVOKABLE bool setContextNpcSpawnRadius(int radius);

    Q_INVOKABLE bool applyContextItemProperties(const QVariantMap &props);

    Q_INVOKABLE bool setContextItemActionId(int actionId);
    Q_INVOKABLE bool setContextItemUniqueId(int uniqueId);
    Q_INVOKABLE bool setContextItemText(const QString &text);

    Q_INVOKABLE bool setContextItemTeleport(int destX, int destY, int destZ);

    Q_INVOKABLE void deleteSelectedTop();

    Q_INVOKABLE void placeItemAt(int x, int y, int serverId);

    void placeItemOnFloor(int x, int y, int z, int serverId);

    void placeItemOnFloor(int x, int y, int z, const OtbmMapItem &item);

    Q_INVOKABLE void copySelection();
    Q_INVOKABLE QVariantList selectionItemIds();
    Q_INVOKABLE QVariantList selectionItemSummary() const;
    Q_INVOKABLE QString selectedPositionsText() const;
    Q_INVOKABLE void rotateSelection(int quarterTurns = 1);
    QVariantList generationMask() const;
    QVariantList generationPaths() const;
    bool generationPreviewActive() const { return !m_generationPatch.isEmpty() && luaPreviewActive(); }
    quint64 generationRevision() const { return m_generationRevision; }
    Q_INVOKABLE void setGenerationMask(const QVariantList &mask,const QVariantList &paths);
    Q_INVOKABLE void generationMaskFromSelection(bool extend=false);
    Q_INVOKABLE QVariantMap generationExample() const;
    Q_INVOKABLE QVariantMap generationContext(bool refineSelection=false);
    Q_INVOKABLE QVariantList generationPrefabs() const;
    Q_INVOKABLE QVariantList generationCursorFootprint() const;
    Q_INVOKABLE QVariantMap setGenerationPreview(const QVariantMap &patch,quint64 revision);
    Q_INVOKABLE QVariantMap applyGenerationPreview();
    Q_INVOKABLE void clearGenerationPreview();
    Q_INVOKABLE void invalidateGeneration();
    void paintGenerationAt(const QPoint &tile,bool erase=false);
    Q_INVOKABLE QVariantMap brushSelectionSnapshot(bool includeGround = false);
    Q_INVOKABLE QVariantMap saveSelectionAsPrefab(const QString &name,
                                                  const QString &palette);
    Q_INVOKABLE QVariantMap startPathBuilder(const QString &straightPrefab,
                                             const QString &cornerPrefab,
                                             const QString &endPrefab,
                                             int spacing);
    Q_INVOKABLE void clearPathPreview();
    Q_INVOKABLE void cancelPathBuilder();
    Q_INVOKABLE bool commitPathPreview();
    Q_INVOKABLE QVariantMap generateTerrainPreview(const QVariantMap &options);
    Q_INVOKABLE QVariantMap createGroundClusterStamp(const QVariantMap &options);
    Q_INVOKABLE QVariantMap saveGroundClusterStampAsPrefab(const QString &name,
                                                           const QString &palette);
    Q_INVOKABLE void cancelGroundClusterStamp();
    Q_INVOKABLE QVariantMap applyTerrainPreview();
    Q_INVOKABLE void clearTerrainPreview();
    Q_INVOKABLE QStringList terrainProfileNames() const;
    Q_INVOKABLE QVariantMap terrainProfile(const QString &name) const;
    Q_INVOKABLE void learnTerrainProfile(const QString &path, const QString &name);
    Q_INVOKABLE QVariantMap generateDungeonPreview(const QVariantMap &options);
    Q_INVOKABLE QVariantMap applyDungeonPreview();
    Q_INVOKABLE void clearDungeonPreview();

    Q_INVOKABLE void cutSelection();

    Q_INVOKABLE void startPasting();
    Q_INVOKABLE void cancelPasting();
    Q_INVOKABLE bool hasClipboard() const { return !m_selectionController.clipboard().empty(); }
    bool pasting() const { return m_selectionController.pasting(); }
    bool automagic() const { return m_brushController.automagic(); }
    void setAutomagic(bool on) {
        if (m_brushController.automagic() == on) return;
        m_brushController.automagic() = on;
        emit automagicChanged();
    }
    bool renderCollectLassoLineVertices(std::vector<float> &out) const;
    int renderLassoOperation() const { return m_selectionController.lassoOperation(); }
    bool optionalBorderMode() const { return m_brushController.optionalBorderBrush(); }
    void setOptionalBorderMode(bool on);

    void moveSelection(int dx, int dy, int dz = 0);
    void transformSelection(int dx, int dy, int dz, int quarterTurns);

    Q_INVOKABLE void borderizeSelection();

    Q_INVOKABLE void randomizeSelection();

    Q_INVOKABLE QVariantMap aiSelectionContext() const;
    Q_INVOKABLE QVariantMap applyAiGroundPlan(const QVariantMap &plan,
                                             const QVariantMap &context);
    Q_INVOKABLE QVariantMap applyLuaPatch(const QVariantMap &patch, int x, int y, int z);
    Q_INVOKABLE QVariantMap luaGeneratorItemInfo(const QVariantMap &profile) const;
    QString previewGeneratedMap(OtbmReader *source, int x, int y, int z, int baseZ, int width, int height, int floors);
    QString applyGeneratedMap(OtbmReader *source, int x, int y, int z, int baseZ, int width, int height, int floors);
    Q_INVOKABLE QVariantMap setLuaPreview(const QVariantMap &patch, int x, int y, int z);
    Q_INVOKABLE QVariantMap applyLuaPreview();
    Q_INVOKABLE void clearLuaPreview();

    struct AiLimits {
        bool selectionOnly = true;
        bool protectContent = true;
        /** Whether the selected area counts on every floor or only on the one where it was made. */
        bool allFloors = true;
    };
    struct AiProposalOptions {
        /** Recalculate borders where the ground changed. */
        bool borders = true;
        /** Start from the previous proposal instead of the map. */
        bool extend = false;
        /** Keep the result as a draft that only the AI sees. */
        bool draft = false;
        /** The same seed gives the same random ground, doodads and scattering. */
        std::optional<quint32> seed;
        /** Added to the coordinates of all operations. */
        QPoint origin;
    };
    struct AiViewOptions {
        bool withProposal = true;
        /** Draw darkness and the light of items, as in a cave or at night. */
        bool light = false;
        /** Draw the visible floors underneath too, shifted as in the game. */
        bool floorsBelow = false;
    };
    /** Result of walking through an area and its stairs, holes and ladders. */
    using AiTiles = std::function<const OtbmTile *(int x, int y, int z)>;
    /** Looks up tiles of the map, or as they would be with the draft or waiting proposal of the AI. */
    AiTiles aiTiles(bool withProposal) const;
    struct AiAccess {
        struct Region {
            int z = 0;
            QRect bounds;
            QPoint tile;
            int tiles = 0;
        };
        struct Link {
            QPoint from, to;
            int fromZ = 0, toZ = 0;
            bool blocked = false;
        };
        bool startBlocked = false;
        /** Tiles reached on each floor. */
        QMap<int, int> reached;
        /** Walkable tiles that cannot be reached, largest group first. */
        QVector<Region> unreached;
        QVector<Link> links;
        /** Parts of the start floor that can be reached only over another floor, such as a closed cave. */
        QVector<Region> detours;
        /** Steps from the start to the requested goal, or -1 when there is no way. */
        int stepsToGoal = -1;
        /** Largest squares of reached floor without any object. */
        QVector<Region> bare;
        /** Reached underground tiles without light. */
        QMap<int, int> dark;
        /** Long straight runs of a border between two grounds, which look drawn with a ruler. */
        QVector<Region> straight;
        /** Long straight runs where walkable land on the ground floor ends at nothing. */
        QVector<Region> cutOff;
        /** Single tiles that stick out of the edge of an upper floor. */
        QVector<Region> spikes;
        /** Strips of walkable ground one tile wide, which the borders of the grounds beside them cover. */
        QVector<Region> narrow;
    };
    /** Collects what looks unfinished along the edges of the grounds of one floor, except beside walls. */
    void checkAiEdges(const AiTiles &tileAt, const QRect &area, int z, AiAccess &access) const;
    /** Bounds, floor and tile count of the area selected for the AI, empty when nothing is selected. */
    QVariantMap aiEditArea() const;
    static bool hasProtectedContent(const OtbmTile &tile);
    /**
     * Stages AI operations on copies of the current tiles. A proposal is shown as a preview and replaces the
     * previous one; a draft stays hidden. The map is not modified. Walls, carpets and tables placed by brush
     * join their neighbours. Returns {tiles, skippedOutside, skippedProtected, skippedBorders, notes} or {error}.
     */
    QJsonObject proposeAiChanges(
        const QJsonArray &operations, const AiLimits &limits, const AiProposalOptions &options);
    bool aiProposalActive() const { return bool(m_aiProposal); }
    bool aiDraftActive() const { return bool(m_aiDraft); }
    bool aiProposalShown() const { return m_aiProposal && m_aiProposal->shown; }
    QVariantMap aiProposalArea() const;
    /** Switches the map between the proposal and the current state without dropping the proposal. */
    void showAiProposal(bool shown);
    /** Writes the proposal as one undo step. Returns an error when the map changed underneath it. */
    QString applyAiProposal();
    void dropAiProposal();
    /** An area seen from floor z at 32 px per tile, or a null image while sprites are loading. */
    QImage renderAiView(const QRect &area, int z, const AiViewOptions &options);
    /**
     * Walks from a tile through the area on all floors, with the proposal in place. With a goal floor from 0 to
     * 15 it also measures the way to the goal.
     */
    AiAccess checkAiAccess(
        const QPoint &start, int z, const QRect &area, const QPoint &goal = {}, int goalZ = -1) const;

    Q_INVOKABLE int removeItemOnSelection(int serverId);

    Q_INVOKABLE int replaceItemsOnSelection(int fromId, int toId);
    Q_INVOKABLE int replaceItemsBatchOnSelection(const QVariantList &rules);

    Q_INVOKABLE int countItemOnSelection(int serverId) const;
    Q_INVOKABLE QVariantList previewMonsterLabels(int centerX, int centerY, int z, int columns, int rows) const;
    Q_INVOKABLE bool isPreviewWalkable(int x, int y, int z) const;
    Q_INVOKABLE int previewStepDurationAt(int x, int y, int z, int speed, bool diagonal = false) const;
    Q_INVOKABLE int previewOutfitWalkPhases(int lookType) const;
    Q_INVOKABLE QVector3D previewStepAt(int x, int y, int z, int dx, int dy) const;
    Q_INVOKABLE QVector3D previewTransitionAt(int x, int y, int z, bool useItem = false) const;
    Q_INVOKABLE QVector3D previewWalkablePositionAt(int x, int y, int preferredZ) const;
    Q_INVOKABLE QString previewBlockReasonAt(int x, int y, int z) const;
    int previewFirstVisibleFloor(int x, int y, int z) const;

    Q_INVOKABLE void borderizeMap();

    Q_INVOKABLE void randomizeMap();
    /** Applies {fromId, toId} rules to the whole map in one pass and one undo step. */
    Q_INVOKABLE int replaceItemsBatchOnMap(const QVariantList &rules);
    Q_INVOKABLE int removeItemsOnMap(int serverId);

    Q_INVOKABLE bool jumpToItemOnMap(int serverId);

    Q_INVOKABLE void centerOnPosition(int x, int y, int z);
    Q_INVOKABLE bool goToPreviousPosition();
    Q_INVOKABLE bool hasPreviousPosition() const { return m_navigationController.previousCenterValid(); }

    Q_INVOKABLE void undo();

    Q_INVOKABLE void redo();

    void refreshUndoRedoTilesLocked();

signals:
    void generationMaskChanged();
    void generationBrushChanged();
    void generationStrokeFinished();
    void generationBrushStopped();
    void generationPrefabRequested(int x,int y,int z,bool erase);
    void generationPreviewChanged();
    void generationInvalidated();
    void hotkeyBindingsChanged();
    void readersChanged();
    void floorChanged();
    void tileSizeChanged();
    void atlasChanged();
    void atlasBuildingChanged();
    void atlasBuildFinished(bool success, const QString &error);
    void selectionChanged();
    void selectionModeChanged();
    void lassoModeChanged();
    void selectionOptionsChanged();
    void torchChanged();
    void showAnimationsChanged();
    void minimapOnChanged();
    void viewFlagsChanged();
    void activeZoneChanged();
    void eraseModeChanged();
    void clipboardChanged();
    void pastingChanged();
    void automagicChanged();
    void optionalBorderModeChanged();
    void hoverChanged();
    void brushChanged();
    void brushUsed(int serverId);
    void showLowerFloorsChanged();
    void showShadeChanged();
    void placeEffectChanged();
    void brushParamsChanged();
    void pathBuilderChanged();
    void terrainGeneratorChanged();
    void luaPreviewChanged();
    void aiProposalChanged();
    void groundClusterStampChanged();
    void terrainLearningChanged();
    void terrainProfileLearned(const QVariantMap &result);
    void dungeonGeneratorChanged();
    void mapLoadFinished(bool success, const QString &path, const QString &error);
    void initialViewReady();
    void queryBusyChanged();
    void queryProgressChanged();
    void itemSearchFinished(const QVariantMap &result);
    void itemLocationSearchFinished(const QVariantMap &result);
    void mapAnalysisFinished(const QVariantMap &result);
    void operationWarning(const QString &message);

    void contentUpdated();
    void contextMenuRequested(qreal x, qreal y);
    void propertiesRequested();

protected:
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseUngrabEvent() override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

    void zoomAt(int steps, qreal px, qreal py);
    void setTileSizeAt(int newSize, qreal px, qreal py);
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;

private slots:
    void onMapLoaded();
    void refreshCreatures();

private:
    friend class ClientLoadService;
    void saveViewPosition();
    bool restoreViewPosition();
    bool m_viewPositionReady = false;

    QVariantMap m_hotkeyBindings;
    bool m_commandHotkeysEnabled = true;
    static constexpr int kSprite = 32;
    // Keep a single atlas compatible with the 16K texture limit while allowing
    // all sprites from post-10.98 clients to fit vertically.
    static constexpr int kChunkTiles = 32;

    using QuadRef = MapQuadRef;

    void buildStaticIndex();
    struct QuerySnapshot;
    std::shared_ptr<const QuerySnapshot> captureQuerySnapshot(bool selectionOnly) const;
    QVariantMap queryItems(const QuerySnapshot *snapshot, const QString &type,
                          int itemId, int resultLimit) const;
    QVariantMap analyzeMap(const QuerySnapshot *snapshot) const;
    void invalidateMapQuery();
    void updateCurrentFloor();
    void rebuildFloorIndex();
    void resetAtlas();
    void buildAtlasImage();
    void ensureItemSprites(int serverId);
    void queueAtlasSprites(const QSet<uint32_t> &spriteIds);
    void startAtlasJob(QSet<uint32_t> spriteIds, bool replaceAtlas);
    int  atlasSlotForSprite(uint32_t spriteId) const;

    // The optional flag tracks chunks that require animation invalidation.
    void appendItemQuads(const OtbmTile *tile, std::vector<QuadRef> &out,
                         bool *animated = nullptr) const;

    void appendTopItemQuads(const OtbmTile *tile, std::vector<QuadRef> &out) const;
    QString prepareLuaPatch(const QVariantMap &patch,int x,int y,int z,
                            std::vector<OtbmTile> &tiles) const;
    std::shared_ptr<const std::vector<QuadRef>> luaPreviewChunkQuads(int z,quint64 key);
    void showPreviewTiles(const std::vector<OtbmTile> &tiles);
    struct AiDraft;
    struct AiProposal;
    /** The draft the AI is working on, otherwise the proposal the user sees, otherwise null. */
    const AiProposal *latestAiProposal() const;
    bool inAiEditArea(int x, int y, int z, bool allFloors) const;
    bool aiMayEdit(int x, int y, int z, const AiLimits &limits) const;
    /**
     * Recalculates borders where the ground of the draft changed, on the tiles around it and where items were
     * cleared, except on tiles with borders by the AI. Returns how many tiles need other borders but may not
     * be edited.
     */
    int stageAiBorders(AiDraft &draft, const AiLimits &limits) const;
    /** Whether a ground, such as rock, is drawn on the tile to the north-west and leaves its own tile bare. */
    bool leavesTileBare(int groundServerId) const;
    /** Applies one operation to the draft. Returns an error the AI can act on, or an empty string. */
    QString stageAiOperation(const AiOperation &operation, AiDraft &draft, const AiLimits &limits) const;
    /**
     * Puts a ramp where walkable ground meets rock with walkable ground on top, as near to the middle of the
     * given tiles as possible, and keeps the way to it and from it clear.
     */
    void stageAiRamp(const AiOperation &operation, AiDraft &draft, const AiLimits &limits) const;
    /** Resolves item IDs and checks that the client has what the operation needs. */
    QString prepareAiOperation(AiOperation &operation) const;
    /** The draft copy of a tile, or null when the limits do not allow a change there. */
    OtbmTile *aiDraftTile(int x, int y, int z, AiDraft &draft, const AiLimits &limits) const;
    const OtbmTile *aiDraftTileAt(const AiDraft &draft, int x, int y, int z) const;
    bool stageAiItem(OtbmTile &tile, int serverId, int count) const;
    /** Fits walls, carpets and tables to their neighbours where the AI placed or removed them. */
    void joinAiPieces(AiDraft &draft, const AiLimits &limits) const;
    void stageAiDoors(AiDraft &draft) const;
    /** Stairs, holes and ladders of the draft that lead to a missing or blocked tile. */
    /** Takes away border pieces, such as boulders at a cliff, that block stairs, arrivals or paths kept clear. */
    void clearAiLandings(AiDraft &draft, const AiLimits &limits) const;
    void noteAiFloorLinks(AiDraft &draft) const;
    /** Whether a creature can stand on the tile, counting doors that open. */
    bool isAiWalkable(const OtbmTile *tile) const;
    std::vector<uint32_t> aiLight(const QRect &area, int z, int lowestFloor, uint32_t ambient,
        const std::function<const OtbmTile *(int, int, int)> &tileAt) const;

    void collectFloorChunkQuads(int z, quint64 chunkKey, std::vector<QuadRef> &out,
                                bool *animated = nullptr);

    void startWorker();
    void stopWorker();
    void requestChunkQuads(int z, quint64 chunkKey);

    void storeChunkQuads(int z, quint64 chunkKey, std::vector<QuadRef> &&q,
                         bool animated = false);
    void invalidateChunkQuads(int z, quint64 chunkKey);

    friend class IngamePreviewScene;
    struct SelectionHit { QPoint tile; int entity = -1; bool hit = false; };
    SelectionHit pickSelection(const QPointF &position) const;
    void refreshSelectionTint();
    void notifySelectionChanged(const QRect &box = {}) {
        m_selectionController.selectedBox = box;
        m_selectionController.selectedBoxFloor = m_navigationController.floor();
        if (m_selectionController.wholeStack()) m_selectionController.entities.clear();
        else {
            auto &entities = m_selectionController.entities;
            for (auto it = entities.begin(); it != entities.end(); ) {
                if (!m_selectionController.selected().contains(it.key())) it = entities.erase(it);
                else ++it;
            }
        }
        clearTerrainPreview();
        clearDungeonPreview();
        refreshSelectionTint();
        markAppearanceChanged();
        emit selectionChanged();
    }

    /** Bumps the content version for a change that cannot move, add or remove a light. */
    void markAppearanceChanged()
    {
        ++m_dataVersion;
        ++m_appearanceVersion;
    }

    /** Drops the spawn index if undo or redo changed a spawn center; keeps it otherwise. */
    void refreshSpawnIndexAfterHistory();
    void invalidateSpawnIndex() {
        m_spawnIndex.invalidate();
        ++m_metadataOverlayVersion;
    }
    void clearChunkQuadCache();

    static quint64 chunkKey(int cx, int cy) {
        return (static_cast<quint64>(static_cast<uint32_t>(cx)) << 32)
             | static_cast<uint32_t>(cy);
    }
    static quint64 posKey(int x, int y) {
        return (static_cast<quint64>(static_cast<uint32_t>(x)) << 32)
             | static_cast<uint32_t>(y);
    }

    static quint64 selKey(int x, int y, int z) {
        return (static_cast<quint64>(static_cast<uint32_t>(z)) << 48)
             | (static_cast<quint64>(static_cast<uint32_t>(y)) << 24)
             | static_cast<uint32_t>(x);
    }
    static int selX(quint64 k) { return static_cast<int>(k & 0xffffffu); }
    static int selY(quint64 k) { return static_cast<int>((k >> 24) & 0xffffffu); }
    static int selZ(quint64 k) { return static_cast<int>((k >> 48) & 0xffffu); }

    QPoint tileAtScreen(const QPointF &p) const;
    void queuePointerMove(const QPointF &position, bool hoverOnly);
    void processPointerMove(const QPointF &position, bool hoverOnly);
    const OtbmTile *currentFloorTileAt(int x, int y) const;
    bool dungeonTileProtected(int x, int y, int z) const;
    struct ItemSubtypeRules {
        bool editable = false;
        bool charges = false;
        bool fluid = false;
        int minimum = 0;
        int maximum = 255;
        int value = 0;
    };
    ItemSubtypeRules itemSubtypeRules(const OtbmMapItem &item) const;
    bool setItemSubtypeAt(int x, int y, int z, int index, int value);
    QVariantMap itemContextInfo(const OtbmMapItem &item, int index,
                                int x, int y, int z) const;
    void applyRubberBand();
    void appendLassoPoint(const QPoint &point);
    void applyLassoSelection();
    void cancelLasso();
    void updateHoverText();
    void applyBrushServerId(int serverId, bool asBrush);
    bool activateTypedBrush(const QString &kind, const QString &name, int serverId);
    void paintAt(int x, int y);
    bool isHouseDoorItem(uint16_t serverId) const;
    QSet<int> collectHouseDoorIds(uint32_t houseId,
                                 const OtbmMapItem *excluded = nullptr) const;

    void paintFootprint(int x, int y);

    void paintGroundBrushAt(int cx, int cy);
    void paintOptionalBorderAt(int cx, int cy);
    bool m_pathPreserveGround = true;

    void recomputeBordersAt(int x, int y, bool force = false);
    /**
     * Border items from bottom to top for a ground brush and its eight neighbours, row by row. Pieces that are
     * grounds themselves, such as shores, come first, because they would hide the other borders.
     */
    QVector<int> borderItemsFor(
        const QString &center, const QStringList &neighbours, bool tileHasOptional) const;

    void paintWallBrushAt(int cx, int cy);

    void recomputeWallAt(int x, int y, const QString &name);

    bool tileHasWallBrush(int x, int y, const QString &name) const;

    void paintDoodadBrushAt(int cx, int cy);
    void paintCarpetBrushAt(int cx, int cy);
    void paintTableBrushAt(int cx, int cy);
    void paintDoorBrushAt(int cx, int cy);
    bool tileHasCarpetBrush(int x, int y, const QString &name) const;
    bool tileHasTableBrush(int x, int y, const QString &name) const;
    void recomputeCarpetAt(int x, int y, const QString &name);
    void recomputeTableAt(int x, int y, const QString &name);

    void paintZoneAt(int cx, int cy);

    void eraseAt(int cx, int cy);

    int groundServerIdAt(const OtbmTile *tile) const;

    QString groundBrushNameAt(int x, int y) const;

    void onTileEdited(int x, int y, int z);

    void beginEditBatch() { m_editController.beginBatch(); }
    void endEditBatch();

    void flushEditedChunksLocked();
    void refreshAfterEdit(uint16_t serverId);

    int itemCategory(uint16_t serverId) const;
    struct StackPosition {
        int index = 0;
        bool replace = false;
    };
    /** Where a new item goes in a tile's stack: ground is replaced, borders are ordered, the rest is on top. */
    StackPosition stackPositionFor(const OtbmTile *tile, uint16_t serverId) const;
    int rotatedPathItemId(int serverId, int quarterTurns) const;
    QVector<BrushStore::DoodadTile> rotatedDoodadTiles(
        QVector<BrushStore::DoodadTile> tiles, int quarterTurns) const;
    QVector<BrushStore::DoodadTile> pathPlacementTiles(
        const MapPathBuilder::Placement &placement) const;
    void refreshPathPreview();
    void refreshGroundClusterStampPreview();
    void commitGroundClusterStampAt(int x, int y);

    OtbmReader *m_otbm = nullptr;
    OtbReader *m_otb = nullptr;
    DatReader *m_dat = nullptr;
    SprReader *m_spr = nullptr;

    MapChunkStore m_chunkStore;
    MapEditController m_editController;
    MapBrushController m_brushController;
    MapSelectionController m_selectionController;
    MapNavigationController m_navigationController;
    WheelSteps m_wheelSteps;
    MapItemController m_itemController;
    MapPathBuilder m_pathBuilder;
    struct TerrainPreviewTile {
        int x = 0;
        int y = 0;
        MapTerrainGenerator::Terrain terrain = MapTerrainGenerator::Terrain::Land;
        QString brush;
        int serverId = 0;
    };
    struct TerrainPreviewSprite {
        int x = 0;
        int y = 0;
        int serverId = 0;
    };
    QVector<TerrainPreviewTile> m_terrainPreview;
    QVariantMap generationTile(int x,int y,int z,const QVariantMap &info) const;
    QVariantMap generationMaterials() const;
    QSet<quint64> m_generationMask,m_generationPaths;
    int m_generationPaintMode=0;
    bool m_generationInputBlocked=false;
    int m_generationBrushWidth=7,m_generationBrushRoughness=35;
    quint32 m_generationBrushSeed=1;
    bool m_generationConnectRooms=true;
    bool m_generationDrawing=false,m_generationErasing=false;
    QPoint m_generationLast;
    quint64 m_generationRevision=0,m_generationPreviewRevision=0;
    QVariantMap m_generationPatch,m_generationRefinementBase;
    QHash<quint64,OtbmTile> m_luaPreviewTiles;
    QHash<int,QHash<quint64,QVector<quint64>>> m_luaPreviewChunks;
    QSet<QPair<int,quint64>> m_luaPreviewAnimated;
    QSet<quint16> m_luaPreviewAnimationItems;
    int m_luaPreviewAnimationFrame=-1;
    QVariantMap m_luaPreviewPatch;
    int m_luaPreviewX=0,m_luaPreviewY=0,m_luaPreviewZ=7;
    /** What the AI did by hand, so that later steps leave it alone. */
    struct AiMarks {
        QSet<quint64> cleared;
        QSet<quint64> borders;
        /** Ground that neither gets borders nor causes them next to it. */
        QSet<quint64> plain;
        QSet<quint64> pieces;
        QSet<quint64> keepClear;
        /** Type of the door on a tile and whether it is open. */
        QHash<quint64, QPair<QString, bool>> doors;
    };
    struct AiDraft {
        QHash<quint64, OtbmTile> tiles;
        AiMarks marks;
        QSet<quint64> outside;
        QSet<quint64> protectedTiles;
        QStringList notes;
        QStringList onImpassableGround;
        QRandomGenerator random;
        /** Shared by all operations of a call, so that undergrowth gathers where the trees are. */
        quint32 groveSeed = 0;
        bool full = false;
    };
    struct AiProposal {
        // Parallel lists: each proposed tile and the tile it was made from.
        std::vector<OtbmTile> tiles;
        std::vector<OtbmTile> original;
        QRect area;
        QSet<int> floors;
        bool shown = false;
        AiMarks marks;
    };
    std::unique_ptr<AiProposal> m_aiProposal;
    /** Only the AI sees it, until it becomes the proposal. */
    std::unique_ptr<AiProposal> m_aiDraft;
    bool m_aiProposalUpdating = false;
    QVector<TerrainPreviewSprite> m_terrainPreviewSprites;
    struct TerrainDecorationPreview {
        int x = 0;
        int y = 0;
        QString brush;
        int variant = 0;
    };
    QVector<TerrainDecorationPreview> m_terrainDecorationPreview;
    QSet<quint64> m_terrainPreviewSelection;
    int m_terrainPreviewFloor = -1;
    bool m_terrainCavePreview = false;
    struct GroundClusterStampTile {
        int dx = 0;
        int dy = 0;
        QString brush;
        int serverId = 0;
    };
    struct GroundClusterStampDecoration {
        int dx = 0;
        int dy = 0;
        QString brush;
        int variant = 0;
    };
    QVector<GroundClusterStampTile> m_groundClusterStampTiles;
    QVector<GroundClusterStampDecoration> m_groundClusterStampDecorations;
    QVector<TerrainPreviewSprite> m_groundClusterStampPreviewSprites;
    QVariantMap m_groundClusterStampOptions;
    uint m_groundClusterStampSeed = 1;
    bool m_groundClusterStampActive = false;
    bool m_terrainLearningBusy = false;
    std::atomic_bool m_terrainLearningCancel{false};
    QFuture<void> m_terrainLearningFuture;
    struct DungeonPreviewTile {
        int x = 0;
        int y = 0;
        MapDungeonGenerator::TileKind kind = MapDungeonGenerator::TileKind::Room;
        QString brush;
    };
    QVector<DungeonPreviewTile> m_dungeonPreview;
    struct DungeonWallPreviewTile { int x = 0; int y = 0; QString brush; };
    QVector<DungeonWallPreviewTile> m_dungeonWallPreview;
    struct DungeonDecorationPreview {
        int x = 0;
        int y = 0;
        QString brush;
        int variant = 0;
    };
    QVector<DungeonDecorationPreview> m_dungeonDecorationPreview;
    QSet<quint64> m_dungeonPreviewSelection;
    int m_dungeonPreviewFloor = -1;
    bool m_dungeonProtectExisting = true;

    mutable std::recursive_mutex m_dataMutex;
    mutable std::atomic_bool m_queryCancel{false};
    mutable std::atomic_int m_queryProgress{0};
    quint64 m_queryGeneration = 0; // GUI thread: rejects results for previous readers.
    bool m_queryBusy = false;
    QFuture<void> m_queryFuture;
    static constexpr int kPlaceEffectId = 3;
    struct ActiveEffect { int x, y, z; qint64 startMs; };
    std::vector<ActiveEffect> m_activeEffects;
    bool m_placeEffect = true;
    QElapsedTimer m_effectClock;

    qreal m_prevOriginX = 1e18, m_prevOriginY = 1e18;
    int m_prevFloor = -1, m_prevTileSize = -1, m_prevW = -1, m_prevH = -1;

    int m_minTileX = 0, m_minTileY = 0, m_maxTileX = 0, m_maxTileY = 0;
    bool m_floorDirty = true;

    bool m_dragDraw = false;
    bool m_spacePanHeld = false;
    int m_dragStartX = 0, m_dragStartY = 0;
    bool brushCanDrag() const;
    void drawDragRect(int x0, int y0, int x1, int y1);

    bool m_dragFillActive = false;
    QSet<quint64> m_optionalBorderTiles;
    QHash<quint64, bool> m_optionalBorderOverrides;

    void cleanManagedBordersAt(int x, int y);

    using ClipTile = MapClipboardTile;

    void commitPasteAt(int px, int py);
    CreatureStore *m_creatureStore = nullptr;
    bool m_torchOn = false;
    bool m_showAnimations = false;
    bool m_minimapOn = false;

    bool m_showGrid = false;
    bool m_showWallOutlines = true;
    bool m_showPathing = false;
    bool m_showCreatures = true;
    bool m_showSpawns = true;
    bool m_showHouses = true;
    bool m_modernZones = false;
    double m_tilesOpacity = 1.0, m_itemsOpacity = 1.0;
    double m_houseOpacity = 0.25;
    void setLayerOpacity(double &layer, double value) {
        if (!std::isfinite(value)) return;
        value = qBound(0.0, value, 1.0);
        if (layer == value) return;
        layer = value;
        ++m_dataVersion;
        emit viewFlagsChanged(); emit contentUpdated(); update();
    }
    int m_visibleZoneMask = 29;
    QColor m_selectionColor {"#4a9ec7"};
    double m_selectionOpacity = 0.25;
    QVariantList m_zoneColors {"#399ee8", "#48b883", "#dfa65a", "#d46b79", "#9173be"};
    QVariantList m_zoneOpacities {0.25, 0.25, 0.25, 0.25};
    int m_numberedZoneId = 1;
    bool m_showNumberedZones = true;
    bool m_showZones = true;
    bool m_showZonesAlways = true;

    void setBakedViewFlag(bool &flag, bool on) {
        if (flag == on) return;
        flag = on;
        clearChunkQuadCache();
        ++m_metadataOverlayVersion;
        ++m_dataVersion;
        emit viewFlagsChanged();
        emit contentUpdated(); update();
    }

    int m_animFrame = 0;
    QHash<uint16_t, int> m_animationPhases;

    int itemFrame(const ClientItem *ci) const {
        const int f = std::max(1, static_cast<int>(ci->frames));
        if (!m_showAnimations || f <= 1) return 0;
        return ci->animationFrameAt(static_cast<quint64>(m_animFrame) * 16);
    }

    int m_lightAmbient = 40;
    int m_lightAmbientColor = 215;

    void placeHouseAt(int x, int y);
    void ensureCreatureSprites(const CreatureStore::CreatureType &creature);
    void placeSpawnAt(int x, int y);
    /** Removes everything a whole-stack copy stores; call it with m_dataMutex held inside an undo group. */
    bool clearWholeStackAt(int x, int y, int z);
    /** Removes the monster area and the NPC area centred on the tile. */
    bool clearSpawnAreasAt(int x, int y, int z);
    /** Call before placing items: a house door takes its door ID from the house of its tile. */
    void assignHouseAt(int x, int y, int z, uint32_t houseId);
    /** Adds the flags to those the tile already has; call after placing items, which create the tile. */
    void addTileFlagsAt(int x, int y, int z, uint32_t flags);
    /** Returns whether the tile had a house or flags to clear. */
    bool clearHouseAndFlagsAt(int x, int y, int z);
    void placeCreatureBrushAt(int x, int y);
    bool tileInAnySpawn(int x, int y) const;

    mutable MapSpawnIndexService m_spawnIndex;

    mutable QHash<quint64, QString> m_groundNameCache;
    mutable bool m_groundNameCacheOn = false;
    int m_hoverX = -1, m_hoverY = -1;
    QPointF m_pendingPointerPosition;
    bool m_pointerMovePending = false;
    bool m_pendingPointerHoverOnly = false;
    QString m_hoverText;
    // Throttles hoverChanged emissions used by the status bar.
    QTimer *m_hoverEmitTimer = nullptr;

    MapMinimapService m_minimapService;
    void minimapUpdateTile(int x, int y, int z);

    MapAtlasService m_atlasService;
    QString m_clientAtlasIdentity;
    QVector<uint16_t> m_loadedMapServerIds;
    bool m_loadedMapServerIdsReady = false;
    std::atomic<quint64> m_atlasBuildGeneration{0};
    std::shared_ptr<int> m_lifetimeToken = std::make_shared<int>(0);
    QSet<uint32_t> m_pendingAtlasSpriteIds;
    std::set<std::pair<int, quint64>> m_atlasDirtyChunks;
    bool m_atlasBuilding = false;
    bool m_refreshCreaturesAfterAtlas = false;
    int m_dataVersion = 0;
    int m_appearanceVersion = 0;
    quint32 m_metadataOverlayVersion = 0;
    mutable quint64 m_zoneLabelCacheVersion = ~quint64(0);
    mutable QHash<quint64, int> m_zoneLabelRegions;
    mutable QVector<QVariantMap> m_zoneLabelAnchors;
    quint32 m_pathBuilderVersion = 0;

    bool m_showLowerFloors = true;
    bool m_showShade = true;
    std::atomic<quint64> m_mapLoadGeneration{0};
    std::shared_ptr<std::atomic_bool> m_mapLoadCancel;
    std::atomic<quint64> m_initialViewToken{0};
    quint64 m_initialViewSequence = 0;
    bool m_asyncFloorIndexReady = false;
};

#endif
