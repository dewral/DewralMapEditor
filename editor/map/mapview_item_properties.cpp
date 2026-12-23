
#include "mapview.h"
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

bool MapView::setContextNpcSpawnRadius(int radius)
{
    if (!m_otbm) return false;
    bool changed;
    {
        std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
        changed = m_otbm->setNpcSpawnAt(
            m_itemController.contextX(), m_itemController.contextY(), m_navigationController.floor(), radius);
    }
    if (changed) refreshAfterEdit(0);
    return changed;
}

bool MapView::setContextSpawnRadius(int radius)
{
    if (!m_otbm) return false;
    radius = std::clamp(radius, 1, 15);
    bool changed = false;
    {
        std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
        const OtbmTile *t = currentFloorTileAt(m_itemController.contextX(), m_itemController.contextY());
        if (!t || t->spawn_radius <= 0) return false;
        if (t->spawn_radius == radius) return false;
        changed = m_otbm->setSpawnAt(
            m_itemController.contextX(), m_itemController.contextY(), m_navigationController.floor(), radius);
        if (changed) {
            m_spawnIndex.upsert(m_navigationController.floor(), m_chunkStore.tiles(),
                {m_itemController.contextX(), m_itemController.contextY(), radius});
            ++m_metadataOverlayVersion;
            onTileEdited(
                m_itemController.contextX(), m_itemController.contextY(), m_navigationController.floor());
            flushEditedChunksLocked();
        }
    }
    if (changed) refreshAfterEdit(0);
    return changed;
}

bool MapView::setContextCreatureSpawntime(int seconds)
{
    return applyContextCreatureProperties(seconds, -1);
}

bool MapView::applyContextCreatureProperties(int seconds, int direction)
{
    if (!m_otbm || direction < -1 || direction > 3) return false;
    seconds = std::clamp(seconds, 1, 86400);
    bool changed = false;
    {
        std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
        const OtbmTile *t = currentFloorTileAt(m_itemController.contextX(), m_itemController.contextY());
        if (!t || t->creature_name.isEmpty()) return false;
        if (direction == -1) direction = t->creature_direction;
        if (t->creature_spawntime == seconds && t->creature_direction == direction) return false;

        changed = m_otbm->setCreatureAt(m_itemController.contextX(), m_itemController.contextY(), m_navigationController.floor(),
                                        t->creature_name, seconds, t->creature_is_npc, direction);
        if (changed) {
            onTileEdited(
                m_itemController.contextX(), m_itemController.contextY(), m_navigationController.floor());
            flushEditedChunksLocked();
        }
    }
    if (changed) refreshAfterEdit(0);
    return changed;
}

bool MapView::setContextSpawnCreatureSpawntime(int seconds)
{
    if (!m_otbm) return false;
    seconds = std::clamp(seconds, 1, 86400);
    bool changed = false;
    {
        std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
        const int centerX = m_itemController.contextX();
        const int centerY = m_itemController.contextY();
        const int floor = m_navigationController.floor();
        const OtbmTile *center = currentFloorTileAt(centerX, centerY);
        if (!center || center->spawn_radius <= 0) return false;
        const int radius = center->spawn_radius;

        m_otbm->beginUndoGroup();
        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                const int x = centerX + dx;
                const int y = centerY + dy;
                const OtbmTile *tile = currentFloorTileAt(x, y);
                if (!tile || tile->creature_name.isEmpty() || tile->creature_spawntime == seconds) {
                    continue;
                }
                const QString name = tile->creature_name.value();
                const bool isNpc = tile->creature_is_npc;
                if (m_otbm->setCreatureAt(x, y, floor, name, seconds, isNpc)) {
                    changed = true;
                    onTileEdited(x, y, floor);
                }
            }
        }
        m_otbm->endUndoGroup();
        if (changed) flushEditedChunksLocked();
    }
    if (changed) refreshAfterEdit(0);
    return changed;
}

bool MapView::setItemSubtypeAt(int x, int y, int z, int index, int value)
{
    const OtbmTile *tile = m_otbm->tileAt(x, y, z);
    if (!tile || index < 0 || index >= static_cast<int>(tile->items.size())) return false;
    const OtbmMapItem &item = tile->items[static_cast<size_t>(index)];
    const ItemSubtypeRules rules = itemSubtypeRules(item);
    if (!rules.editable) return false;

    const auto subtype = static_cast<uint16_t>(std::clamp(value, rules.minimum, rules.maximum));
    if (!rules.charges) return m_otbm->setItemCountAt(x, y, z, index, subtype);
    // Confirming the dialog with the server default must not modify the map.
    if (!item.has_subtype_attribute && subtype == rules.value) return false;
    return m_otbm->setItemChargesAt(x, y, z, index, subtype);
}

bool MapView::setContextItemCount(int count)
{
    if (!m_otbm) return false;

    bool changed = false;
    {
        std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
        const OtbmTile *t = currentFloorTileAt(m_itemController.contextX(), m_itemController.contextY());
        if (!t || m_itemController.contextItemIndex() < 0
            || m_itemController.contextItemIndex() >= static_cast<int>(t->items.size()))
            return false;

        changed = setItemSubtypeAt(m_itemController.contextX(), m_itemController.contextY(),
            m_navigationController.floor(), m_itemController.contextItemIndex(), count);
        if (changed) {

            onTileEdited(
                m_itemController.contextX(), m_itemController.contextY(), m_navigationController.floor());
            flushEditedChunksLocked();
        }
    }
    if (changed) refreshAfterEdit(0);
    return changed;
}

bool MapView::applyContextItemProperties(const QVariantMap &props)
{
    if (!m_otbm) return false;

    bool changed = false;
    bool spriteDirty = false;
    {
        std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);

        m_otbm->beginUndoGroup();
        const OtbmTile *selectedTile
            = currentFloorTileAt(m_itemController.contextX(), m_itemController.contextY());
        const int selectedIndex = selectedTile && m_itemController.contextItemIndex() >= 0
                && m_itemController.contextItemIndex() < static_cast<int>(selectedTile->items.size())
            ? m_itemController.contextItemIndex()
            : (selectedTile && !selectedTile->items.empty() ? static_cast<int>(selectedTile->items.size()) - 1
                                                            : -1);

        if (props.contains(QStringLiteral("actionId"))) {
            const int v = std::clamp(props.value(QStringLiteral("actionId")).toInt(), 0, 65535);
            changed |= m_otbm->setItemActionIdAt(m_itemController.contextX(), m_itemController.contextY(),
                m_navigationController.floor(), selectedIndex, static_cast<uint16_t>(v));
        }
        if (props.contains(QStringLiteral("uniqueId"))) {
            const int v = std::clamp(props.value(QStringLiteral("uniqueId")).toInt(), 0, 65535);
            changed |= m_otbm->setItemUniqueIdAt(m_itemController.contextX(), m_itemController.contextY(),
                m_navigationController.floor(), selectedIndex, static_cast<uint16_t>(v));
        }
        if (props.contains(QStringLiteral("text"))) {
            changed |= m_otbm->setItemTextAt(m_itemController.contextX(), m_itemController.contextY(),
                m_navigationController.floor(), selectedIndex,
                props.value(QStringLiteral("text")).toString());
        }
        if (props.contains(QStringLiteral("description"))) {
            changed |= m_otbm->setItemDescriptionAt(m_itemController.contextX(), m_itemController.contextY(),
                m_navigationController.floor(), selectedIndex,
                props.value(QStringLiteral("description")).toString());
        }
        if (props.contains(QStringLiteral("depotId"))) {
            const int value = std::clamp(props.value(QStringLiteral("depotId")).toInt(), 0, 65535);
            changed |= m_otbm->setItemDepotIdAt(m_itemController.contextX(), m_itemController.contextY(),
                m_navigationController.floor(), selectedIndex, static_cast<uint16_t>(value));
        }
        if (props.contains(QStringLiteral("doorId"))) {
            const int value = std::clamp(props.value(QStringLiteral("doorId")).toInt(), 0, 255);
            changed |= m_otbm->setItemDoorIdAt(m_itemController.contextX(), m_itemController.contextY(),
                m_navigationController.floor(), selectedIndex, static_cast<uint8_t>(value));
        }
        if (props.contains(QStringLiteral("tier"))) {
            const int value = std::clamp(props.value(QStringLiteral("tier")).toInt(), 0, 255);
            changed |= m_otbm->setItemTierAt(m_itemController.contextX(), m_itemController.contextY(),
                m_navigationController.floor(), selectedIndex, static_cast<uint8_t>(value));
        }
        if (props.value(QStringLiteral("teleportClear")).toBool()) {
            changed |= m_otbm->setItemTeleportAt(m_itemController.contextX(), m_itemController.contextY(),
                m_navigationController.floor(), selectedIndex, -1, -1, -1);
        } else if (props.contains(QStringLiteral("teleportX"))) {
            changed |= m_otbm->setItemTeleportAt(m_itemController.contextX(), m_itemController.contextY(),
                m_navigationController.floor(), selectedIndex,
                props.value(QStringLiteral("teleportX")).toInt(),
                props.value(QStringLiteral("teleportY")).toInt(),
                props.value(QStringLiteral("teleportZ")).toInt());
        }
        if (props.contains(QStringLiteral("count"))
            && setItemSubtypeAt(m_itemController.contextX(), m_itemController.contextY(),
                m_navigationController.floor(), selectedIndex,
                props.value(QStringLiteral("count")).toInt())) {
            changed = true;
            spriteDirty = true;
        }
        if (props.contains(QStringLiteral("customAttributes"))) {
            changed |= m_otbm->setItemAttributeMapAt(m_itemController.contextX(), m_itemController.contextY(),
                m_navigationController.floor(), selectedIndex,
                props.value(QStringLiteral("customAttributes")).toList());
        }

        m_otbm->endUndoGroup();

        if (spriteDirty) {
            onTileEdited(
                m_itemController.contextX(), m_itemController.contextY(), m_navigationController.floor());
            flushEditedChunksLocked();
        }
    }
    if (changed) refreshAfterEdit(0);
    return changed;
}

bool MapView::setContextItemActionId(int actionId)
{
    if (!m_otbm) return false;
    const int v = std::clamp(actionId, 0, 65535);
    std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
    return m_otbm->setItemActionIdAt(m_itemController.contextX(), m_itemController.contextY(),
        m_navigationController.floor(), m_itemController.contextItemIndex(), static_cast<uint16_t>(v));
}

bool MapView::setContextItemUniqueId(int uniqueId)
{
    if (!m_otbm) return false;
    const int v = std::clamp(uniqueId, 0, 65535);
    std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
    return m_otbm->setItemUniqueIdAt(m_itemController.contextX(), m_itemController.contextY(),
        m_navigationController.floor(), m_itemController.contextItemIndex(), static_cast<uint16_t>(v));
}

bool MapView::setContextItemText(const QString &text)
{
    if (!m_otbm) return false;
    std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
    return m_otbm->setItemTextAt(m_itemController.contextX(), m_itemController.contextY(),
        m_navigationController.floor(), m_itemController.contextItemIndex(), text);
}

bool MapView::setContextItemTeleport(int destX, int destY, int destZ)
{
    if (!m_otbm) return false;
    std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
    return m_otbm->setItemTeleportAt(m_itemController.contextX(), m_itemController.contextY(),
        m_navigationController.floor(), m_itemController.contextItemIndex(), destX, destY, destZ);
}
