
#include "mapview.h"
#include "mapview_p.h"
#include "../preview/ingamepreviewscene.h"

#include <QPainter>
#include <QMouseEvent>
#include <QHoverEvent>
#include <QWheelEvent>
#include <QCursor>
#include <QKeyEvent>
#include <QElapsedTimer>
#include <QTimer>
#include <QThread>
#include <QGuiApplication>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QMetaObject>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <vector>
#include <unordered_map>

int MapView::previewStepDurationAt(int x, int y, int z, int speed, bool diagonal) const
{
    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    int groundSpeed = 150;
    if (m_otbm && m_otb && m_dat) {
        if (const auto *tile = m_otbm->tileAt(x, y, z)) {
            for (const auto &item : tile->items) {
                const int cid = m_otb->clientIdForServerId(item.server_id);
                const auto *client = cid > 0 ? m_dat->itemByClientId(static_cast<uint16_t>(cid)) : nullptr;
                if (client && (item.is_ground || client->has(ClientProperty::Ground))) {
                    groundSpeed = client->ground_speed ? client->ground_speed : 150;
                    break;
                }
            }
        }
    }
    int interval = std::max(50, 1000 * groundSpeed / std::max(1, speed));
    const int version = m_dat ? m_dat->clientVersion() : 860;
    if (version <= 772) {
        // The reference client rounds cardinal motion to a 50ms server beat,
        // but computes diagonal input cooldown before that rounding.
        return diagonal ? std::clamp(groundSpeed * 3000 / std::max(1, speed), 1, 30000)
                        : std::clamp(((interval + 49) / 50) * 50, 50, 10000);
    }
    if (version >= 900) interval = ((interval + 49) / 50) * 50;
    return interval * (diagonal ? (version <= 810 ? 2 : 3) : 1);
}

int MapView::previewOutfitWalkPhases(int lookType) const
{
    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    const auto *outfit = m_dat ? m_dat->outfitByLookType(static_cast<uint16_t>(lookType)) : nullptr;
    if (!outfit) return 0;
    for (const auto &group : outfit->sprite_groups)
        if (group.type == 1) return std::max(0, int(group.frames));
    return std::max(0, int(outfit->frames) - 1);
}

QVector3D MapView::previewStepAt(int x, int y, int z, int dx, int dy) const
{
    if (!m_otbm || !m_otb || std::abs(dx) > 1 || std::abs(dy) > 1 || (dx == 0 && dy == 0))
        return QVector3D(x, y, -1);
    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    const int tx = x + dx, ty = y + dy;
    if (dx != 0 && dy != 0) {
        // Diagonal floor changes are not valid; do not cut blocked corners.
        return isPreviewWalkable(tx, ty, z) && isPreviewWalkable(x + dx, y, z)
               && isPreviewWalkable(x, y + dy, z) ? QVector3D(tx, ty, z) : QVector3D(tx, ty, -1);
    }
    // Resolve server floor-change metadata before testing entrance collision.
    const QVector3D transition = previewTransitionAt(tx, ty, z);
    if (transition.z() >= 0) return transition;
    if (isPreviewWalkable(tx, ty, z)) return QVector3D(tx, ty, z);
    auto hasElevation = [&](int px, int py, int pz) {
        if (!m_dat || pz < 0 || pz > 15) return false;
        const auto *tile = m_otbm->tileAt(px, py, pz);
        if (!tile) return false;
        int count = 0;
        for (const auto &item : tile->items) {
            const int cid = m_otb->clientIdForServerId(item.server_id);
            const auto *client = cid > 0 ? m_dat->itemByClientId(static_cast<uint16_t>(cid)) : nullptr;
            if (client && client->elevation > 0) ++count;
        }
        return count >= 3;
    };
    // OTClient counts elevated objects, rather than summing their pixel heights.
    if (z > 0 && hasElevation(x, y, z) && isPreviewWalkable(tx, ty, z - 1))
        return QVector3D(tx, ty, z - 1);
    if (z < 15 && hasElevation(tx, ty, z + 1) && isPreviewWalkable(tx, ty, z + 1))
        return QVector3D(tx, ty, z + 1);
    return QVector3D(tx, ty, -1);
}

QVector3D MapView::previewTransitionAt(int x, int y, int z, bool useItem) const
{
    if (!m_otbm || !m_otb || z < 0 || z > 15) return QVector3D(x, y, -1);
    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    auto flagsAt = [&](int tx, int ty, int tz) {
        uint32_t flags = 0;
        const auto *tile = m_otbm->tileAt(tx, ty, tz);
        if (tile) for (const auto &item : tile->items)
            flags |= m_otb->floorChangeFlagsForServerId(item.server_id);
        return flags;
    };
    const uint32_t flags = flagsAt(x, y, z);
    constexpr uint32_t down = 1u << 8, north = 1u << 9, east = 1u << 10,
                       south = 1u << 11, west = 1u << 12, southAlt = 1u << 13, eastAlt = 1u << 14;
    bool ladder = false;
    if (const auto *tile = m_otbm->tileAt(x, y, z)) {
        for (const auto &item : tile->items) {
            const QString name = m_otb->nameForServerId(item.server_id);
            ladder |= name.contains(QStringLiteral("ladder"), Qt::CaseInsensitive);
        }
    }
    if (!useItem && ladder && !(flags & down))
        return QVector3D(x, y, -1);
    if (!(flags & (down | north | east | south | west | southAlt | eastAlt)) && !(useItem && ladder))
        return QVector3D(x, y, -1);
    int tz = z + ((flags & down) ? 1 : -1);
    if (tz < 0 || tz > 15) return QVector3D(x, y, -1);
    const uint32_t directions = (flags & down) ? flagsAt(x, y, tz) : flags;
    const int sign = (flags & down) ? -1 : 1;
    int tx = x + sign * ((directions & east ? 1 : 0) - (directions & west ? 1 : 0));
    int ty = y + sign * ((directions & south ? 1 : 0) - (directions & north ? 1 : 0));
    if (directions & southAlt) ty += sign * 2;
    if (directions & eastAlt) tx += sign * 2;
    if (flags & down) {
        if (flagsAt(x, y - 1, tz) & southAlt) ty = y - 2;
        else if (flagsAt(x - 1, y, tz) & eastAlt) tx = x - 2;
    }
    // Scripted ladder actions conventionally land one tile south upstairs.
    if (ladder && !(flags & (down | north | east | south | west | southAlt | eastAlt))) ++ty;
    return isPreviewWalkable(tx, ty, tz) ? QVector3D(tx, ty, tz) : QVector3D(x, y, -1);
}

bool MapView::isPreviewWalkable(int x, int y, int z) const
{
    if (!m_otbm || !m_otb || z < 0 || z > 15) return false;
    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    const OtbmTile *tile = m_otbm->tileAt(x, y, z);
    if (!tile) return false;

    bool hasGround = false;
    for (const OtbmMapItem &item : tile->items) {
        hasGround = hasGround || item.is_ground
                    || m_otb->isClientGroundForServerId(item.server_id);
        // Manual walking follows OTClient's Tile::isWalkable semantics.
        // BlockPathfinder affects automatic path finding, not direct steps.
        if (m_otb->isClientUnpassableForServerId(item.server_id)) return false;
    }
    // Creatures occupy the tile in the offline simulation just like in-game.
    return hasGround && tile->creature_name.isEmpty();
}

QVector3D MapView::previewWalkablePositionAt(int x, int y, int preferredZ) const
{
    preferredZ = qBound(0, preferredZ, 15);
    const int bottom = preferredZ <= 7 ? 7 : qMin(15, preferredZ + 2);
    const int top = preferredZ <= 7 ? 0 : qMax(8, preferredZ - 2);

    auto positionOnFloor = [=](int z) {
        // Floors are drawn diagonally by (z - cameraZ) tiles. Therefore the
        // map coordinate visible at the camera center changes by the inverse
        // offset when a lower or higher floor is selected.
        const int offset = preferredZ - z;
        return QPoint(x + offset, y + offset);
    };

    for (int z = preferredZ; z <= bottom; ++z) {
        const QPoint position = positionOnFloor(z);
        if (isPreviewWalkable(position.x(), position.y(), z))
            return QVector3D(position.x(), position.y(), z);
    }
    for (int z = preferredZ - 1; z >= top; --z) {
        const QPoint position = positionOnFloor(z);
        if (isPreviewWalkable(position.x(), position.y(), z))
            return QVector3D(position.x(), position.y(), z);
    }
    return QVector3D(x, y, -1);
}

QString MapView::previewBlockReasonAt(int x, int y, int z) const
{
    if (!m_otbm || !m_otb) return QStringLiteral("Map data unavailable");
    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    const OtbmTile *tile = m_otbm->tileAt(x, y, z);
    if (!tile) return QStringLiteral("No tile at %1, %2, %3").arg(x).arg(y).arg(z);

    bool hasGround = false;
    for (const OtbmMapItem &item : tile->items) {
        hasGround = hasGround || item.is_ground
                    || m_otb->isClientGroundForServerId(item.server_id);
        if (m_otb->isClientUnpassableForServerId(item.server_id)) {
            const QString name = m_otb->nameForServerId(item.server_id);
            return QStringLiteral("Blocked by %1 (server ID %2)")
                .arg(name.isEmpty() ? QStringLiteral("item") : name)
                .arg(item.server_id);
        }
    }
    if (!hasGround) return QStringLiteral("Tile has no ground at z=%1").arg(z);
    if (!tile->creature_name.isEmpty())
        return QStringLiteral("Creature occupies the target tile");
    return QString();
}

int MapView::previewFirstVisibleFloor(int x, int y, int z) const
{
    z = qBound(0, z, 15);
    if (!m_otbm || !m_otb || !m_dat) return z <= 7 ? 0 : qMax(8, z - 2);

    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);

    auto clientItem = [this](const OtbmMapItem &item) -> const ClientItem * {
        const int clientId = m_otb->clientIdForServerId(item.server_id);
        return clientId > 0
            ? m_dat->itemByClientId(static_cast<uint16_t>(clientId))
            : nullptr;
    };
    auto isLookPossible = [&](int tx, int ty, int tz) {
        const OtbmTile *tile = m_otbm->tileAt(tx, ty, tz);
        if (!tile) return false;
        for (const OtbmMapItem &item : tile->items) {
            const ClientItem *client = clientItem(item);
            if (client && client->has(ClientProperty::MissileBlock)) return false;
        }
        return true;
    };
    auto limitsFloorView = [&](int tx, int ty, int tz, bool freeView) {
        const OtbmTile *tile = m_otbm->tileAt(tx, ty, tz);
        if (!tile || tile->items.empty()) return false;

        // OTClient checks the first thing on a tile. OTBM stores the ground or
        // bottom-order item first, which is also the order used by our renderer.
        const ClientItem *first = clientItem(tile->items.front());
        if (!first || first->has(ClientProperty::AlwaysVisible)) return false;
        if (freeView)
            return first->has(ClientProperty::Ground) || first->has(ClientProperty::Bottom);
        return first->has(ClientProperty::Ground) || (first->has(ClientProperty::Bottom) && first->has(ClientProperty::MissileBlock));
    };

    int firstFloor = z > 7 ? qMax(z - 2, 8) : 0;
    for (int dx = -1; dx <= 1 && firstFloor < z; ++dx) {
        for (int dy = -1; dy <= 1 && firstFloor < z; ++dy) {
            const int px = x + dx;
            const int py = y + dy;
            const bool lookPossible = isLookPossible(px, py, z);
            if (!(dx == 0 && dy == 0)
                && (std::abs(dx) == std::abs(dy) || !lookPossible)) {
                continue;
            }

            int upperZ = z;
            int coveredX = px;
            int coveredY = py;
            int coveredZ = z;
            while (upperZ > firstFloor && coveredZ > 0) {
                --upperZ;
                ++coveredX;
                ++coveredY;
                --coveredZ;

                if (limitsFloorView(px, py, upperZ, !lookPossible)) {
                    firstFloor = upperZ + 1;
                    break;
                }
                if (limitsFloorView(coveredX, coveredY, coveredZ, lookPossible)) {
                    firstFloor = coveredZ + 1;
                    break;
                }
            }
        }
    }
    return qBound(0, firstFloor, 15);
}

// Value-only input, captured on the owner thread. Pool threads must not read
// live map readers or Qt item models, including the XML-backed item names.
struct MapView::QuerySnapshot
{
    struct ItemInfo {
        QString name;
        int clientId = 0;
        int group = 0;
        int row = -1;
        bool stackable = false;
    };
    std::vector<OtbmTile> tiles;
    std::vector<ItemInfo> items;
    QVariantMap header;

    int clientIdForServerId(int id) const { return items[id].clientId; }
    int groupForServerId(int id) const { return items[id].group; }
    int rowForServerId(int id) const { return items[id].row; }
    const QString &nameForServerId(int id) const { return items[id].name; }
};

std::shared_ptr<const MapView::QuerySnapshot> MapView::captureQuerySnapshot(bool selectionOnly) const
{
    Q_ASSERT(QThread::currentThread() == thread());
    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    if (!m_otbm || !m_otb) return {};
    auto snapshot = std::make_shared<QuerySnapshot>();
    snapshot->header = m_otbm->header();
    const auto &tiles = m_otbm->tiles();
    snapshot->tiles.reserve(selectionOnly
        ? std::min(tiles.size(), static_cast<size_t>(m_selectionController.selected().size()))
        : tiles.size());
    for (const OtbmTile &tile : tiles) {
        if (!selectionOnly || m_selectionController.selected().contains(selKey(tile.x, tile.y, tile.z)))
            snapshot->tiles.push_back(tile);
    }
    if (!snapshot->tiles.empty()) {
        snapshot->items.resize(65536);
        for (int id = 0; id < 65536; ++id) {
            auto &item = snapshot->items[id];
            item.clientId = m_otb->clientIdForServerId(id);
            item.group = m_otb->groupForServerId(id);
            item.row = m_otb->rowForServerId(id);
            item.name = m_otb->nameForServerId(id);
            const auto *client = m_dat && item.clientId > 0
                ? m_dat->itemByClientId(static_cast<uint16_t>(item.clientId)) : nullptr;
            item.stackable = client && client->has(ClientProperty::Stackable);
        }
    }
    return snapshot;
}

QVariantMap MapView::searchItems(const QString &type, bool selectionOnly) const
{
    const auto snapshot = captureQuerySnapshot(selectionOnly);
    return queryItems(snapshot.get(), type, 0, 10000);
}

QVariantMap MapView::findItemLocations(int itemId, bool clientId) const
{
    const auto snapshot = captureQuerySnapshot(false);
    return queryItems(snapshot.get(), clientId ? QStringLiteral("client") : QStringLiteral("server"),
                      itemId, 500);
}

QVariantMap MapView::queryItems(const QuerySnapshot *snapshot, const QString &type,
                              int itemId, int resultLimit) const
{
    QVariantMap output;
    QVariantList results;
    const QString normalized = type.trimmed().toLower();
    const bool byServerId = normalized == QLatin1String("server");
    const bool byClientId = normalized == QLatin1String("client");
    if (!snapshot || ((byServerId || byClientId) && (itemId <= 0 || itemId > 65535))) {
        output.insert(QStringLiteral("results"), results);
        output.insert(QStringLiteral("total"), 0);
        output.insert(QStringLiteral("truncated"), false);
        return output;
    }

    int total = 0;

    // QVariant maps/lists share their storage: a nested container can appear as
    // both a match and a parent's content without copying its whole subtree.
    std::function<QVariantMap(const OtbmMapItem &, const OtbmTile &, int,
                              const QString &, bool)> visit;
    visit = [&](const OtbmMapItem &item, const OtbmTile &tile, int depth,
                const QString &containerPath, bool includeContents) -> QVariantMap {
        if (m_queryCancel.load(std::memory_order_relaxed)) return {};
        QStringList matches;
        const int group = snapshot->groupForServerId(item.server_id);
        const bool hasUnique = item.uniqueId() != 0;
        const bool hasAction = item.actionId() != 0;
        const bool isContainer =
            group == static_cast<int>(OtbItemGroup::Container) || item.children() != nullptr;
        const bool hasText = item.extra
                             && (!item.extra->text.isEmpty()
                                 || !item.extra->description.isEmpty());
        const bool isWritable =
            group == static_cast<int>(OtbItemGroup::Writeable) || hasText;

        if (hasUnique) matches.append(QStringLiteral("Unique ID"));
        if (hasAction) matches.append(QStringLiteral("Action ID"));
        if (isContainer) matches.append(QStringLiteral("Container"));
        if (isWritable) matches.append(QStringLiteral("Writable"));

        const bool match =
            (normalized == QLatin1String("unique") && hasUnique)
            || (normalized == QLatin1String("action") && hasAction)
            || (normalized == QLatin1String("container") && isContainer)
            || (normalized == QLatin1String("writable") && isWritable)
            || (normalized == QLatin1String("everything") && !matches.isEmpty())
            || (byServerId && item.server_id == itemId)
            || (byClientId && snapshot->clientIdForServerId(item.server_id) == itemId);

        const int resultIndex = match && results.size() < resultLimit ? results.size() : -1;
        if (match) ++total;
        // Reserve the slot before visiting children to preserve map/stack order.
        if (resultIndex >= 0) results.append(QVariantMap{});
        const bool describe = includeContents || resultIndex >= 0;
        QVariantMap result;
        if (describe) {
            result.insert(QStringLiteral("x"), tile.x);
            result.insert(QStringLiteral("y"), tile.y);
            result.insert(QStringLiteral("z"), tile.z);
            result.insert(QStringLiteral("serverId"), item.server_id);
            result.insert(QStringLiteral("clientId"),
                          snapshot->clientIdForServerId(item.server_id));
            result.insert(QStringLiteral("name"),
                          snapshot->nameForServerId(item.server_id));
            result.insert(QStringLiteral("kind"), matches.join(QStringLiteral(", ")));
            result.insert(QStringLiteral("actionId"), item.actionId());
            result.insert(QStringLiteral("uniqueId"), item.uniqueId());
            result.insert(QStringLiteral("text"),
                          item.extra ? item.extra->text : QString());
            result.insert(QStringLiteral("depth"), depth);
            result.insert(QStringLiteral("containerPath"), containerPath);
            result.insert(QStringLiteral("childCount"),
                          item.children() ? static_cast<int>(item.children()->size()) : 0);
            result.insert(QStringLiteral("isContainer"), isContainer);
            result.insert(QStringLiteral("count"), item.count);
            result.insert(QStringLiteral("stackable"), snapshot->items[item.server_id].stackable);
        }

        QVariantList contents;
        if (item.children()) {
            const QString name = snapshot->nameForServerId(item.server_id);
            const QString label = name.isEmpty() ? QStringLiteral("Container %1").arg(item.server_id) : name;
            const QString nextPath = containerPath.isEmpty()
                ? label : containerPath + QStringLiteral(" > ") + label;
            if (describe) contents.reserve(static_cast<qsizetype>(item.children()->size()));
            for (const OtbmMapItem &child : *item.children()) {
                if (m_queryCancel.load(std::memory_order_relaxed)) break;
                const QVariantMap childResult = visit(child, tile, depth + 1, nextPath, describe);
                if (describe) contents.append(childResult);
            }
        }
        if (describe && isContainer) result.insert(QStringLiteral("contents"), contents);
        if (resultIndex >= 0) results[resultIndex] = result;
        return result;
    };

    const qsizetype searchTileTotal = static_cast<qsizetype>(snapshot->tiles.size());
    qsizetype searchTileNumber = 0;
    for (const OtbmTile &tile : snapshot->tiles) {
        if (m_queryCancel.load(std::memory_order_relaxed)) {
            output.insert(QStringLiteral("cancelled"), true);
            break;
        }
        if ((++searchTileNumber & 0x7ff) == 0 && searchTileTotal > 0) {
            m_queryProgress.store(
                static_cast<int>((searchTileNumber * 100) / searchTileTotal),
                std::memory_order_relaxed);
            QMetaObject::invokeMethod(const_cast<MapView *>(this),
                                      &MapView::queryProgressChanged,
                                      Qt::QueuedConnection);
        }
        for (const OtbmMapItem &item : tile.items) {
            if (m_queryCancel.load(std::memory_order_relaxed)) break;
            visit(item, tile, 0, QString(), false);
        }
    }

    if (m_queryCancel.load(std::memory_order_relaxed))
        output.insert(QStringLiteral("cancelled"), true);
    output.insert(QStringLiteral("results"), results);
    output.insert(QStringLiteral("total"), total);
    output.insert(QStringLiteral("truncated"), total > results.size());
    return output;
}

QVariantMap MapView::analyzeMap() const
{
    const auto snapshot = captureQuerySnapshot(false);
    return analyzeMap(snapshot.get());
}

QVariantMap MapView::analyzeMap(const QuerySnapshot *snapshot) const
{
    QVariantMap output;
    QVariantList usage;
    QVariantList problems;
    QVariantList floors;
    if (!snapshot) {
        output.insert(QStringLiteral("usage"), usage);
        output.insert(QStringLiteral("problems"), problems);
        output.insert(QStringLiteral("floors"), floors);
        return output;
    }

    constexpr int kProblemLimit = 2000;
    constexpr int kUsageLimit = 250;
    constexpr int kHeavyTileThreshold = 20;
    std::vector<quint64> counts(65536, 0);
    std::vector<int> firstX(65536, 0);
    std::vector<int> firstY(65536, 0);
    std::vector<int> firstZ(65536, 0);
    std::vector<bool> seen(65536, false);
    std::array<quint64, 16> floorTiles{};
    std::array<quint64, 16> floorItems{};
    struct UniqueOccurrence { int x; int y; int z; int serverId; };
    std::unordered_map<uint16_t, std::vector<UniqueOccurrence>> uniquePositions;
    int problemTotal = 0;
    int missingGround = 0;
    int unknownItems = 0;
    int duplicateUniqueIds = 0;
    int heavyTiles = 0;
    int creatureCount = 0;
    int spawnCount = 0;
    int houseTileCount = 0;
    int minX = std::numeric_limits<int>::max();
    int minY = std::numeric_limits<int>::max();
    int minZ = std::numeric_limits<int>::max();
    int maxX = std::numeric_limits<int>::min();
    int maxY = std::numeric_limits<int>::min();
    int maxZ = std::numeric_limits<int>::min();

    const auto addProblem = [&](const QString &type, const QString &message,
                                int x, int y, int z, int serverId = 0,
                                const QVariantList &positions = {}) {
        ++problemTotal;
        if (problems.size() >= kProblemLimit) return;
        QVariantMap problem;
        problem.insert(QStringLiteral("type"), type);
        problem.insert(QStringLiteral("message"), message);
        problem.insert(QStringLiteral("x"), x);
        problem.insert(QStringLiteral("y"), y);
        problem.insert(QStringLiteral("z"), z);
        problem.insert(QStringLiteral("serverId"), serverId);
        if (!positions.isEmpty())
            problem.insert(QStringLiteral("positions"), positions);
        problems.append(problem);
    };

    std::function<void(const OtbmMapItem &, const OtbmTile &)> visitItem;
    visitItem = [&](const OtbmMapItem &item, const OtbmTile &tile) {
        if (m_queryCancel.load(std::memory_order_relaxed)) return;
        const int sid = item.server_id;
        if (sid > 0) {
            ++counts[static_cast<size_t>(sid)];
            if (!seen[static_cast<size_t>(sid)]) {
                seen[static_cast<size_t>(sid)] = true;
                firstX[static_cast<size_t>(sid)] = tile.x;
                firstY[static_cast<size_t>(sid)] = tile.y;
                firstZ[static_cast<size_t>(sid)] = tile.z;
            }
            if (snapshot->rowForServerId(sid) < 0) {
                ++unknownItems;
                addProblem(QStringLiteral("Unknown item"),
                           QStringLiteral("Unknown Server ID %1").arg(sid),
                           tile.x, tile.y, tile.z, sid);
            }
        }
        const uint16_t uid = item.uniqueId();
        if (uid != 0)
            uniquePositions[uid].push_back({tile.x, tile.y, tile.z, sid});
        if (item.children()) {
            for (const OtbmMapItem &child : *item.children()) {
                if (m_queryCancel.load(std::memory_order_relaxed)) break;
                visitItem(child, tile);
            }
        }
    };

    const qsizetype tileTotal = static_cast<qsizetype>(snapshot->tiles.size());
    qsizetype tileNumber = 0;
    for (const OtbmTile &tile : snapshot->tiles) {
        if (m_queryCancel.load(std::memory_order_relaxed)) {
            output.insert(QStringLiteral("cancelled"), true);
            return output;
        }
        if ((++tileNumber & 0x7ff) == 0 && tileTotal > 0) {
            m_queryProgress.store(static_cast<int>((tileNumber * 100) / tileTotal),
                                  std::memory_order_relaxed);
            QMetaObject::invokeMethod(const_cast<MapView *>(this),
                                      &MapView::queryProgressChanged,
                                      Qt::QueuedConnection);
        }
        minX = std::min(minX, static_cast<int>(tile.x));
        minY = std::min(minY, static_cast<int>(tile.y));
        minZ = std::min(minZ, static_cast<int>(tile.z));
        maxX = std::max(maxX, static_cast<int>(tile.x));
        maxY = std::max(maxY, static_cast<int>(tile.y));
        maxZ = std::max(maxZ, static_cast<int>(tile.z));
        if (tile.z < floorTiles.size()) {
            ++floorTiles[tile.z];
            floorItems[tile.z] += tile.items.size();
        }
        if (!tile.creature_name.isEmpty()) ++creatureCount;
        if (tile.spawn_radius > 0) ++spawnCount;
        if (tile.is_house || tile.house_id > 0) ++houseTileCount;

        const bool hasGround = !tile.items.empty()
            && snapshot->groupForServerId(tile.items.front().server_id)
                   == static_cast<int>(OtbItemGroup::Ground);
        if (!hasGround) {
            ++missingGround;
            addProblem(QStringLiteral("Missing ground"),
                       QStringLiteral("Tile has no ground item"),
                       tile.x, tile.y, tile.z);
        }
        if (static_cast<int>(tile.items.size()) >= kHeavyTileThreshold) {
            ++heavyTiles;
            addProblem(QStringLiteral("Heavy tile"),
                       QStringLiteral("Tile contains %1 top-level items")
                           .arg(tile.items.size()),
                       tile.x, tile.y, tile.z);
        }
        for (const OtbmMapItem &item : tile.items) {
            if (m_queryCancel.load(std::memory_order_relaxed)) break;
            visitItem(item, tile);
        }
    }

    if (m_queryCancel.load(std::memory_order_relaxed))
        return {{QStringLiteral("cancelled"), true}};
    QVector<int> duplicateIds;
    duplicateIds.reserve(static_cast<qsizetype>(uniquePositions.size()));
    for (const auto &[uid, occurrences] : uniquePositions)
        if (occurrences.size() > 1) duplicateIds.append(uid);
    std::sort(duplicateIds.begin(), duplicateIds.end());
    for (int uid : duplicateIds) {
        if (m_queryCancel.load(std::memory_order_relaxed))
            return {{QStringLiteral("cancelled"), true}};
        const auto &occurrences = uniquePositions[static_cast<uint16_t>(uid)];
        QVariantList positions;
        positions.reserve(static_cast<qsizetype>(occurrences.size()));
        for (const UniqueOccurrence &occurrence : occurrences) {
            if (m_queryCancel.load(std::memory_order_relaxed))
                return {{QStringLiteral("cancelled"), true}};
            positions.append(QVariantMap{{QStringLiteral("x"), occurrence.x},
                                         {QStringLiteral("y"), occurrence.y},
                                         {QStringLiteral("z"), occurrence.z},
                                         {QStringLiteral("serverId"), occurrence.serverId}});
        }
        ++duplicateUniqueIds;
        const UniqueOccurrence &first = occurrences.front();
        addProblem(QStringLiteral("Duplicate UID"),
                   QStringLiteral("Unique ID %1 is used %2 times")
                       .arg(uid).arg(occurrences.size()),
                   first.x, first.y, first.z, first.serverId, positions);
    }

    QVector<int> ids;
    for (int sid = 1; sid < static_cast<int>(counts.size()); ++sid)
        if (counts[static_cast<size_t>(sid)] > 0) ids.append(sid);
    std::sort(ids.begin(), ids.end(), [&](int left, int right) {
        const quint64 a = counts[static_cast<size_t>(left)];
        const quint64 b = counts[static_cast<size_t>(right)];
        return a == b ? left < right : a > b;
    });
    const int uniqueItemTypes = ids.size();
    if (ids.size() > kUsageLimit) ids.resize(kUsageLimit);
    for (int sid : ids) {
        QVariantMap row;
        row.insert(QStringLiteral("serverId"), sid);
        row.insert(QStringLiteral("clientId"), snapshot->clientIdForServerId(sid));
        row.insert(QStringLiteral("name"), snapshot->nameForServerId(sid));
        row.insert(QStringLiteral("count"),
                   QVariant::fromValue<qulonglong>(counts[static_cast<size_t>(sid)]));
        row.insert(QStringLiteral("x"), firstX[static_cast<size_t>(sid)]);
        row.insert(QStringLiteral("y"), firstY[static_cast<size_t>(sid)]);
        row.insert(QStringLiteral("z"), firstZ[static_cast<size_t>(sid)]);
        usage.append(row);
    }
    for (int z = 0; z < static_cast<int>(floorTiles.size()); ++z) {
        if (floorTiles[static_cast<size_t>(z)] == 0) continue;
        QVariantMap floor;
        floor.insert(QStringLiteral("z"), z);
        floor.insert(QStringLiteral("tiles"),
                     QVariant::fromValue<qulonglong>(floorTiles[static_cast<size_t>(z)]));
        floor.insert(QStringLiteral("items"),
                     QVariant::fromValue<qulonglong>(floorItems[static_cast<size_t>(z)]));
        floors.append(floor);
    }

    const bool empty = snapshot->tiles.empty();
    QVariantMap summary = snapshot->header;
    summary.insert(QStringLiteral("uniqueItemTypes"), uniqueItemTypes);
    summary.insert(QStringLiteral("creatureCount"), creatureCount);
    summary.insert(QStringLiteral("spawnCount"), spawnCount);
    summary.insert(QStringLiteral("houseTileCount"), houseTileCount);
    summary.insert(QStringLiteral("missingGround"), missingGround);
    summary.insert(QStringLiteral("unknownItems"), unknownItems);
    summary.insert(QStringLiteral("duplicateUniqueIds"), duplicateUniqueIds);
    summary.insert(QStringLiteral("heavyTiles"), heavyTiles);
    summary.insert(QStringLiteral("minX"), empty ? 0 : minX);
    summary.insert(QStringLiteral("minY"), empty ? 0 : minY);
    summary.insert(QStringLiteral("minZ"), empty ? 0 : minZ);
    summary.insert(QStringLiteral("maxX"), empty ? 0 : maxX);
    summary.insert(QStringLiteral("maxY"), empty ? 0 : maxY);
    summary.insert(QStringLiteral("maxZ"), empty ? 0 : maxZ);
    output.insert(QStringLiteral("summary"), summary);
    output.insert(QStringLiteral("usage"), usage);
    output.insert(QStringLiteral("problems"), problems);
    output.insert(QStringLiteral("problemTotal"), problemTotal);
    output.insert(QStringLiteral("problemsTruncated"), problemTotal > problems.size());
    output.insert(QStringLiteral("floors"), floors);
    return output;
}

bool MapView::startItemSearch(const QString &type, bool selectionOnly)
{
    if (m_queryBusy || !m_otbm || !m_otb) return false;
    const auto snapshot = captureQuerySnapshot(selectionOnly);
    const quint64 generation = m_queryGeneration;
    m_queryCancel.store(false, std::memory_order_relaxed);
    m_queryProgress.store(0, std::memory_order_relaxed);
    m_queryBusy = true;
    emit queryBusyChanged();
    emit queryProgressChanged();
    m_queryFuture = QtConcurrent::run([this, snapshot, generation, type] {
        const QVariantMap result = queryItems(snapshot.get(), type, 0, 10000);
        QMetaObject::invokeMethod(this, [this, result, generation] {
            m_queryBusy = false;
            const bool current = generation == m_queryGeneration;
            if (current && !result.value(QStringLiteral("cancelled")).toBool())
                m_queryProgress.store(100, std::memory_order_relaxed);
            emit queryBusyChanged();
            emit queryProgressChanged();
            if (generation == m_queryGeneration) emit itemSearchFinished(result);
        }, Qt::QueuedConnection);
    });
    return true;
}

bool MapView::startItemLocationSearch(int itemId, bool clientId)
{
    if (m_queryBusy || !m_otbm || !m_otb || itemId <= 0 || itemId > 65535) return false;
    const auto snapshot = captureQuerySnapshot(false);
    const quint64 generation = m_queryGeneration;
    m_queryCancel.store(false, std::memory_order_relaxed);
    m_queryProgress.store(0, std::memory_order_relaxed);
    m_queryBusy = true;
    emit queryBusyChanged();
    emit queryProgressChanged();
    m_queryFuture = QtConcurrent::run([this, snapshot, generation, itemId, clientId] {
        const QVariantMap result = queryItems(snapshot.get(), clientId ? QStringLiteral("client") : QStringLiteral("server"), itemId, 500);
        QMetaObject::invokeMethod(this, [this, result, generation] {
            m_queryBusy = false;
            const bool current = generation == m_queryGeneration;
            if (current && !result.value(QStringLiteral("cancelled")).toBool())
                m_queryProgress.store(100, std::memory_order_relaxed);
            emit queryBusyChanged();
            emit queryProgressChanged();
            if (generation == m_queryGeneration) emit itemLocationSearchFinished(result);
        }, Qt::QueuedConnection);
    });
    return true;
}

bool MapView::startMapAnalysis()
{
    if (m_queryBusy || !m_otbm || !m_otb) return false;
    const auto snapshot = captureQuerySnapshot(false);
    const quint64 generation = m_queryGeneration;
    m_queryCancel.store(false, std::memory_order_relaxed);
    m_queryProgress.store(0, std::memory_order_relaxed);
    m_queryBusy = true;
    emit queryBusyChanged();
    emit queryProgressChanged();
    m_queryFuture = QtConcurrent::run([this, snapshot, generation] {
        const QVariantMap result = analyzeMap(snapshot.get());
        QMetaObject::invokeMethod(this, [this, result, generation] {
            m_queryBusy = false;
            const bool current = generation == m_queryGeneration;
            if (current && !result.value(QStringLiteral("cancelled")).toBool())
                m_queryProgress.store(100, std::memory_order_relaxed);
            emit queryBusyChanged();
            emit queryProgressChanged();
            if (generation == m_queryGeneration) emit mapAnalysisFinished(result);
        }, Qt::QueuedConnection);
    });
    return true;
}

void MapView::invalidateMapQuery()
{
    ++m_queryGeneration;
    cancelMapQuery();
}

void MapView::cancelMapQuery()
{
    if (m_queryBusy) m_queryCancel.store(true, std::memory_order_relaxed);
}

QVariantList MapView::mapOverlayData(bool includeTooltips,
                                     bool includeWaypoints, bool includeHouses,
                                     bool includeLightSources) const
{
    QVariantList output;
    if (!m_otbm || (!includeTooltips && !includeWaypoints && !includeHouses && !includeLightSources)) return output;

    const int tileSize = std::max(1, m_navigationController.tileSize());
    const int minX = static_cast<int>(std::floor(m_navigationController.originX())) - 1;
    const int minY = static_cast<int>(std::floor(m_navigationController.originY())) - 1;
    const int maxX = static_cast<int>(std::ceil(m_navigationController.originX() + width() / tileSize)) + 1;
    const int maxY = static_cast<int>(std::ceil(m_navigationController.originY() + height() / tileSize)) + 1;
    constexpr int kOverlayLimit = 512;

    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);

    if (includeWaypoints || includeTooltips) for (const OtbmWaypoint &waypoint : m_otbm->waypoints()) {
        if (waypoint.z != m_navigationController.floor() || waypoint.x < minX || waypoint.x > maxX
            || waypoint.y < minY || waypoint.y > maxY) {
            continue;
        }

        QVariantMap entry;
        entry.insert(QStringLiteral("kind"), QStringLiteral("waypoint"));
        entry.insert(QStringLiteral("x"), waypoint.x);
        entry.insert(QStringLiteral("y"), waypoint.y);
        entry.insert(QStringLiteral("name"), waypoint.name);
        entry.insert(QStringLiteral("text"),
                     includeTooltips
                         ? QStringLiteral("wp: %1").arg(waypoint.name)
                         : QString());
        output.append(entry);
        if (output.size() >= kOverlayLimit) return output;
    }

    if (includeHouses) {
        for (const OtbmHouse &house : m_otbm->houses()) {
            if ((house.entryX == 0 && house.entryY == 0 && house.entryZ == 0)
                || house.entryZ != m_navigationController.floor()
                || house.entryX < minX || house.entryX > maxX
                || house.entryY < minY || house.entryY > maxY) continue;
            output.append(QVariantMap{{QStringLiteral("kind"), QStringLiteral("house_exit")},
                                      {QStringLiteral("x"), house.entryX},
                                      {QStringLiteral("y"), house.entryY},
                                      {QStringLiteral("name"), house.name},
                                      {QStringLiteral("text"), QStringLiteral("EXIT")}});
            if (output.size() >= kOverlayLimit) return output;
        }
    }

    if (includeLightSources && m_otb && m_dat) {
        const int minChunkX = floorDiv(minX, kChunkTiles);
        const int minChunkY = floorDiv(minY, kChunkTiles);
        const int maxChunkX = floorDiv(maxX, kChunkTiles);
        const int maxChunkY = floorDiv(maxY, kChunkTiles);
        const auto &tileIndex = m_chunkStore.tiles();
        const auto floorIt = tileIndex.constFind(m_navigationController.floor());
        if (floorIt != tileIndex.cend()) {
            for (int chunkY = minChunkY; chunkY <= maxChunkY; ++chunkY) {
                for (int chunkX = minChunkX; chunkX <= maxChunkX; ++chunkX) {
                    const auto chunkIt = floorIt->constFind(chunkKey(chunkX, chunkY));
                    if (chunkIt == floorIt->cend()) continue;
                    for (const OtbmTile *tile : chunkIt.value()) {
                        if (!tile || tile->x < minX || tile->x > maxX
                            || tile->y < minY || tile->y > maxY) continue;
                        for (const OtbmMapItem &item : tile->items) {
                            const int clientId = m_otb->clientIdForServerId(item.server_id);
                            if (clientId <= 0) continue;
                            const ClientItem *client =
                                m_dat->itemByClientId(static_cast<uint16_t>(clientId));
                            if (!client || !client->has(ClientProperty::Light) || client->light_level == 0)
                                continue;
                            const int lightColor = client->light_color;
                            QVariantMap entry;
                            entry.insert(QStringLiteral("kind"), QStringLiteral("light_source"));
                            entry.insert(QStringLiteral("x"), tile->x);
                            entry.insert(QStringLiteral("y"), tile->y);
                            entry.insert(QStringLiteral("name"), QString());
                            entry.insert(QStringLiteral("text"), QString());
                            entry.insert(QStringLiteral("intensity"),
                                         static_cast<int>(client->light_level));
                            entry.insert(QStringLiteral("red"), ((lightColor / 36) % 6) * 51);
                            entry.insert(QStringLiteral("green"), ((lightColor / 6) % 6) * 51);
                            entry.insert(QStringLiteral("blue"), (lightColor % 6) * 51);
                            output.append(entry);
                            if (output.size() >= kOverlayLimit) return output;
                        }
                    }
                }
            }
        }
    }

    if (!includeTooltips) return output;

    const int minChunkX = floorDiv(minX, kChunkTiles);
    const int minChunkY = floorDiv(minY, kChunkTiles);
    const int maxChunkX = floorDiv(maxX, kChunkTiles);
    const int maxChunkY = floorDiv(maxY, kChunkTiles);
    const auto &tileIndex = m_chunkStore.tiles();
    const auto floorIt = tileIndex.constFind(m_navigationController.floor());
    if (floorIt == tileIndex.cend()) return output;

    for (int chunkY = minChunkY; chunkY <= maxChunkY; ++chunkY) {
        for (int chunkX = minChunkX; chunkX <= maxChunkX; ++chunkX) {
            const auto chunkIt = floorIt->constFind(chunkKey(chunkX, chunkY));
            if (chunkIt == floorIt->cend()) continue;

            for (const OtbmTile *tile : chunkIt.value()) {
                if (!tile || tile->x < minX || tile->x > maxX
                    || tile->y < minY || tile->y > maxY) {
                    continue;
                }

                QStringList itemTooltips;
                for (const OtbmMapItem &item : tile->items) {
                    const OtbmItemExtra *extra = item.extra.get();
                    const auto *children = item.children();
                    if (children && !children->empty()) {
                        QStringList lines;
                        lines.append(QStringLiteral("id: %1").arg(item.server_id));
                        if (item.actionId() > 0)
                            lines.append(QStringLiteral("aid: %1").arg(item.actionId()));
                        if (item.uniqueId() > 0)
                            lines.append(QStringLiteral("uid: %1").arg(item.uniqueId()));

                        QVariantList contents;
                        const int visibleItems = std::min<int>(
                            static_cast<int>(children->size()), 16);
                        for (int childIndex = 0; childIndex < visibleItems; ++childIndex) {
                            const OtbmMapItem &child = (*children)[static_cast<size_t>(childIndex)];
                            contents.append(itemContextInfo(child, childIndex,
                                                           tile->x, tile->y,
                                                           m_navigationController.floor()));
                        }

                        QVariantMap containerEntry;
                        containerEntry.insert(QStringLiteral("kind"), QStringLiteral("container"));
                        containerEntry.insert(QStringLiteral("x"), tile->x);
                        containerEntry.insert(QStringLiteral("y"), tile->y);
                        containerEntry.insert(QStringLiteral("name"),
                                              m_otb ? m_otb->nameForServerId(item.server_id)
                                                    : QString());
                        containerEntry.insert(QStringLiteral("text"), lines.join(QLatin1Char('\n')));
                        containerEntry.insert(QStringLiteral("items"), contents);
                        containerEntry.insert(QStringLiteral("itemCount"),
                                              static_cast<int>(children->size()));
                        output.append(containerEntry);
                        if (output.size() >= kOverlayLimit) return output;
                        continue;
                    }
                    const bool special =
                        item.actionId() > 0 || item.uniqueId() > 0 || item.depotId() > 0
                        || (extra && (extra->door_id > 0 || extra->tier > 0
                                      || extra->has_teleport || !extra->text.isEmpty()
                                      || !extra->description.isEmpty()));
                    if (!special) continue;

                    QStringList lines;
                    lines.append(QStringLiteral("id: %1").arg(item.server_id));
                    if (item.actionId() > 0)
                        lines.append(QStringLiteral("aid: %1").arg(item.actionId()));
                    if (item.uniqueId() > 0)
                        lines.append(QStringLiteral("uid: %1").arg(item.uniqueId()));
                    if (item.depotId() > 0)
                        lines.append(QStringLiteral("depot id: %1").arg(item.depotId()));
                    if (extra) {
                        if (extra->door_id > 0)
                            lines.append(QStringLiteral("door id: %1").arg(extra->door_id));
                        if (extra->tier > 0)
                            lines.append(QStringLiteral("tier: %1").arg(extra->tier));
                        if (!extra->text.isEmpty())
                            lines.append(QStringLiteral("text: %1").arg(extra->text.left(160)));
                        if (!extra->description.isEmpty())
                            lines.append(QStringLiteral("description: %1")
                                             .arg(extra->description.left(160)));
                        if (extra->has_teleport) {
                            lines.append(
                                QStringLiteral("destination: %1, %2, %3")
                                    .arg(extra->tele_x)
                                    .arg(extra->tele_y)
                                    .arg(extra->tele_z));
                        }
                    }
                    itemTooltips.append(lines.join(QLatin1Char('\n')));
                }

                if (itemTooltips.isEmpty()) continue;
                QVariantMap entry;
                entry.insert(QStringLiteral("kind"), QStringLiteral("tooltip"));
                entry.insert(QStringLiteral("x"), tile->x);
                entry.insert(QStringLiteral("y"), tile->y);
                entry.insert(QStringLiteral("name"), QString());
                entry.insert(QStringLiteral("text"),
                             itemTooltips.join(QStringLiteral("\n\n")));
                output.append(entry);
                if (output.size() >= kOverlayLimit) return output;
            }
        }
    }
    return output;
}

QVariantList MapView::previewMonsterLabels(int centerX, int centerY, int z, int columns, int rows) const
{
    QVariantList result;
    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    if (!m_otbm || !m_showCreatures || !m_creatureStore || !m_dat) return result;
    const int halfX = std::clamp(columns, 1, 512) / 2 + 2;
    const int halfY = std::clamp(rows, 1, 512) / 2 + 2;
    const auto floorIt = m_chunkStore.tiles().constFind(z);
    const auto previewFloor=m_luaPreviewChunks.constFind(z);
    if (floorIt == m_chunkStore.tiles().cend() && previewFloor==m_luaPreviewChunks.cend()) return result;
    for (int cy = floorDiv(centerY - halfY, kChunkTiles); cy <= floorDiv(centerY + halfY, kChunkTiles); ++cy)
        for (int cx = floorDiv(centerX - halfX, kChunkTiles); cx <= floorDiv(centerX + halfX, kChunkTiles); ++cx) {
            QVector<const OtbmTile*> visible;
            if(floorIt!=m_chunkStore.tiles().cend()){
                const auto chunk=floorIt->constFind(chunkKey(cx,cy));
                if(chunk!=floorIt->cend())for(const auto *tile:chunk.value())if(!m_luaPreviewTiles.contains(selKey(tile->x,tile->y,tile->z)))visible.append(tile);
            }
            if(previewFloor!=m_luaPreviewChunks.cend())for(auto k:previewFloor->value(chunkKey(cx,cy))){auto t=m_luaPreviewTiles.constFind(k);if(t!=m_luaPreviewTiles.cend())visible.append(&t.value());}
            for (const auto *tile : visible) {
                if (!tile || tile->creature_name.isEmpty()
                    || std::abs(tile->x - centerX) > halfX || std::abs(tile->y - centerY) > halfY) continue;
                const auto *creature = m_creatureStore->byName(tile->creature_name);
                if (!creature) continue;
                const auto *outfit = creature->lookType > 0
                    ? m_dat->outfitByLookType(static_cast<uint16_t>(creature->lookType))
                    : (m_otb && creature->lookItem > 0 ? m_dat->itemByClientId(static_cast<uint16_t>(m_otb->clientIdForServerId(creature->lookItem))) : nullptr);
                if (!outfit || outfit->sprite_ids.empty()) continue;
                int elevation = 0;
                if (m_otb) for (const auto &item : tile->items) {
                    const auto *client = m_dat->itemByClientId(static_cast<uint16_t>(m_otb->clientIdForServerId(item.server_id)));
                    if (client && client->has(ClientProperty::Elevation)) elevation += client->elevation;
                }
                static thread_local IngamePreviewScene information;
                const auto bitmap = information.nameBitmap(tile->creature_name.value(), tile->creature_is_npc);
                result.append(QVariantMap{{QStringLiteral("name"), tile->creature_name.value()},
                    {QStringLiteral("nameSource"), bitmap.value("nameSource")},
                    {QStringLiteral("nameWidth"), bitmap.value("nameWidth")},
                    {QStringLiteral("x"), tile->x}, {QStringLiteral("y"), tile->y},
                    {QStringLiteral("elevation"), elevation},
                    {QStringLiteral("npc"), tile->creature_is_npc}});
            }
        }
    return result;
}

QVariantList MapView::findNumberedZoneAreas(int id, bool selectionOnly) const
{
    std::lock_guard<std::recursive_mutex> lock(m_dataMutex);
    QVariantList results;
    if (m_otbm && id >= 0 && id <= 65535) {
        const auto appendAreas = [&](int zone, const QVariantList &areas) {
            const QString name = m_otbm->zoneDisplayName(zone);
            for (const auto &entry : areas) {
                auto area = entry.toMap();
                area.insert(QStringLiteral("name"), name);
                area.insert(QStringLiteral("z"), area.take(QStringLiteral("floor")));
                results.append(area);
            }
        };
        if (selectionOnly) {
            QMap<int, QMap<int, QRegion>> selectedZones;
            for (auto key : m_selectionController.selected()) {
                const auto *tile = m_otbm->tileAt(selX(key), selY(key), selZ(key));
                if (!tile) continue;
                for (auto zone : tile->zone_ids.values()) {
                    if (id == 0 || zone == id)
                        selectedZones[zone][tile->z] |= QRect(tile->x, tile->y, 1, 1);
                }
            }
            for (auto it = selectedZones.cbegin(); it != selectedZones.cend(); ++it)
                appendAreas(it.key(), OtbmReader::connectedZoneAreas(it.value()));
        } else if (id != 0) {
            appendAreas(id, m_otbm->zoneAreas(id));
        } else {
            for (const auto &zone : m_otbm->zoneIds())
                appendAreas(zone.toInt(), m_otbm->zoneAreas(zone.toInt()));
        }
    }
    return results;
}
