
#include "mapview.h"
#include "otbmtextcodec.h"
#include "mapview_p.h"

#include <QPainter>
#include <QMouseEvent>
#include <QHoverEvent>
#include <QWheelEvent>
#include <QCursor>
#include <QKeyEvent>
#include <QElapsedTimer>
#include <QTimer>
#include <QGuiApplication>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <vector>

QString MapView::typedBrushName(const QString &kind, int serverId) const
{
    const BrushStore *store = m_brushController.store();
    if (!store || serverId <= 0) return {};
    if (kind == QLatin1String("ground")) return store->groundBrushForItem(serverId);
    if (kind == QLatin1String("wall")) return store->wallBrushForServerId(serverId);
    if (kind == QLatin1String("carpet")) return store->carpetBrushForServerId(serverId);
    if (kind == QLatin1String("table")) return store->tableBrushForServerId(serverId);
    if (kind == QLatin1String("doodad")) return store->doodadBrushForItem(serverId);
    if (kind == QLatin1String("door") && store->isDoorItem(serverId))
        return QString::number(serverId);
    return {};
}

bool MapView::useTypedBrush(const QString &kind, int serverId)
{
    return activateTypedBrush(kind, typedBrushName(kind, serverId), serverId);
}

QString MapView::activeMaterialBrush() const
{
    if (!m_brushController.groundBrush().isEmpty()) return m_brushController.groundBrush();
    if (!m_brushController.wallBrush().isEmpty()) return m_brushController.wallBrush();
    if (!m_brushController.doodadBrush().isEmpty()) return m_brushController.doodadBrush();
    if (!m_brushController.carpetBrush().isEmpty()) return m_brushController.carpetBrush();
    return m_brushController.tableBrush();
}

bool MapView::useNamedPaletteBrush(const QString &kind, const QString &name, int serverId)
{
    const auto *store = m_brushController.store();
    if (!store || serverId <= 0 || name.isEmpty()) return false;
    const bool known = (kind == QLatin1String("ground") && store->isGroundBrush(name))
        || (kind == QLatin1String("wall") && store->isWallBrush(name))
        || (kind == QLatin1String("doodad") && store->isDoodadBrush(name))
        || (kind == QLatin1String("carpet") && store->isCarpetBrush(name))
        || (kind == QLatin1String("table") && store->isTableBrush(name));
    return known && activateTypedBrush(kind, name, serverId);
}

bool MapView::activateTypedBrush(const QString &kind, const QString &name, int serverId)
{
    if (name.isEmpty()) return false;
    setHouseBrush(0);
    setEraseMode(false);
    setLassoMode(false);
    if (kind == QLatin1String("doodad")) {
        useDoodadBrush(name);
        return true;
    }
    // Start from RAW so an ID shared by several brush families cannot activate
    // a different family through the generic brush priority order.
    applyBrushServerId(serverId, false);
    if (kind == QLatin1String("ground")) m_brushController.groundBrush() = name;
    else if (kind == QLatin1String("wall")) m_brushController.wallBrush() = name;
    else if (kind == QLatin1String("carpet")) m_brushController.carpetBrush() = name;
    else if (kind == QLatin1String("table")) m_brushController.tableBrush() = name;
    else if (kind == QLatin1String("door")) m_brushController.doorBrushId() = serverId;
    emit brushChanged();
    emit contentUpdated();
    update();
    return true;
}

MapView::ItemSubtypeRules MapView::itemSubtypeRules(const OtbmMapItem &item) const
{
    const int clientId = m_otb ? m_otb->clientIdForServerId(item.server_id) : 0;
    const ClientItem *client = (m_dat && clientId > 0)
        ? m_dat->itemByClientId(static_cast<uint16_t>(clientId)) : nullptr;
    const int group = m_otb ? m_otb->groupForServerId(item.server_id) : 0;
    const bool stackable = client && client->has(ClientProperty::Stackable);
    const bool holdsFluid = group == static_cast<int>(OtbItemGroup::Fluid)
        || group == static_cast<int>(OtbItemGroup::Splash)
        || (client && (client->has(ClientProperty::FluidContainer)
                       || client->has(ClientProperty::Fluid)));

    ItemSubtypeRules rules;
    rules.charges = item.subtype_attribute == static_cast<uint8_t>(OtbmAttribute::Charges)
        || (!stackable && !holdsFluid && m_otb
            && m_otb->isChargeableForServerId(item.server_id));
    rules.fluid = holdsFluid && !rules.charges;
    rules.editable = stackable || holdsFluid || rules.charges || item.has_subtype_attribute;
    rules.value = rules.charges && !item.has_subtype_attribute
        ? m_otb->defaultChargesForServerId(item.server_id) : item.count;
    rules.minimum = stackable || (rules.charges && rules.value > 0) ? 1 : 0;
    rules.maximum = rules.charges ? 65535 : (stackable ? 100 : 255);
    return rules;
}

QVariantMap MapView::itemContextInfo(const OtbmMapItem &item, int index,
                                     int x, int y, int z) const
{
    QVariantMap m;
    m.insert(QStringLiteral("x"), x);
    m.insert(QStringLiteral("y"), y);
    m.insert(QStringLiteral("z"), z);
    m.insert(QStringLiteral("index"), index);
    m.insert(QStringLiteral("hasItem"), true);
    m.insert(QStringLiteral("serverId"), item.server_id);

    const int cid = m_otb ? m_otb->clientIdForServerId(item.server_id) : 0;
    const ClientItem *ci = (m_dat && cid > 0)
                               ? m_dat->itemByClientId(static_cast<uint16_t>(cid)) : nullptr;
    m.insert(QStringLiteral("clientId"), cid);
    m.insert(QStringLiteral("name"),
             m_otb ? m_otb->nameForServerId(item.server_id) : QString());
    m.insert(QStringLiteral("groupName"),
             m_otb ? m_otb->groupNameForServerId(item.server_id) : QString());
    m.insert(QStringLiteral("ground"), item.is_ground);
    m.insert(QStringLiteral("stackable"), ci && ci->has(ClientProperty::Stackable));
    m.insert(QStringLiteral("count"), item.count);
    const ItemSubtypeRules subtype = itemSubtypeRules(item);
    m.insert(QStringLiteral("fluid"), subtype.fluid);
    m.insert(QStringLiteral("subtypeEditable"), subtype.editable);
    m.insert(QStringLiteral("subtypeMinimum"), subtype.minimum);
    m.insert(QStringLiteral("subtypeMaximum"), subtype.maximum);
    m.insert(QStringLiteral("subtypeValue"), subtype.value);
    m.insert(QStringLiteral("subtypeLabel"),
             subtype.charges ? QStringLiteral("Charges")
                             : (subtype.fluid ? QStringLiteral("Fluid")
                                              : QStringLiteral("Count")));
    m.insert(QStringLiteral("actionId"), item.actionId());
    m.insert(QStringLiteral("uniqueId"), item.uniqueId());
    m.insert(QStringLiteral("depotId"), item.depotId());
    m.insert(QStringLiteral("childCount"),
             item.children() ? static_cast<int>(item.children()->size()) : 0);

    const QString text = item.extra ? item.extra->text : QString();
    m.insert(QStringLiteral("text"), text);
    m.insert(QStringLiteral("description"),
             item.extra ? item.extra->description : QString());
    m.insert(QStringLiteral("doorId"), item.extra ? item.extra->door_id : 0);
    m.insert(QStringLiteral("tier"), item.extra ? item.extra->tier : 0);
    m.insert(QStringLiteral("writable"), (ci && ci->has(ClientProperty::Writable)) || !text.isEmpty());

    const bool isTele = m_otb && m_otb->isTeleportItem(item.server_id);
    const bool hasTele = item.extra && item.extra->has_teleport;
    m.insert(QStringLiteral("teleport"), isTele || hasTele);
    m.insert(QStringLiteral("hasTeleportDest"), hasTele);
    m.insert(QStringLiteral("teleportX"), hasTele ? item.extra->tele_x : 0);
    m.insert(QStringLiteral("teleportY"), hasTele ? item.extra->tele_y : 0);
    m.insert(QStringLiteral("teleportZ"), hasTele ? item.extra->tele_z : 0);
    QVariantList customAttributes;
    if (item.extra && item.extra->has_attribute_map) {
        for (const auto &attribute : item.extra->attribute_map) {
            const bool managedInteger =
                attribute.type == 2
                && (attribute.key == QByteArrayLiteral("aid")
                    || attribute.key == QByteArrayLiteral("uid")
                    || attribute.key == QByteArrayLiteral("tier"));
            const bool managedString =
                attribute.type == 1
                && (attribute.key == QByteArrayLiteral("text")
                    || attribute.key == QByteArrayLiteral("desc"));
            if (managedInteger || managedString) continue;

            QVariantMap value;
            value.insert(QStringLiteral("key"),
                         decodeMapText(attribute.key));
            value.insert(QStringLiteral("typeId"), attribute.type);
            value.insert(QStringLiteral("keyRawBase64"), QString::fromLatin1(attribute.key.toBase64()));
            value.insert(QStringLiteral("rawBase64"),
                         QString::fromLatin1(attribute.value_raw.toBase64()));
            QString type = QStringLiteral("Unknown");
            QString text;
            if (attribute.type == 1 && attribute.value_raw.size() >= 4) {
                const auto *bytes = reinterpret_cast<const uchar *>(
                    attribute.value_raw.constData());
                const quint32 length = static_cast<quint32>(bytes[0])
                    | (static_cast<quint32>(bytes[1]) << 8)
                    | (static_cast<quint32>(bytes[2]) << 16)
                    | (static_cast<quint32>(bytes[3]) << 24);
                if (length == static_cast<quint32>(
                                  attribute.value_raw.size() - 4)) {
                    type = QStringLiteral("String");
                    text = decodeMapText(QByteArrayView(attribute.value_raw).sliced(4));
                }
            } else if ((attribute.type == 2 || attribute.type == 3)
                       && attribute.value_raw.size() == 4) {
                if (attribute.type == 2) {
                    qint32 number = 0;
                    std::memcpy(&number, attribute.value_raw.constData(), 4);
                    type = QStringLiteral("Number");
                    text = QString::number(number);
                } else {
                    float number = 0;
                    std::memcpy(&number, attribute.value_raw.constData(), 4);
                    type = QStringLiteral("Float");
                    text = QString::number(number, 'g', 9);
                }
            } else if (attribute.type == 4
                       && attribute.value_raw.size() == 1) {
                type = QStringLiteral("Boolean");
                text = attribute.value_raw[0] != 0
                           ? QStringLiteral("true") : QStringLiteral("false");
            } else if (attribute.type == 5
                       && attribute.value_raw.size() == 8) {
                double number = 0;
                std::memcpy(&number, attribute.value_raw.constData(), 8);
                type = QStringLiteral("Double");
                text = QString::number(number, 'g', 17);
            }
            value.insert(QStringLiteral("type"), type);
            value.insert(QStringLiteral("value"), text);
            customAttributes.append(value);
        }
    }
    m.insert(QStringLiteral("customAttributes"), customAttributes);
    m.insert(QStringLiteral("customAttributesSupported"),
             (item.extra && item.extra->has_attribute_map)
             || (m_otbm
                 && m_otbm->header().value(QStringLiteral("otbmVersion")).toInt()
                        >= static_cast<int>(OtbmVersion::V4)));
    const int rotateTo = m_otb ? m_otb->rotateToForServerId(item.server_id) : 0;
    m.insert(QStringLiteral("canRotate"),
             rotateTo > 0 && m_otb && m_otb->rowForServerId(rotateTo) >= 0);
    const bool door =
        m_brushController.store() && m_brushController.store()->canSwitchDoor(item.server_id);
    m.insert(QStringLiteral("door"), door);
    m.insert(QStringLiteral("doorOpen"),
             door && m_brushController.store()->isDoorOpen(item.server_id));

    if (m_otb) {
        const QVariantMap details = m_otb->detailsAt(m_otb->rowForServerId(item.server_id));
        m.insert(QStringLiteral("spriteIds"), details.value(QStringLiteral("spriteIds")));
        m.insert(QStringLiteral("itemWidth"), details.value(QStringLiteral("itemWidth"), 1));
        m.insert(QStringLiteral("itemHeight"), details.value(QStringLiteral("itemHeight"), 1));
        m.insert(QStringLiteral("layers"), details.value(QStringLiteral("layers"), 1));
    }
    return m;
}

QVariantMap MapView::contextInfo() const
{
    const OtbmTile *tile = currentFloorTileAt(m_itemController.contextX(), m_itemController.contextY());
    QVariantMap m;
    const bool has = tile && !tile->items.empty();
    if (has) {
        const int index = (m_itemController.contextItemIndex() >= 0
                           && m_itemController.contextItemIndex() < static_cast<int>(tile->items.size()))
                              ? m_itemController.contextItemIndex()
                              : static_cast<int>(tile->items.size()) - 1;
        m = itemContextInfo(tile->items[static_cast<size_t>(index)], index,
                            m_itemController.contextX(), m_itemController.contextY(),
                            m_navigationController.floor());
    } else {
        m.insert(QStringLiteral("x"), m_itemController.contextX());
        m.insert(QStringLiteral("y"), m_itemController.contextY());
        m.insert(QStringLiteral("z"), m_navigationController.floor());
        m.insert(QStringLiteral("hasItem"), false);
        m.insert(QStringLiteral("serverId"), 0);
        m.insert(QStringLiteral("clientId"), 0);
        m.insert(QStringLiteral("name"), QString());
        m.insert(QStringLiteral("groupName"), QString());
        m.insert(QStringLiteral("stackable"), false);
        m.insert(QStringLiteral("count"), 0);
        m.insert(QStringLiteral("subtypeEditable"), false);
        m.insert(QStringLiteral("subtypeMinimum"), 0);
        m.insert(QStringLiteral("subtypeMaximum"), 100);
        m.insert(QStringLiteral("subtypeLabel"), QStringLiteral("Count"));
        m.insert(QStringLiteral("actionId"), 0);
        m.insert(QStringLiteral("uniqueId"), 0);
        m.insert(QStringLiteral("text"), QString());
        m.insert(QStringLiteral("writable"), false);
        m.insert(QStringLiteral("teleport"), false);
        m.insert(QStringLiteral("hasTeleportDest"), false);
        m.insert(QStringLiteral("teleportX"), 0);
        m.insert(QStringLiteral("teleportY"), 0);
        m.insert(QStringLiteral("teleportZ"), 0);
        m.insert(QStringLiteral("customAttributes"), QVariantList());
        m.insert(QStringLiteral("customAttributesSupported"), false);
        m.insert(QStringLiteral("canRotate"), false);
        m.insert(QStringLiteral("door"), false);
        m.insert(QStringLiteral("doorOpen"), false);
    }

    QVariantMap brushes;
    QVariantList collections;
    const bool singleTile = tile && m_selectionController.selected().size() == 1;
    // Like RME, selecting a whole tile still exposes the top selected item's brush.
    const bool singleItem = singleTile && has && m_itemController.contextTargetsItem();
    if (singleTile) {
        const auto candidate = [this](const QString &kind, int id) {
            const QString name = typedBrushName(kind, id);
            if (name.isEmpty()) return QVariantMap();
            return QVariantMap{{QStringLiteral("kind"), kind},
                               {QStringLiteral("name"), name},
                               {QStringLiteral("serverId"), id}};
        };
        bool groundFound = false;
        QVariantMap borderGround;
        for (const OtbmMapItem &item : tile->items) {
            const bool ground = item.is_ground
                || (m_otb && m_otb->isClientGroundForServerId(item.server_id));
            if (ground) {
                if (!groundFound) {
                    groundFound = true;
                    const auto value = candidate(QStringLiteral("ground"), item.server_id);
                    if (!value.isEmpty()) brushes.insert(QStringLiteral("ground"), value);
                }
                continue;
            }
            if (m_brushController.store()
                && m_brushController.store()->isManagedBorderItem(item.server_id)) {
                const auto value = candidate(QStringLiteral("ground"), item.server_id);
                if (!value.isEmpty()) borderGround = value;
            }
            for (const QString &kind : {QStringLiteral("wall"), QStringLiteral("table"),
                                        QStringLiteral("carpet"), QStringLiteral("doodad")}) {
                const auto value = candidate(kind, item.server_id);
                if (value.isEmpty()) continue;
                collections.append(value);
                if (kind != QLatin1String("doodad") && !brushes.contains(kind))
                    brushes.insert(kind, value);
            }
        }
        if (!brushes.contains(QStringLiteral("ground")) && !borderGround.isEmpty())
            brushes.insert(QStringLiteral("ground"), borderGround);
        if (singleItem) {
            const int id = m.value(QStringLiteral("serverId")).toInt();
            // Picking an ice edge over another ground should select ice. A
            // shared border with no unique owner keeps the underlying ground.
            if (m_brushController.store() && m_brushController.store()->isManagedBorderItem(id)) {
                const auto value = candidate(QStringLiteral("ground"), id);
                if (!value.isEmpty()) brushes.insert(QStringLiteral("ground"), value);
            }
            for (const QString &kind : {QStringLiteral("doodad"), QStringLiteral("door")}) {
                const auto value = candidate(kind, id);
                if (!value.isEmpty()) brushes.insert(kind, value);
            }
        }
        if (singleItem) collections.append(QVariantMap{{QStringLiteral("kind"), QStringLiteral("raw")},
                                                {QStringLiteral("serverId"), m.value(QStringLiteral("serverId"))}});
        if (brushes.contains(QStringLiteral("ground")))
            collections.append(brushes.value(QStringLiteral("ground")));
    }
    m.insert(QStringLiteral("brushes"), brushes);
    m.insert(QStringLiteral("collectionBrushes"), collections);
    m.insert(QStringLiteral("singleTile"), singleTile);
    m.insert(QStringLiteral("hasSelectedItem"), singleItem);

    m.insert(QStringLiteral("selectionCount"), m_selectionController.selected().size());
    m.insert(QStringLiteral("creatureName"),
             tile ? tile->creature_name.value() : QString());
    m.insert(QStringLiteral("creatureIsNpc"), tile && tile->creature_is_npc);
    m.insert(QStringLiteral("creatureSpawntime"), tile ? tile->creature_spawntime : 0);
    m.insert(QStringLiteral("creatureDirection"), tile ? tile->creature_direction : 0);
    m.insert(QStringLiteral("spawnRadius"), tile ? tile->spawn_radius : 0);
    m.insert(QStringLiteral("npcSpawnRadius"), m_otbm ? m_otbm->npcSpawnRadiusAt(m_itemController.contextX(),m_itemController.contextY(),m_navigationController.floor()) : 0);
    int spawnCreatureCount = 0;
    int spawnCreatureSpawntime = 0;
    bool spawnCreatureSpawntimeMixed = false;
    if (tile && tile->spawn_radius > 0) {
        const int radius = tile->spawn_radius;
        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                const OtbmTile *creatureTile = currentFloorTileAt(
                    m_itemController.contextX() + dx,
                    m_itemController.contextY() + dy);
                if (!creatureTile || creatureTile->creature_name.isEmpty()) continue;
                ++spawnCreatureCount;
                if (spawnCreatureSpawntime == 0) {
                    spawnCreatureSpawntime = creatureTile->creature_spawntime;
                } else if (spawnCreatureSpawntime
                           != creatureTile->creature_spawntime) {
                    spawnCreatureSpawntimeMixed = true;
                }
            }
        }
    }
    m.insert(QStringLiteral("spawnCreatureCount"), spawnCreatureCount);
    m.insert(QStringLiteral("spawnCreatureSpawntime"), spawnCreatureSpawntime);
    m.insert(QStringLiteral("spawnCreatureSpawntimeMixed"),
             spawnCreatureSpawntimeMixed);
    m.insert(QStringLiteral("houseId"), tile ? static_cast<int>(tile->house_id) : 0);
    return m;
}

QVariantList MapView::stackAt(int x, int y, int z) const
{
    QVariantList result;
    if (!m_otbm || z < 0 || z > 15) return result;
    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    const OtbmTile *tile = m_otbm->tileAt(x, y, z);
    if (!tile) return result;

    result.reserve(static_cast<qsizetype>(tile->items.size()));
    for (int index = static_cast<int>(tile->items.size()) - 1; index >= 0; --index) {
        QVariantMap item = itemContextInfo(tile->items[static_cast<size_t>(index)], index,
                                           x, y, z);
        item.insert(QStringLiteral("top"), index == static_cast<int>(tile->items.size()) - 1);
        result.append(item);
    }
    return result;
}

bool MapView::setContextAt(int x, int y, int z, int index)
{
    if (!m_otbm || z != m_navigationController.floor()) return false;
    const OtbmTile *tile = m_otbm->tileAt(x, y, z);
    if (!tile || index < 0 || index >= static_cast<int>(tile->items.size())) return false;
    m_itemController.setContext(x, y, index);
    return true;
}

bool MapView::setContextFromSelection()
{
    if (!m_otbm || m_selectionController.selected().size() != 1) return false;

    const quint64 key = *m_selectionController.selected().constBegin();
    const int x = selX(key);
    const int y = selY(key);
    const int z = selZ(key);
    if (z != m_navigationController.floor()) return false;

    const OtbmTile *tile = m_otbm->tileAt(x, y, z);
    if (!tile || tile->items.empty()) return false;

    const int entity = m_selectionController.entity(key);
    if (entity == -2 || entity == -3) return false;
    m_itemController.setContext(x, y, entity >= 0 ? entity : int(tile->items.size()) - 1);
    return true;
}

bool MapView::setContextStackIndex(int index)
{
    const OtbmTile *tile = currentFloorTileAt(m_itemController.contextX(), m_itemController.contextY());
    if (!tile || index < 0 || index >= static_cast<int>(tile->items.size())) return false;
    m_itemController.contextItemIndex() = index;
    m_itemController.contextTargetsItem() = true;
    return true;
}

bool MapView::removeStackItemAt(int x, int y, int z, int index)
{
    if (!m_otbm) return false;
    bool removed = false;
    {
        std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
        removed = m_otbm->removeItemAt(x, y, z, index);
        if (removed) {
            onTileEdited(x, y, z);
            flushEditedChunksLocked();
            if (x == m_itemController.contextX() && y == m_itemController.contextY()
                && z == m_navigationController.floor()) {
                const OtbmTile *tile = m_otbm->tileAt(x, y, z);
                m_itemController.contextItemIndex() = tile && !tile->items.empty()
                    ? std::min(index, static_cast<int>(tile->items.size()) - 1) : -1;
            }
        }
    }
    if (removed) refreshAfterEdit(0);
    return removed;
}

bool MapView::moveStackItemAt(int x, int y, int z, int index, int targetIndex)
{
    if (!m_otbm || !m_otb) return false;
    bool moved = false;
    int finalIndex = index;
    {
        std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
        const OtbmTile *tile = m_otbm->tileAt(x, y, z);
        if (!tile || index < 0 || index >= static_cast<int>(tile->items.size()))
            return false;

        const bool selectedIsGround =
            m_otb->groupForServerId(tile->items[static_cast<size_t>(index)].server_id)
            == static_cast<int>(OtbItemGroup::Ground);
        const bool firstIsGround = !tile->items.empty()
            && m_otb->groupForServerId(tile->items.front().server_id)
                   == static_cast<int>(OtbItemGroup::Ground);
        const int minimumIndex = firstIsGround ? 1 : 0;
        if (selectedIsGround) return false;

        finalIndex = std::clamp(targetIndex, minimumIndex,
                                static_cast<int>(tile->items.size()) - 1);
        if (finalIndex == index) return false;
        moved = m_otbm->moveItemAt(x, y, z, index, finalIndex);
        if (moved) {
            if (x == m_itemController.contextX() && y == m_itemController.contextY()
                && z == m_navigationController.floor())
                m_itemController.contextItemIndex() = finalIndex;
            onTileEdited(x, y, z);
            flushEditedChunksLocked();
            const quint64 key = chunkKey(floorDiv(x, kChunkTiles),
                                         floorDiv(y, kChunkTiles));
            invalidateChunkQuads(z, key);
            requestChunkQuads(z, key);
        }
    }
    if (moved) refreshAfterEdit(0);
    return moved;
}

bool MapView::rotateContextItem()
{
    if (!m_otbm || !m_otb) return false;

    bool changed = false;
    {
        std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
        const OtbmTile *tile = currentFloorTileAt(m_itemController.contextX(), m_itemController.contextY());
        if (!tile || m_itemController.contextItemIndex() < 0
            || m_itemController.contextItemIndex() >= static_cast<int>(tile->items.size())) {
            return false;
        }
        const int target = m_otb->rotateToForServerId(
            tile->items[static_cast<size_t>(m_itemController.contextItemIndex())].server_id);
        if (target <= 0 || target > 65535 || m_otb->rowForServerId(target) < 0) {
            return false;
        }
        ensureItemSprites(target);
        changed = m_otbm->setItemServerIdAt(
            m_itemController.contextX(), m_itemController.contextY(), m_navigationController.floor(), m_itemController.contextItemIndex(),
            static_cast<uint16_t>(target));
        if (changed) {
            onTileEdited(m_itemController.contextX(), m_itemController.contextY(), m_navigationController.floor());
            flushEditedChunksLocked();
        }
    }
    if (changed) refreshAfterEdit(0);
    return changed;
}

bool MapView::switchContextDoor()
{
    if (!m_otbm || !m_otb || !m_brushController.store()) return false;

    bool changed = false;
    {
        std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
        const OtbmTile *tile = currentFloorTileAt(m_itemController.contextX(), m_itemController.contextY());
        if (!tile || m_itemController.contextItemIndex() < 0
            || m_itemController.contextItemIndex() >= static_cast<int>(tile->items.size())) {
            return false;
        }
        const int source =
            tile->items[static_cast<size_t>(m_itemController.contextItemIndex())].server_id;
        const int target = m_brushController.store()->switchedDoorItem(source);
        if (target <= 0 || target > 65535 || m_otb->rowForServerId(target) < 0) {
            return false;
        }
        ensureItemSprites(target);
        changed = m_otbm->setItemServerIdAt(
            m_itemController.contextX(), m_itemController.contextY(), m_navigationController.floor(), m_itemController.contextItemIndex(),
            static_cast<uint16_t>(target));
        if (changed) {
            onTileEdited(m_itemController.contextX(), m_itemController.contextY(), m_navigationController.floor());
            flushEditedChunksLocked();
        }
    }
    if (changed) refreshAfterEdit(0);
    return changed;
}

QVariantList MapView::contextItemPath() const
{
    QVariantList path;
    if (m_itemController.contextItemIndex() >= 0) path.append(m_itemController.contextItemIndex());
    return path;
}

QVariantList MapView::contextContainerItems(const QVariantList &pathValues) const
{
    QVariantList result;
    if (!m_otbm) return result;

    std::vector<int> path;
    path.reserve(static_cast<size_t>(pathValues.size()));
    for (const QVariant &value : pathValues) path.push_back(value.toInt());

    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    const OtbmMapItem *container =
        m_otbm->itemAtPath(m_itemController.contextX(), m_itemController.contextY(), m_navigationController.floor(), path);
    if (!container || !container->children()) return result;

    for (int index = static_cast<int>(container->children()->size()) - 1;
         index >= 0; --index) {
        QVariantMap child = itemContextInfo(
            (*container->children())[static_cast<size_t>(index)], index,
            m_itemController.contextX(), m_itemController.contextY(),
            m_navigationController.floor());
        child.insert(QStringLiteral("childIndex"), index);
        QVariantList childPath = pathValues;
        childPath.append(index);
        child.insert(QStringLiteral("path"), childPath);
        result.append(child);
    }
    return result;
}

bool MapView::addContextContainerItem(const QVariantList &pathValues, int serverId)
{
    if (!m_otbm || serverId <= 0 || serverId > 65535) return false;
    std::vector<int> path;
    for (const QVariant &value : pathValues) path.push_back(value.toInt());

    bool changed = false;
    {
        std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
        ensureItemSprites(serverId);
        changed = m_otbm->addContainerChild(m_itemController.contextX(), m_itemController.contextY(), m_navigationController.floor(),
                                            path, static_cast<uint16_t>(serverId));
        if (changed) {
            onTileEdited(m_itemController.contextX(), m_itemController.contextY(), m_navigationController.floor());
            flushEditedChunksLocked();
        }
    }
    if (changed) refreshAfterEdit(0);
    return changed;
}

bool MapView::removeContextContainerItem(const QVariantList &pathValues, int childIndex)
{
    if (!m_otbm) return false;
    std::vector<int> path;
    for (const QVariant &value : pathValues) path.push_back(value.toInt());

    bool changed = false;
    {
        std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
        changed = m_otbm->removeContainerChild(m_itemController.contextX(), m_itemController.contextY(), m_navigationController.floor(),
                                               path, childIndex);
        if (changed) {
            onTileEdited(m_itemController.contextX(), m_itemController.contextY(), m_navigationController.floor());
            flushEditedChunksLocked();
        }
    }
    if (changed) refreshAfterEdit(0);
    return changed;
}

bool MapView::moveContextContainerItem(const QVariantList &pathValues,
                                       int childIndex, int delta)
{
    if (!m_otbm) return false;
    std::vector<int> path;
    for (const QVariant &value : pathValues) path.push_back(value.toInt());

    bool changed = false;
    {
        std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
        changed = m_otbm->moveContainerChild(m_itemController.contextX(), m_itemController.contextY(), m_navigationController.floor(),
                                             path, childIndex, delta);
        if (changed) {
            onTileEdited(m_itemController.contextX(), m_itemController.contextY(), m_navigationController.floor());
            flushEditedChunksLocked();
        }
    }
    if (changed) refreshAfterEdit(0);
    return changed;
}
