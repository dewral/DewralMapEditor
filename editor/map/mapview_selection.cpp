
#include "mapview.h"
#include "mapview_p.h"
#include "mapselectionrotation.h"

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
#include <QHash>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <vector>

namespace {
/** Replacements described by {fromId, toId} rules; rules that change nothing are left out. */
QHash<uint16_t, uint16_t> replacementsFromRules(const QVariantList &rules)
{
    QHash<uint16_t, uint16_t> replacements;
    replacements.reserve(rules.size());
    for (const QVariant &entryValue : rules) {
        const QVariantMap entry = entryValue.toMap();
        const int fromId = entry.value(QStringLiteral("fromId")).toInt();
        const int toId = entry.value(QStringLiteral("toId")).toInt();
        if (fromId <= 0 || fromId > 65535 || toId <= 0 || toId > 65535 || fromId == toId) continue;
        replacements.insert(static_cast<uint16_t>(fromId), static_cast<uint16_t>(toId));
    }
    return replacements;
}
} // namespace

bool MapView::clearWholeStackAt(int x, int y, int z)
{
    bool removed = m_otbm->setTileZoneIds(x, y, z, TileZoneIds());
    while (m_otbm->removeTopItem(x, y, z)) removed = true;
    if (m_otbm->clearCreatureAt(x, y, z)) removed = true;
    if (clearSpawnAreasAt(x, y, z)) removed = true;
    return removed;
}

bool MapView::clearSpawnAreasAt(int x, int y, int z)
{
    const bool npcArea = m_otbm->setNpcSpawnAt(x, y, z, 0);
    const bool monsterArea = m_otbm->clearSpawnAt(x, y, z);
    if (monsterArea) invalidateSpawnIndex();
    return npcArea || monsterArea;
}

void MapView::assignHouseAt(int x, int y, int z, uint32_t houseId)
{
    if (houseId == 0 || !m_otbm->setHouseTileAt(x, y, z, houseId)) return;
    ++m_metadataOverlayVersion;
    onTileEdited(x, y, z);
}

void MapView::addTileFlagsAt(int x, int y, int z, uint32_t flags)
{
    if (flags != 0 && m_otbm->setTileFlags(x, y, z, m_otbm->tileFlags(x, y, z) | flags))
        onTileEdited(x, y, z);
}

bool MapView::clearHouseAndFlagsAt(int x, int y, int z)
{
    const bool houseCleared = m_otbm->clearHouseTileAt(x, y, z);
    if (houseCleared) ++m_metadataOverlayVersion;
    const bool flagsCleared = m_otbm->setTileFlags(x, y, z, 0);
    return houseCleared || flagsCleared;
}

void MapView::deleteSelectedTop()
{
    if (!m_otbm || m_selectionController.selected().isEmpty()) return;
    bool any = false;
    {
        std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
        m_otbm->beginUndoGroup();
        for (quint64 key : m_selectionController.selected()) {
            const int x = selX(key), y = selY(key), z = selZ(key);

            bool removedHere = false;
            if (m_selectionController.wholeStack()) {
                removedHere = clearWholeStackAt(x, y, z);
            } else if (m_selectionController.entity(key) >= 0) {
                removedHere = m_otbm->removeItemAt(x, y, z, m_selectionController.entity(key));
            } else if (m_selectionController.entity(key) == -2) {
                removedHere = m_otbm->clearCreatureAt(x, y, z);
            } else if (m_selectionController.entity(key) == -3) {
                removedHere = clearSpawnAreasAt(x, y, z);
            } else if (m_otbm->clearCreatureAt(x, y, z)) {
                removedHere = true;
            } else if (clearSpawnAreasAt(x, y, z)) {
                removedHere = true;
            } else if (m_otbm->removeTopItem(x, y, z)) {
                removedHere = true;
            }
            if (removedHere) {
                any = true;
                onTileEdited(x, y, z);
            }
        }
        m_otbm->endUndoGroup();
        flushEditedChunksLocked();
    }
    if (any) {
        if (!m_selectionController.entities.isEmpty()) clearSelection();
        refreshAfterEdit(0);
    }
}

void MapView::copySelection()
{
    if (!m_otbm || m_selectionController.selected().isEmpty()) return;

    bool first = true;
    int minX = 0, minY = 0;
    for (quint64 key : m_selectionController.selected()) {
        const int x = selX(key), y = selY(key);
        if (first) {
            minX = x;
            minY = y;
            first = false;
        } else {
            minX = std::min(minX, x);
            minY = std::min(minY, y);
        }
    }

    std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
    m_selectionController.clipboard().clear();
    m_selectionController.clipboardMap = m_otbm;
    for (quint64 key : m_selectionController.selected()) {
        const int x = selX(key), y = selY(key), z = selZ(key);
        const OtbmTile *t = m_otbm->tileAt(x, y, z);
        if (!t) continue;
        ClipTile ct;
        ct.dx = x - minX;
        ct.dy = y - minY;

        ct.dz = z - m_navigationController.floor();

        if (m_selectionController.wholeStack()) {
            ct.items.assign(t->items.begin(), t->items.end());
            ct.creature = t->creature_name;
            ct.monsterChoices = m_otbm->monsterChoicesAt(t->x, t->y, t->z);
            ct.spawntime = t->creature_spawntime;
            ct.npc = t->creature_is_npc;
            ct.direction = t->creature_direction;
            ct.spawnRadius = t->spawn_radius;
            ct.npcRadius = m_otbm->npcSpawnRadiusAt(t->x, t->y, t->z);
            ct.zoneIds = t->zone_ids;
            ct.houseId = t->is_house ? t->house_id : 0;
            ct.flags = t->flags;
        } else if (m_selectionController.entity(key) >= 0) {
            const int index = m_selectionController.entity(key);
            if (size_t(index) < t->items.size()) ct.items.push_back(t->items[size_t(index)]);
        } else if (m_selectionController.entity(key) == -3) {
            ct.spawnRadius = t->spawn_radius;
            ct.npcRadius = m_otbm->npcSpawnRadiusAt(t->x, t->y, t->z);
        } else if (!t->creature_name.isEmpty() && m_selectionController.entity(key) != -3) {
            ct.creature = t->creature_name;
            ct.monsterChoices = m_otbm->monsterChoicesAt(t->x, t->y, t->z);
            ct.spawntime = t->creature_spawntime;
            ct.npc = t->creature_is_npc;
            ct.direction = t->creature_direction;
        } else if (!t->items.empty()) {
            ct.items.push_back(t->items.back());
        }
        if (ct.items.empty() && ct.creature.isEmpty() && ct.spawnRadius == 0 && ct.npcRadius == 0
            && ct.zoneIds.empty() && ct.houseId == 0 && ct.flags == 0)
            continue;
        m_selectionController.clipboard().push_back(std::move(ct));
    }
    emit clipboardChanged();
}

QVariantList MapView::selectionItemIds()
{
    if (!m_otbm) return {};
    QSet<int> uniqueIds;
    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    for (quint64 key : m_selectionController.selected()) {
        const auto *tile = m_otbm->tileAt(selX(key), selY(key), selZ(key));
        if (!tile) continue;
        for (const auto &item : tile->items)
            if (item.server_id > 0) uniqueIds.insert(int(item.server_id));
    }
    auto ids = uniqueIds.values();
    std::sort(ids.begin(), ids.end());
    QVariantList result;
    result.reserve(ids.size());
    for (int id : ids) result.append(id);
    return result;
}

QVariantList MapView::selectionItemSummary() const
{
    if (!m_otbm || m_selectionController.selected().isEmpty()) return {};

    QHash<uint16_t, int> counts;
    const std::function<void(const OtbmMapItem &)> collectItem = [&](const OtbmMapItem &item) {
        if (item.server_id > 0) counts[item.server_id] += 1;
        for (const OtbmMapItem &child : item.childItems()) collectItem(child);
    };

    {
        std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
        for (quint64 key : m_selectionController.selected()) {
            const auto *tile = m_otbm->tileAt(selX(key), selY(key), selZ(key));
            if (!tile) continue;
            for (const OtbmMapItem &item : tile->items) collectItem(item);
        }
    }

    auto ids = counts.keys();
    std::sort(ids.begin(), ids.end());

    QVariantList result;
    result.reserve(ids.size());
    for (uint16_t id : ids) {
        QVariantMap entry;
        entry.insert(QStringLiteral("serverId"), static_cast<int>(id));
        entry.insert(QStringLiteral("count"), counts.value(id));
        result.append(entry);
    }
    return result;
}

QString MapView::selectedPositionsText() const
{
    const auto &selection = m_selectionController.selected();
    if (selection.isEmpty()) return {};
    auto keys = selection.values();
    std::sort(keys.begin(), keys.end());
    QStringList lines;
    lines.reserve(keys.size());
    for (quint64 key : keys) {
        lines.append(QStringLiteral("%1, %2, %3,")
                         .arg(selX(key))
                         .arg(selY(key))
                         .arg(selZ(key)));
    }
    return lines.join(QLatin1Char('\n'));
}

QVariantMap MapView::brushSelectionSnapshot(bool includeGround)
{
    const auto &selection = m_selectionController.selected();
    if (!m_otbm || selection.isEmpty()) return {{"error", "Select some map tiles first."}};
    if (selection.size() > 4096) return {{"error", "Select at most 4096 tiles for brush learning."}};
    int minX = 65535, minY = 65535, minZ = 15;
    for (quint64 key : selection) {
        minX = std::min(minX, selX(key));
        minY = std::min(minY, selY(key));
        minZ = std::min(minZ, selZ(key));
    }
    auto keys = selection.values();
    std::sort(keys.begin(), keys.end());
    QVariantList tiles;
    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    for (quint64 key : keys) {
        const auto *tile = m_otbm->tileAt(selX(key), selY(key), selZ(key));
        if (!tile) continue;
        QVariantList ids;
        for (const auto &item : tile->items) {
            if (!item.server_id) continue;
            if (!includeGround
                && ((m_otb && m_otb->isClientGroundForServerId(item.server_id))
                    || (m_brushController.store()
                        && m_brushController.store()->isGroundBrushItem(item.server_id))))
                continue;
            ids.append(int(item.server_id));
        }
        if (!ids.isEmpty())
            tiles.append(QVariantMap{{"dx", selX(key) - minX}, {"dy", selY(key) - minY},
                {"dz", selZ(key) - minZ}, {"items", ids}});
    }
    if (tiles.isEmpty()) return {{"error", "No items remain (try Include ground)."}};
    return {{"tiles", tiles}};
}

QVariantMap MapView::saveSelectionAsPrefab(const QString &name, const QString &palette)
{
    QVariantMap result;
    result.insert(QStringLiteral("success"), false);
    if (!m_otbm || !m_brushController.store()) {
        result.insert(QStringLiteral("error"), QStringLiteral("No map or brush profile is loaded."));
        return result;
    }
    if (m_selectionController.selected().isEmpty()) {
        result.insert(QStringLiteral("error"), QStringLiteral("Select at least one tile first."));
        return result;
    }
    if (name.trimmed().isEmpty()) {
        result.insert(QStringLiteral("error"), QStringLiteral("Enter a prefab name."));
        return result;
    }
    if (m_brushController.store()->isDoodadBrush(name.trimmed())) {
        result.insert(
            QStringLiteral("error"), QStringLiteral("A brush or prefab with this name already exists."));
        return result;
    }

    int minX = std::numeric_limits<int>::max();
    int minY = std::numeric_limits<int>::max();
    int minZ = std::numeric_limits<int>::max();
    for (quint64 key : m_selectionController.selected()) {
        minX = std::min(minX, selX(key));
        minY = std::min(minY, selY(key));
        minZ = std::min(minZ, selZ(key));
    }

    QVariantList tiles;
    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    for (quint64 key : m_selectionController.selected()) {
        const int x = selX(key), y = selY(key), z = selZ(key);
        const OtbmTile *tile = m_otbm->tileAt(x, y, z);
        if (!tile || tile->items.empty()) continue;
        QVariantList items;
        items.reserve(static_cast<qsizetype>(tile->items.size()));
        for (const OtbmMapItem &item : tile->items)
            if (item.server_id > 0) items.append(static_cast<int>(item.server_id));
        if (items.isEmpty()) continue;
        QVariantMap entry;
        entry.insert(QStringLiteral("dx"), x - minX);
        entry.insert(QStringLiteral("dy"), y - minY);
        entry.insert(QStringLiteral("dz"), z - minZ);
        entry.insert(QStringLiteral("items"), items);
        tiles.append(entry);
    }
    if (tiles.isEmpty()) {
        result.insert(QStringLiteral("error"), QStringLiteral("The selection contains no items."));
        return result;
    }
    if (!m_brushController.store()->savePrefab(name, palette, tiles)) {
        const QString reason = m_brushController.store()->errorString();
        result.insert(QStringLiteral("error"),
            reason.isEmpty() ? QStringLiteral("Could not save the prefab.") : reason);
        return result;
    }
    result.insert(QStringLiteral("success"), true);
    result.insert(QStringLiteral("tileCount"), tiles.size());
    return result;
}

void MapView::cutSelection()
{
    copySelection();
    if (m_selectionController.clipboard().empty() || m_selectionController.selected().isEmpty()) return;

    std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
    beginEditBatch();
    m_otbm->beginUndoGroup();
    bool any = false;
    for (quint64 key : m_selectionController.selected()) {
        const int x = selX(key), y = selY(key), z = selZ(key);
        bool removedHere = false;
        if (m_selectionController.wholeStack()) {
            removedHere = clearWholeStackAt(x, y, z);
            removedHere |= clearHouseAndFlagsAt(x, y, z);
            any |= removedHere;
        } else {

            const int entity = m_selectionController.entity(key);
            if (entity >= 0) {
                removedHere = m_otbm->removeItemAt(x, y, z, entity);
                any |= removedHere;
            } else if (entity == -3) {
                removedHere = clearSpawnAreasAt(x, y, z);
                any |= removedHere;
            } else if (m_otbm->clearCreatureAt(x, y, z)) {
                removedHere = true;
                any = true;
            } else if (m_otbm->removeTopItem(x, y, z)) {
                removedHere = true;
                any = true;
            }
        }
        if (removedHere) onTileEdited(x, y, z);
    }
    m_otbm->endUndoGroup();
    endEditBatch();
    if (any) {
        if (!m_selectionController.entities.isEmpty()) clearSelection();
        refreshAfterEdit(0);
    }
}

void MapView::moveSelection(int dx, int dy, int dz)
{
    transformSelection(dx, dy, dz, 0);
}

void MapView::rotateSelection(int quarterTurns)
{
    transformSelection(0, 0, 0, ((quarterTurns % 4) + 4) % 4);
}

void MapView::transformSelection(int dx, int dy, int dz, int quarterTurns)
{
    if (!m_otbm || m_selectionController.selected().isEmpty()
        || (dx == 0 && dy == 0 && dz == 0 && quarterTurns == 0))
        return;
    std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
    int minX = 65535, minY = 65535, maxX = 0, maxY = 0;
    for (quint64 key : m_selectionController.selected()) {
        minX = std::min(minX, selX(key));
        maxX = std::max(maxX, selX(key));
        minY = std::min(minY, selY(key));
        maxY = std::max(maxY, selY(key));
    }

    struct Snap {
        int x, y, z, nx, ny;
        std::vector<OtbmMapItem> items;
        QString creature;
        int spawntime = 60;
        bool npc = false;
        uint8_t direction = 0;
        int spawnRadius = 0;
        int npcRadius = 0;
        QVector<OtbmSpawnAlternative> monsterChoices;
        int entity = -1;
        int targetEntity = -1;
        TileZoneIds zoneIds;
        uint32_t houseId = 0;
        uint32_t flags = 0;
    };

    std::vector<Snap> snap;
    for (quint64 key : m_selectionController.selected()) {
        const int x = selX(key), y = selY(key), z = selZ(key);
        const OtbmTile *t = m_otbm->tileAt(x, y, z);
        if (!t) continue;
        Snap s;
        s.x = x;
        s.y = y;
        s.z = z;
        s.entity = m_selectionController.wholeStack() ? -1 : m_selectionController.entity(key);
        s.nx = x + dx;
        s.ny = y + dy;
        if (quarterTurns != 0) {
            const QPoint target = rotatedSelectionPosition(
                QPoint(x, y), QRect(QPoint(minX, minY), QPoint(maxX, maxY)), quarterTurns);
            s.nx = target.x();
            s.ny = target.y();
        }
        if (m_selectionController.wholeStack()) {
            s.items.assign(t->items.begin(), t->items.end());
            s.creature = t->creature_name;
            s.monsterChoices = m_otbm->monsterChoicesAt(t->x, t->y, t->z);
            for (auto &choice : s.monsterChoices)
                choice.direction = (choice.direction + quarterTurns + 4) % 4;
            s.spawntime = t->creature_spawntime;
            s.npc = t->creature_is_npc;
            s.direction = static_cast<uint8_t>((t->creature_direction + quarterTurns + 4) % 4);
            s.spawnRadius = t->spawn_radius;
            s.npcRadius = m_otbm->npcSpawnRadiusAt(t->x, t->y, t->z);
            s.zoneIds = t->zone_ids;
            s.houseId = t->is_house ? t->house_id : 0;
            s.flags = t->flags;
        } else if (s.entity >= 0) {
            if (size_t(s.entity) < t->items.size()) s.items.push_back(t->items[size_t(s.entity)]);
        } else if (s.entity == -3) {
            s.spawnRadius = t->spawn_radius;
            s.npcRadius = m_otbm->npcSpawnRadiusAt(t->x, t->y, t->z);
        } else if (!t->creature_name.isEmpty()) {

            s.creature = t->creature_name;
            s.monsterChoices = m_otbm->monsterChoicesAt(t->x, t->y, t->z);
            for (auto &choice : s.monsterChoices)
                choice.direction = (choice.direction + quarterTurns + 4) % 4;
            s.spawntime = t->creature_spawntime;
            s.npc = t->creature_is_npc;
            s.direction = static_cast<uint8_t>((t->creature_direction + quarterTurns + 4) % 4);
        } else if (!t->items.empty()) {
            s.items.push_back(t->items.back());
        } else {
            s.spawnRadius = t->spawn_radius;
            s.npcRadius = m_otbm->npcSpawnRadiusAt(t->x, t->y, t->z);
        }
        if (s.items.empty() && s.creature.isEmpty() && s.spawnRadius == 0 && s.npcRadius == 0
            && s.zoneIds.empty() && s.houseId == 0 && s.flags == 0)
            continue;
        snap.push_back(std::move(s));
    }
    if (snap.empty()) return;
    for (const Snap &s : snap) {
        const int targetX = s.nx;
        const int targetY = s.ny;
        const int targetZ = s.z + dz;
        if (targetX < 0 || targetX > 65535 || targetY < 0 || targetY > 65535 || targetZ < 0 || targetZ > 15)
            return;
    }

    QSet<quint64> newSel;
    if (quarterTurns != 0) {
        const QRect bounds(QPoint(minX, minY), QPoint(maxX, maxY));
        for (quint64 key : m_selectionController.selected()) {
            const QPoint target
                = rotatedSelectionPosition(QPoint(selX(key), selY(key)), bounds, quarterTurns);
            if (target.x() < 0 || target.x() > 65535 || target.y() < 0 || target.y() > 65535) return;
            newSel.insert(selKey(target.x(), target.y(), selZ(key)));
        }
    }

    beginEditBatch();
    const bool savedBulk = m_brushController.bulkEdit();
    const bool savedFx = m_placeEffect;
    m_brushController.setBulkEdit(true);
    m_placeEffect = false;
    m_otbm->beginUndoGroup();

    bool movedSpawn = false;
    for (const Snap &s : snap) {
        if (s.entity >= 0)
            m_otbm->removeItemAt(s.x, s.y, s.z, s.entity);
        else
            for (size_t i = 0; i < s.items.size(); ++i) m_otbm->removeTopItem(s.x, s.y, s.z);
        if (!s.creature.isEmpty()) m_otbm->clearCreatureAt(s.x, s.y, s.z);
        if (!s.zoneIds.empty()) m_otbm->setTileZoneIds(s.x, s.y, s.z, TileZoneIds());
        if (s.npcRadius > 0) m_otbm->setNpcSpawnAt(s.x, s.y, s.z, 0);
        if (s.spawnRadius > 0) {
            m_otbm->clearSpawnAt(s.x, s.y, s.z);
            movedSpawn = true;
        }
        if (s.houseId != 0 || s.flags != 0) clearHouseAndFlagsAt(s.x, s.y, s.z);
        onTileEdited(s.x, s.y, s.z);
    }
    for (Snap &s : snap) {
        const int nx = s.nx, ny = s.ny;
        const int nz = s.z + dz;

        assignHouseAt(nx, ny, nz, s.houseId);
        for (OtbmMapItem it : s.items) {
            if (quarterTurns != 0) {
                const auto *store = m_brushController.store();
                int rotated = it.server_id;
                if (store && store->isManagedBorderItem(it.server_id))
                    rotated = store->rotatedSelectionBorderItem(it.server_id, quarterTurns);
                else if (store && store->isWallBrushItem(it.server_id))
                    rotated = store->rotatedSelectionWallItem(it.server_id, quarterTurns);
                if (rotated == it.server_id) rotated = rotatedPathItemId(it.server_id, quarterTurns);
                if (rotated > 0 && rotated <= 65535 && (!m_otb || m_otb->rowForServerId(rotated) >= 0))
                    it.server_id = static_cast<uint16_t>(rotated);
            }
            placeItemOnFloor(nx, ny, nz, it);
            if (s.entity >= 0) {
                if (const auto *tile = m_otbm->tileAt(nx, ny, nz)) {
                    for (int index = int(tile->items.size()) - 1; index >= 0; --index)
                        if (tile->items[size_t(index)].server_id == it.server_id) {
                            s.targetEntity = index;
                            break;
                        }
                }
            }
        }
        addTileFlagsAt(nx, ny, nz, s.flags);
        if (!s.creature.isEmpty()) {
            m_otbm->setCreatureAt(nx, ny, nz, s.creature, s.spawntime, s.npc, s.direction);
            if (!s.npc) m_otbm->setMonsterChoicesAt(nx, ny, nz, s.monsterChoices);
            onTileEdited(nx, ny, nz);
        }
        if (!s.zoneIds.empty() && m_otbm->setTileZoneIds(nx, ny, nz, s.zoneIds)) onTileEdited(nx, ny, nz);
        if (s.npcRadius > 0) m_otbm->setNpcSpawnAt(nx, ny, nz, s.npcRadius);
        if (s.spawnRadius > 0) {
            m_otbm->setSpawnAt(nx, ny, nz, s.spawnRadius);
            onTileEdited(nx, ny, nz);
        }
        newSel.insert(selKey(nx, ny, nz));
    }
    if (movedSpawn) invalidateSpawnIndex();

    if (quarterTurns != 0 && m_brushController.store()) {
        auto *store = m_brushController.store();
        for (const Snap &s : snap) {
            const int z = s.z + dz;
            for (const OtbmMapItem &original : s.items) {
                const QString brush = store->wallBrushForServerId(original.server_id);
                if (brush.isEmpty()) continue;
                const auto hasWall = [&](int x, int y) {
                    const auto *tile = m_otbm->tileAt(x, y, z);
                    if (!tile) return false;
                    for (const auto &item : tile->items)
                        if (store->wallBrushForServerId(item.server_id) == brush) return true;
                    return false;
                };
                int target = store->computeWallItem(brush, hasWall(s.nx, s.ny - 1), hasWall(s.nx - 1, s.ny),
                    hasWall(s.nx + 1, s.ny), hasWall(s.nx, s.ny + 1));
                if (target <= 0 || target > 65535 || (m_otb && m_otb->rowForServerId(target) < 0)) continue;
                const auto *tile = m_otbm->tileAt(s.nx, s.ny, z);
                if (!tile) continue;
                for (size_t i = 0; i < tile->items.size(); ++i) {
                    const int current = tile->items[i].server_id;
                    if (store->wallBrushForServerId(current) != brush) continue;
                    int replacement = target;
                    if (store->isDoorItem(current)) {
                        replacement = store->doorBrushItem(target, current);
                        if (replacement <= 0) continue;
                    }
                    ensureItemSprites(replacement);
                    if (m_otbm->setItemServerIdAt(
                            s.nx, s.ny, z, static_cast<int>(i), static_cast<uint16_t>(replacement)))
                        onTileEdited(s.nx, s.ny, z);
                }
            }
        }
    }

    m_otbm->endUndoGroup();
    m_brushController.setBulkEdit(savedBulk);
    m_placeEffect = savedFx;
    endEditBatch();
    m_selectionController.entities.clear();
    for (const Snap &s : snap) {
        if (s.entity == -1) continue;
        int entity = s.entity;
        if (entity >= 0) {
            entity = s.targetEntity;
        }
        m_selectionController.entities.insert(selKey(s.nx, s.ny, s.z + dz), entity);
    }
    m_selectionController.selected() = newSel;
    notifySelectionChanged();
    refreshAfterEdit(0);
}

void MapView::borderizeSelection()
{
    if (!m_otbm || !m_brushController.store() || !m_brushController.store()->hasData()
        || m_selectionController.selected().isEmpty())
        return;

    std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
    beginEditBatch();
    const bool savedBulk = m_brushController.bulkEdit();
    const bool savedAuto = m_brushController.automagic();
    m_brushController.setBulkEdit(true);
    m_brushController.automagic() = true;
    m_otbm->beginUndoGroup();
    for (quint64 key : m_selectionController.selected()) {

        if (selZ(key) != m_navigationController.floor()) continue;
        recomputeBordersAt(selX(key), selY(key));
    }
    m_otbm->endUndoGroup();
    m_brushController.automagic() = savedAuto;
    m_brushController.setBulkEdit(savedBulk);
    endEditBatch();
    refreshAfterEdit(0);
}

void MapView::borderizeMap()
{
    if (!m_otbm || !m_brushController.store() || !m_brushController.store()->hasData()) return;

    std::vector<std::pair<int, int>> positions;
    positions.reserve(m_otbm->tiles().size());
    for (const OtbmTile &t : m_otbm->tiles())
        if (t.z == m_navigationController.floor()) positions.push_back({t.x, t.y});

    std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
    beginEditBatch();
    const bool savedBulk = m_brushController.bulkEdit();
    const bool savedAuto = m_brushController.automagic();
    m_brushController.setBulkEdit(true);
    m_brushController.automagic() = true;
    m_otbm->beginUndoGroup();
    for (const auto &p : positions) recomputeBordersAt(p.first, p.second);
    m_otbm->endUndoGroup();
    m_brushController.automagic() = savedAuto;
    m_brushController.setBulkEdit(savedBulk);
    endEditBatch();
    refreshAfterEdit(0);
}

void MapView::randomizeMap()
{
    if (!m_otbm || !m_brushController.store() || !m_brushController.store()->hasData()) return;

    std::vector<std::pair<int, int>> positions;
    positions.reserve(m_otbm->tiles().size());
    for (const OtbmTile &t : m_otbm->tiles())
        if (t.z == m_navigationController.floor()) positions.push_back({t.x, t.y});

    std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
    beginEditBatch();
    const bool savedBulk = m_brushController.bulkEdit();
    const bool savedFx = m_placeEffect;
    m_brushController.setBulkEdit(true);
    m_placeEffect = false;
    m_otbm->beginUndoGroup();
    for (const auto &p : positions) {
        const QString bn = groundBrushNameAt(p.first, p.second);
        if (bn.isEmpty()) continue;
        const int id = m_brushController.store()->pickGroundItem(bn);
        if (id > 0) placeItemAt(p.first, p.second, id);
    }
    m_otbm->endUndoGroup();
    m_placeEffect = savedFx;
    m_brushController.setBulkEdit(savedBulk);
    endEditBatch();
    refreshAfterEdit(0);
}

int MapView::replaceItemsBatchOnMap(const QVariantList &rules)
{
    const QHash<uint16_t, uint16_t> replacements = replacementsFromRules(rules);
    if (!m_otbm || replacements.isEmpty()) return 0;
    int n;
    {
        std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
        for (uint16_t targetId : replacements) ensureItemSprites(targetId);
        n = m_otbm->replaceItemsOnMap(replacements);
        if (n > 0) refreshUndoRedoTilesLocked();
    }
    if (n > 0) refreshAfterEdit(0);
    return n;
}

int MapView::removeItemsOnMap(int serverId)
{
    if (!m_otbm || serverId <= 0) return 0;
    int n;
    {
        std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
        n = m_otbm->removeItemsOnMap(static_cast<uint16_t>(serverId));
        if (n > 0) refreshUndoRedoTilesLocked();
    }
    if (n > 0) refreshAfterEdit(0);
    return n;
}

void MapView::centerOnPosition(int x, int y, int z)
{

    m_navigationController.previousCenterX() = static_cast<int>(
        m_navigationController.originX() + width() / (2.0 * std::max(1, m_navigationController.tileSize())));
    m_navigationController.previousCenterY() = static_cast<int>(
        m_navigationController.originY() + height() / (2.0 * std::max(1, m_navigationController.tileSize())));
    m_navigationController.previousCenterZ() = m_navigationController.floor();
    m_navigationController.previousCenterValid() = true;

    if (z >= 0 && z <= 15 && z != m_navigationController.floor()) setFloor(z);
    const double ts = std::max(1, m_navigationController.tileSize());
    m_navigationController.originX() = x - width() / (2.0 * ts);
    m_navigationController.originY() = y - height() / (2.0 * ts);
    emit contentUpdated();
    update();
}

bool MapView::goToPreviousPosition()
{
    if (!m_navigationController.previousCenterValid()) return false;
    const int x = m_navigationController.previousCenterX(), y = m_navigationController.previousCenterY(),
              z = m_navigationController.previousCenterZ();
    centerOnPosition(x, y, z);
    return true;
}

bool MapView::jumpToItemOnMap(int serverId)
{
    if (!m_otbm || serverId <= 0) return false;
    const QVariantMap pos = m_otbm->findFirstItemOnMap(serverId);
    if (pos.isEmpty()) return false;
    centerOnPosition(pos.value(QStringLiteral("x")).toInt(), pos.value(QStringLiteral("y")).toInt(),
        pos.value(QStringLiteral("z")).toInt());
    return true;
}

void MapView::randomizeSelection()
{
    if (!m_otbm || !m_brushController.store() || !m_brushController.store()->hasData()
        || m_selectionController.selected().isEmpty())
        return;

    std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
    beginEditBatch();
    const bool savedBulk = m_brushController.bulkEdit();
    const bool savedFx = m_placeEffect;
    m_brushController.setBulkEdit(true);
    m_placeEffect = false;
    m_otbm->beginUndoGroup();
    for (quint64 key : m_selectionController.selected()) {

        if (selZ(key) != m_navigationController.floor()) continue;
        const int x = selX(key), y = selY(key);

        const QString bn = groundBrushNameAt(x, y);
        if (bn.isEmpty()) continue;
        const int id = m_brushController.store()->pickGroundItem(bn);
        if (id > 0) placeItemAt(x, y, id);
    }
    m_otbm->endUndoGroup();
    m_placeEffect = savedFx;
    m_brushController.setBulkEdit(savedBulk);
    endEditBatch();
    refreshAfterEdit(0);
}

QVariantMap MapView::aiSelectionContext() const
{
    QVariantMap result;
    result.insert(QStringLiteral("valid"), false);
    if (!m_otbm || !m_otbm->isLoaded()) {
        result.insert(QStringLiteral("error"), QStringLiteral("No map is loaded."));
        return result;
    }
    if (!m_brushController.store() || !m_brushController.store()->hasData()) {
        result.insert(QStringLiteral("error"), QStringLiteral("No brush data is loaded."));
        return result;
    }
    if (m_selectionController.selected().isEmpty()) {
        result.insert(QStringLiteral("error"), QStringLiteral("Select an area first."));
        return result;
    }
    if (m_selectionController.selected().size() > 1024) {
        result.insert(QStringLiteral("error"),
            QStringLiteral("The AI assistant supports at most 1024 selected tiles."));
        return result;
    }

    int minX = std::numeric_limits<int>::max();
    int minY = std::numeric_limits<int>::max();
    int maxX = std::numeric_limits<int>::min();
    int maxY = std::numeric_limits<int>::min();
    int selectedFloor = -1;
    for (quint64 key : m_selectionController.selected()) {
        if (selectedFloor < 0) selectedFloor = selZ(key);
        if (selZ(key) != selectedFloor) {
            result.insert(QStringLiteral("error"), QStringLiteral("Select tiles on one floor only."));
            return result;
        }
        minX = std::min(minX, selX(key));
        minY = std::min(minY, selY(key));
        maxX = std::max(maxX, selX(key));
        maxY = std::max(maxY, selY(key));
    }
    if (selectedFloor != m_navigationController.floor()) {
        result.insert(QStringLiteral("error"), QStringLiteral("The selection must be on the current floor."));
        return result;
    }

    QVariantList tiles;
    tiles.reserve(m_selectionController.selected().size());
    for (quint64 key : m_selectionController.selected()) {
        QVariantMap tile;
        const int x = selX(key), y = selY(key);
        tile.insert(QStringLiteral("x"), x - minX);
        tile.insert(QStringLiteral("y"), y - minY);
        const QString ground = groundBrushNameAt(x, y);
        tile.insert(QStringLiteral("ground"), ground.isEmpty() ? QStringLiteral("empty") : ground);
        tiles.append(tile);
    }

    result.insert(QStringLiteral("valid"), true);
    result.insert(QStringLiteral("originX"), minX);
    result.insert(QStringLiteral("originY"), minY);
    result.insert(QStringLiteral("floor"), selectedFloor);
    result.insert(QStringLiteral("width"), maxX - minX + 1);
    result.insert(QStringLiteral("height"), maxY - minY + 1);
    result.insert(QStringLiteral("selected_tiles"), tiles);
    result.insert(QStringLiteral("available_brushes"), m_brushController.store()->groundBrushNames());
    return result;
}

QVariantMap MapView::applyAiGroundPlan(const QVariantMap &plan, const QVariantMap &context)
{
    QVariantMap result;
    result.insert(QStringLiteral("success"), false);
    if (!m_otbm || !m_brushController.store()) {
        result.insert(QStringLiteral("error"), QStringLiteral("Map brushes are not available."));
        return result;
    }
    if (!context.value(QStringLiteral("valid")).toBool()) {
        result.insert(QStringLiteral("error"), QStringLiteral("The generation context is invalid."));
        return result;
    }

    const int originX = context.value(QStringLiteral("originX")).toInt();
    const int originY = context.value(QStringLiteral("originY")).toInt();
    const int floor = context.value(QStringLiteral("floor")).toInt();
    const QVariantList operations = plan.value(QStringLiteral("operations")).toList();
    if (operations.isEmpty()) {
        result.insert(QStringLiteral("error"), QStringLiteral("The AI plan contains no operations."));
        return result;
    }
    if (operations.size() > 1024) {
        result.insert(QStringLiteral("error"), QStringLiteral("The AI plan is too large."));
        return result;
    }

    struct Paint {
        int x;
        int y;
        QString brush;
    };

    std::vector<Paint> paints;
    paints.reserve(static_cast<size_t>(operations.size()));
    QSet<quint64> changed;
    for (const QVariant &operationValue : operations) {
        const QVariantMap operation = operationValue.toMap();
        const int x = originX + operation.value(QStringLiteral("x")).toInt();
        const int y = originY + operation.value(QStringLiteral("y")).toInt();
        const QString brush = operation.value(QStringLiteral("brush")).toString();
        if (!m_selectionController.selected().contains(selKey(x, y, floor))) {
            result.insert(QStringLiteral("error"),
                QStringLiteral("The AI plan tried to edit a tile outside the selection."));
            return result;
        }
        if (!m_brushController.store()->isGroundBrush(brush)) {
            result.insert(QStringLiteral("error"), QStringLiteral("Unknown ground brush: %1").arg(brush));
            return result;
        }
        paints.push_back({x, y, brush});
        changed.insert(selKey(x, y, floor));
    }

    std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
    beginEditBatch();
    const bool savedBulk = m_brushController.bulkEdit();
    const bool savedAuto = m_brushController.automagic();
    const bool savedFx = m_placeEffect;
    m_brushController.setBulkEdit(true);
    m_brushController.automagic() = false;
    m_placeEffect = false;
    m_otbm->beginUndoGroup();
    for (const Paint &paint : paints) {
        const int id = m_brushController.store()->pickGroundItem(paint.brush);
        if (id > 0) placeItemOnFloor(paint.x, paint.y, floor, id);
    }
    m_brushController.automagic() = true;
    for (quint64 key : changed) {
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) recomputeBordersAt(selX(key) + dx, selY(key) + dy);
    }
    m_otbm->endUndoGroup();
    m_placeEffect = savedFx;
    m_brushController.automagic() = savedAuto;
    m_brushController.setBulkEdit(savedBulk);
    endEditBatch();
    refreshAfterEdit(0);

    result.insert(QStringLiteral("success"), true);
    result.insert(QStringLiteral("count"), static_cast<int>(paints.size()));
    return result;
}

int MapView::countItemOnSelection(int serverId) const
{
    if (!m_otbm || m_selectionController.selected().isEmpty() || serverId <= 0) return 0;
    int n = 0;
    for (quint64 key : m_selectionController.selected()) {

        n += m_otbm->countItemsOnTile(selX(key), selY(key), selZ(key), serverId);
    }
    return n;
}

int MapView::removeItemOnSelection(int serverId)
{
    if (!m_otbm || m_selectionController.selected().isEmpty() || serverId <= 0) return 0;

    std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
    beginEditBatch();
    m_otbm->beginUndoGroup();
    const std::vector<uint16_t> ids{static_cast<uint16_t>(serverId)};
    int n = 0;
    for (quint64 key : m_selectionController.selected()) {
        const int x = selX(key), y = selY(key), z = selZ(key);
        const int c = m_otbm->removeItemsById(x, y, z, ids, /*deep=*/true);
        if (c > 0) {
            n += c;
            onTileEdited(x, y, z);
        }
    }
    m_otbm->endUndoGroup();
    endEditBatch();
    if (n > 0) refreshAfterEdit(0);
    return n;
}

int MapView::replaceItemsOnSelection(int fromId, int toId)
{
    if (!m_otbm || m_selectionController.selected().isEmpty() || fromId <= 0 || toId <= 0 || fromId == toId)
        return 0;

    std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
    ensureItemSprites(static_cast<uint16_t>(toId));
    beginEditBatch();
    m_otbm->beginUndoGroup();
    int n = 0;
    for (quint64 key : m_selectionController.selected()) {
        const int x = selX(key), y = selY(key), z = selZ(key);
        const int c
            = m_otbm->replaceItemsById(x, y, z, static_cast<uint16_t>(fromId), static_cast<uint16_t>(toId));
        if (c > 0) {
            n += c;
            onTileEdited(x, y, z);
        }
    }
    m_otbm->endUndoGroup();
    endEditBatch();
    if (n > 0) refreshAfterEdit(0);
    return n;
}

int MapView::replaceItemsBatchOnSelection(const QVariantList &rules)
{
    if (!m_otbm || m_selectionController.selected().isEmpty() || rules.isEmpty()) return 0;

    const QHash<uint16_t, uint16_t> replacements = replacementsFromRules(rules);
    if (replacements.isEmpty()) return 0;

    std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
    QSet<uint16_t> targetIds;
    for (auto it = replacements.cbegin(); it != replacements.cend(); ++it)
        targetIds.insert(it.value());
    for (uint16_t targetId : targetIds) ensureItemSprites(targetId);

    beginEditBatch();
    m_otbm->beginUndoGroup();
    int totalReplaced = 0;
    for (quint64 key : m_selectionController.selected()) {
        const int x = selX(key), y = selY(key), z = selZ(key);
        const int count = m_otbm->replaceItemsByMap(x, y, z, replacements);
        if (count > 0) {
            totalReplaced += count;
            onTileEdited(x, y, z);
        }
    }
    m_otbm->endUndoGroup();
    endEditBatch();
    if (totalReplaced > 0) refreshAfterEdit(0);
    return totalReplaced;
}

void MapView::startPasting()
{
    if (!m_otbm || m_selectionController.clipboard().empty()) return;
    {

        std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
        for (const ClipTile &ct : m_selectionController.clipboard())
            for (const OtbmMapItem &ci : ct.items) ensureItemSprites(ci.server_id);
    }
    m_selectionController.pasting() = true;
    setCursor(Qt::CrossCursor);
    emit pastingChanged();
    emit contentUpdated();
    update();
}

void MapView::cancelPasting()
{
    if (!m_selectionController.pasting()) return;
    m_selectionController.pasting() = false;
    setCursor((m_brushController.serverId() > 0 || m_editController.activeZone() != 0
                  || m_editController.eraseMode())
            ? Qt::CrossCursor
            : Qt::ArrowCursor);
    emit pastingChanged();
    emit contentUpdated();
    update();
}

void MapView::commitPasteAt(int px, int py)
{
    if (!m_otbm || m_selectionController.clipboard().empty()) return;

    for (const ClipTile &ct : m_selectionController.clipboard()) {
        const int targetZ = m_navigationController.floor() + ct.dz;
        if (targetZ < 0 || targetZ > 15) {
            emit operationWarning(
                QStringLiteral("Cannot paste: the multi-floor selection would extend outside floors 0-15."));
            return;
        }
    }

    std::lock_guard<std::recursive_mutex> dlk(m_dataMutex);
    beginEditBatch();
    const bool savedBulk = m_brushController.bulkEdit();
    const bool savedFx = m_placeEffect;
    m_brushController.setBulkEdit(true);
    m_placeEffect = false;
    m_otbm->beginUndoGroup();
    bool pastedSpawn = false;
    const bool keepHouses = m_selectionController.clipboardMap == m_otbm;
    for (const ClipTile &ct : m_selectionController.clipboard()) {
        const int tx = px + ct.dx, ty = py + ct.dy;

        const int tz = m_navigationController.floor() + ct.dz;

        assignHouseAt(tx, ty, tz, keepHouses ? ct.houseId : 0);
        for (const OtbmMapItem &ci : ct.items) placeItemOnFloor(tx, ty, tz, ci);
        addTileFlagsAt(tx, ty, tz, ct.flags);
        if (!ct.creature.isEmpty()) {
            m_otbm->setCreatureAt(tx, ty, tz, ct.creature, ct.spawntime, ct.npc, ct.direction);
            if (!ct.npc) m_otbm->setMonsterChoicesAt(tx, ty, tz, ct.monsterChoices);
            onTileEdited(tx, ty, tz);
        }
        if (!ct.zoneIds.empty() && m_otbm->setTileZoneIds(tx, ty, tz, ct.zoneIds)) onTileEdited(tx, ty, tz);
        if (ct.npcRadius > 0) m_otbm->setNpcSpawnAt(tx, ty, tz, ct.npcRadius);
        if (ct.spawnRadius > 0) {
            m_otbm->setSpawnAt(tx, ty, tz, ct.spawnRadius);
            onTileEdited(tx, ty, tz);
            pastedSpawn = true;
        }
    }
    if (pastedSpawn) invalidateSpawnIndex();
    m_otbm->endUndoGroup();
    m_brushController.setBulkEdit(savedBulk);
    m_placeEffect = savedFx;
    endEditBatch();
    refreshAfterEdit(0);
}
