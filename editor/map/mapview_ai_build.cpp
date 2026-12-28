#include "aioperation.h"
#include "aishape.h"
#include "flooritems.h"
#include "mapview.h"
#include "mapview_p.h"

#include <algorithm>
#include <random>

namespace {
constexpr int kMaxProposalTiles = 40000;
constexpr int kMaxTileItems = 100;
constexpr int kMaxNotes = 20;
/** The furthest that stairs move whoever steps on them. */
constexpr int kLongestStairs = 2;

QString positionText(int x, int y, int z)
{
    return QStringLiteral("%1, %2, %3").arg(x).arg(y).arg(z);
}

void eraseItems(OtbmTile &tile, const std::function<bool(const OtbmMapItem &)> &matches)
{
    auto &items = tile.items;
    for (int i = static_cast<int>(items.size()) - 1; i >= 0; --i)
        if (matches(items[static_cast<size_t>(i)])) items.erase(items.begin() + i);
}

/** Names of the wall, carpet and table brushes on a tile, to tell whether its neighbours have to change. */
QStringList joiningBrushes(const BrushStore &store, const OtbmTile *tile)
{
    QStringList names;
    if (!tile) return names;
    for (const OtbmMapItem &item : tile->items) {
        const QString wall = store.wallBrushForServerId(item.server_id);
        const QString carpet = store.carpetBrushForServerId(item.server_id);
        const QString table = store.tableBrushForServerId(item.server_id);
        if (!wall.isEmpty()) names.append(QStringLiteral("wall ") + wall);
        if (!carpet.isEmpty()) names.append(QStringLiteral("carpet ") + carpet);
        if (!table.isEmpty()) names.append(QStringLiteral("table ") + table);
    }
    names.sort();
    return names;
}
}

const OtbmTile *MapView::aiDraftTileAt(const AiDraft &draft, int x, int y, int z) const
{
    const auto tile = draft.tiles.constFind(selKey(x, y, z));
    return tile != draft.tiles.cend() ? &*tile : m_otbm->tileAt(x, y, z);
}

OtbmTile *MapView::aiDraftTile(int x, int y, int z, AiDraft &draft, const AiLimits &limits) const
{
    const quint64 key = selKey(x, y, z);
    if (limits.selectionOnly && !inAiEditArea(x, y, z, limits.allFloors)) {
        draft.outside.insert(key);
        return nullptr;
    }
    const OtbmTile *current = m_otbm->tileAt(x, y, z);
    if (limits.protectContent && current && hasProtectedContent(*current)) {
        draft.protectedTiles.insert(key);
        return nullptr;
    }
    auto tile = draft.tiles.find(key);
    if (tile == draft.tiles.end()) {
        if (draft.tiles.size() >= kMaxProposalTiles) {
            draft.full = true;
            return nullptr;
        }
        OtbmTile copy = current ? *current : OtbmTile{};
        copy.x = static_cast<uint16_t>(x);
        copy.y = static_cast<uint16_t>(y);
        copy.z = static_cast<uint8_t>(z);
        tile = draft.tiles.insert(key, std::move(copy));
    }
    return &*tile;
}

QString MapView::prepareAiOperation(AiOperation &operation) const
{
    const BrushStore *store = m_brushController.store();
    const auto inClient = [this](int id) { return id > 0 && m_otb->clientIdForServerId(id) > 0; };
    const auto unknownBrush = [&](const char *kind) {
        return QStringLiteral("There is no %1 brush \"%2\" in this client, use list_brushes.")
            .arg(QLatin1String(kind), operation.brush);
    };
    if (operation.type == QLatin1String("add_wall"))
        return store && inClient(store->wallPoleItem(operation.brush)) ? QString() : unknownBrush("wall");
    if (operation.type == QLatin1String("add_carpet"))
        return store && store->isCarpetBrush(operation.brush) ? QString() : unknownBrush("carpet");
    if (operation.type == QLatin1String("add_table"))
        return store && store->isTableBrush(operation.brush) ? QString() : unknownBrush("table");
    if (operation.type == QLatin1String("add_doodad") || operation.type == QLatin1String("add_ramp"))
        return store && store->doodadVariantCount(operation.brush) > 0 ? QString() : unknownBrush("doodad");
    if (!operation.brush.isEmpty()) {
        if (store)
            for (const auto &[id, chance] : store->groundBrushItems(operation.brush)) {
                if (chance <= 0 || !inClient(id)) continue;
                operation.itemIds.append(static_cast<quint16>(id));
                operation.chances.append(chance);
            }
        return operation.itemIds.isEmpty() ? unknownBrush("ground") : QString();
    }
    if (operation.type == QLatin1String("remove_item")) return {};
    for (quint16 id : std::as_const(operation.itemIds)) {
        const bool ground = itemCategory(id) == 0;
        if (!inClient(id)) return QStringLiteral("Item %1 does not exist in this client.").arg(id);
        if (operation.listed && ground) operation.type = QStringLiteral("set_ground");
        if (operation.type == QLatin1String("set_ground") && !ground)
            return QStringLiteral("Item %1 is not a ground item, use add_item.").arg(id);
        if (operation.type == QLatin1String("add_item") && ground)
            return QStringLiteral("Item %1 is a ground item, use set_ground.").arg(id);
    }
    return {};
}

bool MapView::stageAiItem(OtbmTile &tile, int serverId, int count) const
{
    const auto id = static_cast<uint16_t>(serverId);
    if (m_otb->clientIdForServerId(id) <= 0) return true;
    OtbmMapItem item = m_otbm->makeItem(id);
    item.is_ground = itemCategory(id) == 0;
    if (count > 0 && item.has_subtype_attribute) item.count = static_cast<uint16_t>(count);
    const StackPosition position = stackPositionFor(&tile, id);
    if (position.replace)
        tile.items[static_cast<size_t>(position.index)] = std::move(item);
    else if (tile.items.size() >= kMaxTileItems)
        return false;
    else
        tile.items.insert(tile.items.begin() + position.index, std::move(item));
    return true;
}

QString MapView::stageAiOperation(const AiOperation &operation, AiDraft &draft, const AiLimits &limits) const
{
    if (operation.type == QLatin1String("add_ramp")) {
        stageAiRamp(operation, draft, limits);
        return {};
    }
    const BrushStore *store = m_brushController.store();
    const QRect mapArea(0, 0, std::max(1, m_otbm->width()), std::max(1, m_otbm->height()));
    QRandomGenerator &random = draft.random;
    std::discrete_distribution<int> pickItem(operation.chances.begin(), operation.chances.end());
    const bool editsBorders = store
        && std::any_of(operation.itemIds.begin(), operation.itemIds.end(),
            [store](quint16 id) { return store->isManagedBorderItem(id); });
    const bool editsPieces
        = store && std::any_of(operation.itemIds.begin(), operation.itemIds.end(), [store](quint16 id) {
              return store->isWallBrushItem(id) || store->isCarpetBrushItem(id)
                  || store->isTableBrushItem(id);
          });
    const FloorItems floorItems(*m_otb);
    const FloorItems::TileAt draftTile = [&](int x, int y, int z) { return aiDraftTileAt(draft, x, y, z); };
    /** Stairs and holes, and the tiles where they and ladders of the next floors lead. */
    const auto isWayBetweenFloors = [&](int x, int y, int z) {
        if (floorItems.tileFlags(draftTile(x, y, z))) return true;
        for (int fromZ : {z - 1, z + 1})
            for (int fromY = y - kLongestStairs; fromY <= y + kLongestStairs; ++fromY)
                for (int fromX = x - kLongestStairs; fromX <= x + kLongestStairs; ++fromX) {
                    if (fromZ < 0 || fromZ > 15) continue;
                    const auto to = floorItems.destination(draftTile, {fromX, fromY, fromZ}, true);
                    if (to && to->x == x && to->y == y && to->z == z) return true;
                }
        return false;
    };
    const auto isFree = [&](int x, int y, int z) {
        const OtbmTile *tile = aiDraftTileAt(draft, x, y, z);
        return isAiWalkable(tile) && !draft.marks.keepClear.contains(selKey(x, y, z))
            && !isWayBetweenFloors(x, y, z)
            && std::all_of(tile->items.begin(), tile->items.end(), [&](const OtbmMapItem &item) {
                   return itemCategory(item.server_id) == 0 || store->isManagedBorderItem(item.server_id);
               });
    };
    /** Puts a joining piece on a tile that has none of its brush and takes away pieces of other brushes. */
    const auto placePiece = [&](OtbmTile &tile, auto brushOf, int id) {
        bool present = false;
        eraseItems(tile, [&](const OtbmMapItem &item) {
            const QString brush = brushOf(item.server_id);
            present |= brush == operation.brush;
            return !brush.isEmpty() && brush != operation.brush;
        });
        return present || stageAiItem(tile, id, 0);
    };

    const auto blocksWalking = [this](int id) {
        return m_otb->isClientUnpassableForServerId(id) || m_otb->isUnpassableForServerId(id);
    };
    /** Things that would sink, unlike water plants. */
    const auto isLooseItem = [&](int id) {
        const ClientItem *item = m_dat->itemByClientId(static_cast<uint16_t>(m_otb->clientIdForServerId(id)));
        return blocksWalking(id) || (item && item->has(ClientProperty::Pickup));
    };
    /** Some brushes lack pieces for single tiles, so any piece marks the tile until its neighbours are known. */
    const auto placeholder = [](const QMap<QString, QVector<int>> &pieces) {
        return pieces.isEmpty() ? 0 : pieces.first().value(0);
    };

    const auto isOnGround = [&](const QStringList &brushes, int x, int y, int z) {
        if (brushes.isEmpty()) return true;
        const int ground = z < 16 ? groundServerIdAt(aiDraftTileAt(draft, x, y, z)) : 0;
        return store && ground > 0 && brushes.contains(store->groundBrushForServerId(ground));
    };
    const auto isAllowed = [&](int x, int y, int z) {
        for (int dy = -operation.inset; dy <= operation.inset; ++dy)
            for (int dx = -operation.inset; dx <= operation.inset; ++dx)
                if (!isOnGround(operation.on, x + dx, y + dy, z)
                    || !isOnGround(operation.above, x + dx, y + dy, z + 1))
                    return false;
        return true;
    };
    /** With an inset, a change must not move the edge that later tiles are measured from. */
    QSet<QPoint> allowed;
    if (operation.inset > 0)
        for (const QPoint &cell : operation.cells)
            if (isAllowed(cell.x(), cell.y(), operation.z)) allowed.insert(cell);
    const bool scattered = operation.chance < 100;
    const QVector<int> chances = scattered && operation.groves
        ? AiShape::groveChances(operation.cells, operation.chance, draft.groveSeed)
        : QVector<int>();

    for (qsizetype index = 0; index < operation.cells.size(); ++index) {
        const QPoint cell = operation.cells.at(index);
        const int x = cell.x(), y = cell.y(), z = operation.z;
        if (!mapArea.contains(cell))
            return QStringLiteral("The area leaves the map, which is %1 x %2 tiles.")
                .arg(m_otbm->width())
                .arg(m_otbm->height());
        if (scattered && random.bounded(100) >= chances.value(index, operation.chance)) continue;
        if (scattered && (draft.marks.keepClear.contains(selKey(x, y, z)) || isWayBetweenFloors(x, y, z)))
            continue;
        if (operation.inset > 0 ? !allowed.contains(cell) : !isAllowed(x, y, z)) continue;

        bool fits = true;
        if (operation.type == QLatin1String("add_doodad")) {
            const QVector<BrushStore::DoodadTile> pieces = operation.variant >= 0
                ? store->doodadVariantTiles(operation.brush, operation.variant)
                : store->pickDoodad(operation.brush, random);
            if (scattered && !std::all_of(pieces.begin(), pieces.end(), [&](const auto &piece) {
                    return isFree(x + piece.dx, y + piece.dy, z + piece.dz);
                }))
                continue;
            for (const BrushStore::DoodadTile &piece : pieces) {
                const int pieceZ = z + piece.dz;
                if (!mapArea.contains(x + piece.dx, y + piece.dy) || pieceZ < 0 || pieceZ > 15) continue;
                OtbmTile *tile = aiDraftTile(x + piece.dx, y + piece.dy, pieceZ, draft, limits);
                if (!tile) continue;
                for (int id : piece.items) fits &= stageAiItem(*tile, id, 0);
            }
        } else if (OtbmTile *tile = aiDraftTile(x, y, z, draft, limits)) {
            const quint64 key = selKey(x, y, z);
            if (operation.keepClear) draft.marks.keepClear.insert(key);
            if (editsBorders) draft.marks.borders.insert(key);
            if (editsPieces) draft.marks.pieces.insert(key);
            if (operation.type == QLatin1String("clear_tile")
                || operation.type == QLatin1String("clear_items")) {
                const bool keepGround = operation.type == QLatin1String("clear_items");
                eraseItems(*tile, [&](const OtbmMapItem &item) {
                    return !keepGround || itemCategory(item.server_id) != 0;
                });
                if (keepGround) draft.marks.cleared.insert(key);
                draft.marks.pieces.remove(key);
                draft.marks.doors.remove(key);
            } else if (operation.type == QLatin1String("remove_item")) {
                eraseItems(*tile,
                    [&](const OtbmMapItem &item) { return operation.itemIds.contains(item.server_id); });
            } else if (operation.type == QLatin1String("add_door")) {
                draft.marks.doors.insert(key, {operation.door, operation.open});
            } else if (operation.type == QLatin1String("add_wall")) {
                draft.marks.pieces.remove(key);
                draft.marks.doors.remove(key);
                fits = placePiece(
                    *tile, [store](int id) { return store->wallBrushForServerId(id); },
                    store->wallPoleItem(operation.brush));
            } else if (operation.type == QLatin1String("add_carpet")) {
                draft.marks.pieces.remove(key);
                fits = placePiece(
                    *tile, [store](int id) { return store->carpetBrushForServerId(id); },
                    placeholder(store->carpetBrushPieces(operation.brush)));
            } else if (operation.type == QLatin1String("add_table")) {
                draft.marks.pieces.remove(key);
                fits = placePiece(
                    *tile, [store](int id) { return store->tableBrushForServerId(id); },
                    placeholder(store->tableBrushPieces(operation.brush)));
            } else {
                if (operation.type == QLatin1String("set_ground")) {
                    if (operation.borders)
                        draft.marks.plain.remove(key);
                    else
                        draft.marks.plain.insert(key);
                } else if (const int ground = groundServerIdAt(tile);
                           ground > 0 && blocksWalking(ground) && isLooseItem(operation.itemIds.first())) {
                    draft.onImpassableGround.append(positionText(x, y, z));
                }
                fits = stageAiItem(*tile, operation.itemIds.at(pickItem(random)), operation.count);
            }
        }
        if (!fits)
            return QStringLiteral("Tile %1 would hold more than %2 items.")
                .arg(positionText(x, y, z))
                .arg(kMaxTileItems);
        if (draft.full)
            return QStringLiteral("A proposal can change at most %1 tiles.").arg(kMaxProposalTiles);
    }
    return {};
}

void MapView::stageAiRamp(const AiOperation &operation, AiDraft &draft, const AiLimits &limits) const
{
    struct Variant {
        QPoint ahead;
        QString direction;
        QVector<BrushStore::DoodadTile> pieces;
    };

    static const QVector<std::tuple<uint32_t, QPoint, QString>> kDirections{
        {FloorItems::North, QPoint(0, -1), QStringLiteral("north")},
        {FloorItems::East, QPoint(1, 0), QStringLiteral("east")},
        {FloorItems::South, QPoint(0, 1), QStringLiteral("south")},
        {FloorItems::West, QPoint(-1, 0), QStringLiteral("west")}};
    const BrushStore *store = m_brushController.store();
    const FloorItems floorItems(*m_otb);
    QVector<Variant> variants;
    for (int index = 0; index < store->doodadVariantCount(operation.brush); ++index) {
        const QVector<BrushStore::DoodadTile> pieces = store->doodadVariantTiles(operation.brush, index);
        uint32_t flags = 0;
        for (const BrushStore::DoodadTile &piece : pieces)
            if (!piece.dx && !piece.dy && !piece.dz)
                for (int id : piece.items) flags |= floorItems.stepFlags(id);
        for (const auto &[flag, ahead, direction] : kDirections)
            if (flags == flag && (operation.direction.isEmpty() || operation.direction == direction))
                variants.append({ahead, direction, pieces});
    }
    const QString place = operation.cells.isEmpty()
        ? QString()
        : positionText(operation.cells.first().x(), operation.cells.first().y(), operation.z);
    if (variants.isEmpty() || operation.z < 1) {
        draft.notes.append(QStringLiteral("No ramp near %1: brush \"%2\" has no ramp for that.")
                               .arg(place, operation.brush));
        return;
    }

    const int z = operation.z;
    const auto hasGround = [&](const QPoint &tile, int tileZ) {
        return groundServerIdAt(aiDraftTileAt(draft, tile.x(), tile.y(), tileZ)) > 0;
    };
    const auto isOpen = [&](const QPoint &position, int tileZ) {
        const OtbmTile *tile = aiDraftTileAt(draft, position.x(), position.y(), tileZ);
        return hasGround(position, tileZ) && !floorItems.tileFlags(tile)
            && std::none_of(tile->items.begin(), tile->items.end(), [&](const OtbmMapItem &item) {
                   const int id = item.server_id;
                   return !store->isManagedBorderItem(id)
                       && (store->isWallBrushItem(id) || m_otb->isClientUnpassableForServerId(id)
                           || m_otb->isUnpassableForServerId(id));
               });
    };
    const auto fits = [&](const QPoint &foot, const QPoint &ahead) {
        const QPoint back = foot - ahead, landing = foot + ahead;
        return isOpen(foot, z) && isOpen(back, z) && isOpen(back - ahead, z) && hasGround(landing, z)
            && !isOpen(landing, z) && !hasGround(foot, z - 1) && !hasGround(back, z - 1)
            && isOpen(landing, z - 1) && aiMayEdit(foot.x(), foot.y(), z, limits)
            && aiMayEdit(back.x(), back.y(), z, limits) && aiMayEdit(foot.x(), foot.y(), z - 1, limits);
    };
    QRect area;
    for (const QPoint &cell : operation.cells) area |= QRect(cell, QSize(1, 1));
    const Variant *best = nullptr;
    QPoint bestFoot;
    int bestDistance = 0;
    for (const QPoint &cell : operation.cells)
        for (const Variant &variant : std::as_const(variants)) {
            const int distance = (cell - area.center()).manhattanLength();
            if (best && distance >= bestDistance) continue;
            const QPoint across(std::abs(variant.ahead.y()), std::abs(variant.ahead.x()));
            bool allFit = true;
            for (int lane = 0; lane < operation.lanes && allFit; ++lane)
                allFit = fits(cell + across * lane, variant.ahead);
            if (!allFit) continue;
            best = &variant;
            bestFoot = cell;
            bestDistance = distance;
        }
    if (!best) {
        draft.notes.append(
            QStringLiteral("No place for a ramp of %1 lanes near %2. It needs three free tiles in a row on "
                           "z=%3 towards rock, free ground on top of that rock on z=%4, and nothing on z=%4 "
                           "above the ramp itself.")
                .arg(operation.lanes)
                .arg(place)
                .arg(z)
                .arg(z - 1));
        return;
    }

    const QPoint across(std::abs(best->ahead.y()), std::abs(best->ahead.x()));
    for (int lane = 0; lane < operation.lanes; ++lane) {
        const QPoint foot = bestFoot + across * lane;
        for (const BrushStore::DoodadTile &piece : best->pieces)
            if (OtbmTile *tile
                = aiDraftTile(foot.x() + piece.dx, foot.y() + piece.dy, z + piece.dz, draft, limits))
                for (int id : piece.items) stageAiItem(*tile, id, 0);
        for (int step = -2; step <= 0; ++step) {
            const QPoint below = foot + best->ahead * step, above = foot + best->ahead * (step + 2);
            draft.marks.keepClear.insert(selKey(below.x(), below.y(), z));
            draft.marks.keepClear.insert(selKey(above.x(), above.y(), z - 1));
        }
    }
    const QPoint start = bestFoot - best->ahead, end = bestFoot + best->ahead;
    draft.notes.append(QStringLiteral("Ramp %1 from %2 up to %3, %4 wide.")
                           .arg(best->direction, positionText(start.x(), start.y(), z),
                               positionText(end.x(), end.y(), z - 1))
                           .arg(operation.lanes));
}

void MapView::joinAiPieces(AiDraft &draft, const AiLimits &limits) const
{
    const BrushStore *store = m_brushController.store();
    if (!store) return;
    const QRect mapArea(0, 0, m_otbm->width(), m_otbm->height());
    QSet<quint64> candidates;
    for (const OtbmTile &tile : std::as_const(draft.tiles)) {
        if (joiningBrushes(*store, &tile) == joiningBrushes(*store, m_otbm->tileAt(tile.x, tile.y, tile.z)))
            continue;
        for (int y = tile.y - 1; y <= tile.y + 1; ++y)
            for (int x = tile.x - 1; x <= tile.x + 1; ++x)
                if (mapArea.contains(x, y)) candidates.insert(selKey(x, y, tile.z));
    }
    candidates.subtract(draft.marks.pieces);
    QMap<QString, QStringList> misfits;

    for (const quint64 key : std::as_const(candidates)) {
        const int x = selX(key), y = selY(key), z = selZ(key);
        const OtbmTile *tile = aiDraftTileAt(draft, x, y, z);
        if (!tile || !aiMayEdit(x, y, z, limits)) continue;
        for (size_t i = 0; i < tile->items.size(); ++i) {
            const int current = tile->items[i].server_id;
            const auto joins = [&](auto brushOf, const QString &brush) {
                return [&, brushOf, brush](int dx, int dy) {
                    const OtbmTile *next = aiDraftTileAt(draft, x + dx, y + dy, z);
                    return next
                        && std::any_of(next->items.begin(), next->items.end(),
                            [&](const OtbmMapItem &item) { return brushOf(item.server_id) == brush; });
                };
            };
            int fitting = 0;
            const QString wall = store->wallBrushForServerId(current);
            const QString carpet = store->carpetBrushForServerId(current);
            const QString table = store->tableBrushForServerId(current);
            if (!wall.isEmpty()) {
                const auto at = joins([store](int id) { return store->wallBrushForServerId(id); }, wall);
                fitting = store->computeWallItem(wall, at(0, -1), at(-1, 0), at(1, 0), at(0, 1), current);
                if (fitting != current && store->isDoorItem(current)) {
                    const int door = store->doorBrushItem(fitting, current);
                    if (door > 0) fitting = door;
                }
            } else if (!carpet.isEmpty()) {
                const auto at = joins([store](int id) { return store->carpetBrushForServerId(id); }, carpet);
                fitting = store->computeCarpetItem(carpet, at(-1, -1), at(0, -1), at(1, -1), at(-1, 0),
                    at(1, 0), at(-1, 1), at(0, 1), at(1, 1), current);
                if (fitting <= 0)
                    misfits[QStringLiteral("Carpet brush \"%1\" (pieces: %2)")
                                .arg(carpet, store->carpetBrushPieces(carpet).keys().join(QLatin1Char(' ')))]
                        .append(positionText(x, y, z));
            } else if (!table.isEmpty()) {
                const auto at = joins([store](int id) { return store->tableBrushForServerId(id); }, table);
                fitting = store->computeTableItem(table, at(0, -1), at(-1, 0), at(1, 0), at(0, 1), current);
                if (fitting <= 0)
                    misfits[QStringLiteral("Table brush \"%1\" (pieces: %2)")
                                .arg(table, store->tableBrushPieces(table).keys().join(QLatin1Char(' ')))]
                        .append(positionText(x, y, z));
            }
            if (fitting <= 0 || fitting == current || m_otb->clientIdForServerId(fitting) <= 0) continue;
            OtbmTile *changed = aiDraftTile(x, y, z, draft, limits);
            if (!changed) break;
            changed->items[i].server_id = static_cast<uint16_t>(fitting);
            tile = changed;
        }
    }
    for (auto misfit = misfits.cbegin(); misfit != misfits.cend(); ++misfit)
        draft.notes.append(QStringLiteral("%1 has no piece that fits its neighbours on %2 tiles, such as %3. "
                                          "Use another size, or pieces by item ID.")
                               .arg(misfit.key())
                               .arg(misfit->size())
                               .arg(misfit->first()));
}

void MapView::stageAiDoors(AiDraft &draft) const
{
    const BrushStore *store = m_brushController.store();
    for (auto door = draft.marks.doors.cbegin(); store && door != draft.marks.doors.cend(); ++door) {
        const auto tile = draft.tiles.find(door.key());
        if (tile == draft.tiles.end()) continue;
        const QString position = positionText(tile->x, tile->y, tile->z);
        const auto wall = std::find_if(tile->items.begin(), tile->items.end(),
            [store](const OtbmMapItem &item) { return store->isWallBrushItem(item.server_id); });
        if (wall == tile->items.end()) {
            draft.notes.append(QStringLiteral("No door at %1, because there is no wall.").arg(position));
            continue;
        }
        const auto &[type, open] = *door;
        const int id = store->doorItemForWall(wall->server_id, type, open);
        if (id <= 0 || m_otb->clientIdForServerId(id) <= 0) {
            const QStringList fitting = store->doorTypesForWall(wall->server_id);
            draft.notes.append(
                QStringLiteral("No door at %1: the piece of wall \"%2\" there takes %3, not %4.")
                    .arg(position, store->wallBrushForServerId(wall->server_id),
                        fitting.isEmpty() ? QStringLiteral("no doors") : fitting.join(QStringLiteral(", ")),
                        type));
            continue;
        }
        wall->server_id = static_cast<uint16_t>(id);
    }
}

void MapView::clearAiLandings(AiDraft &draft, const AiLimits &limits) const
{
    const BrushStore *store = m_brushController.store();
    if (!store) return;
    const FloorItems floorItems(*m_otb);
    const auto tileAt = [&](int x, int y, int z) { return aiDraftTileAt(draft, x, y, z); };
    const auto isInTheWay = [&](const OtbmMapItem &item) {
        const int id = item.server_id;
        return store->isManagedBorderItem(id)
            && (m_otb->isClientUnpassableForServerId(id) || m_otb->isUnpassableForServerId(id));
    };
    QSet<quint64> landings = draft.marks.keepClear;
    for (const OtbmTile &tile : std::as_const(draft.tiles)) {
        const auto to = floorItems.destination(tileAt, {tile.x, tile.y, tile.z}, true);
        if (!to) continue;
        landings.insert(selKey(tile.x, tile.y, tile.z));
        landings.insert(selKey(to->x, to->y, to->z));
    }
    for (const quint64 key : std::as_const(landings)) {
        const int x = selX(key), y = selY(key), z = selZ(key);
        const OtbmTile *current = tileAt(x, y, z);
        if (!current || std::none_of(current->items.begin(), current->items.end(), isInTheWay)) continue;
        if (OtbmTile *tile = aiDraftTile(x, y, z, draft, limits)) eraseItems(*tile, isInTheWay);
    }
}

void MapView::noteAiFloorLinks(AiDraft &draft) const
{
    const FloorItems floorItems(*m_otb);
    const auto tileAt = [&](int x, int y, int z) { return aiDraftTileAt(draft, x, y, z); };
    QStringList notes;
    for (const OtbmTile &tile : std::as_const(draft.tiles)) {
        const uint32_t flags = floorItems.tileFlags(&tile);
        const bool ladder = floorItems.hasLadder(&tile);
        if (!flags && !ladder) continue;
        const QString position = positionText(tile.x, tile.y, tile.z);
        const auto to = floorItems.destination(tileAt, {tile.x, tile.y, tile.z}, true);
        if (!to) continue;
        const OtbmTile *landing = tileAt(to->x, to->y, to->z);
        if (!isAiWalkable(landing) && !floorItems.tileFlags(landing))
            notes.append(QStringLiteral("The way from %1 leads to %2, which is %3.")
                             .arg(position, positionText(to->x, to->y, to->z),
                                 landing && !landing->items.empty() ? QStringLiteral("blocked")
                                                                    : QStringLiteral("empty")));
        const bool leadsUp = to->z < tile.z;
        if (leadsUp && !(floorItems.tileFlags(tileAt(tile.x, tile.y, to->z)) & FloorItems::Down))
            notes.append(QStringLiteral("There is no way back down to %1: put a hole or stairs down at %2.")
                             .arg(position, positionText(tile.x, tile.y, to->z)));
    }
    notes.sort();
    if (notes.size() > kMaxNotes) {
        const qsizetype more = notes.size() - kMaxNotes;
        notes.resize(kMaxNotes);
        notes.append(QStringLiteral("%1 more problems with stairs and holes.").arg(more));
    }
    draft.notes += notes;
}

bool MapView::leavesTileBare(int groundServerId) const
{
    const int clientId = m_otb->clientIdForServerId(groundServerId);
    const ClientItem *ground
        = clientId > 0 ? m_dat->itemByClientId(static_cast<uint16_t>(clientId)) : nullptr;
    if (!ground || ground->sprite_ids.empty()) return false;
    const int width = std::max<int>(1, ground->width), height = std::max<int>(1, ground->height);
    const QPoint offset
        = ground->has(ClientProperty::Offset) ? QPoint(ground->offset_x, ground->offset_y) : QPoint();
    const QRect tile(0, 0, kSprite, kSprite);
    for (int row = 0; row < height; ++row)
        for (int column = 0; column < width; ++column) {
            const QRect part(QPoint(-column * kSprite, -row * kSprite) - offset, tile.size());
            if (tile.intersects(part) && cellSpriteId(ground, column, row, 0, width, height, 0, 0, 0))
                return false;
        }
    return true;
}

int MapView::stageAiBorders(AiDraft &draft, const AiLimits &limits) const
{
    QHash<quint64, OtbmTile> &staged = draft.tiles;
    const BrushStore *store = m_brushController.store();
    if (!store || !store->hasData()) return 0;
    const auto groundBrush = [&](const OtbmTile *tile) {
        const int id = groundServerIdAt(tile);
        return id > 0 ? store->groundBrushForServerId(id) : QString();
    };
    const auto currentTile = [&](int x, int y, int z) { return aiDraftTileAt(draft, x, y, z); };
    const QRect mapArea(0, 0, m_otbm->width(), m_otbm->height());

    QHash<int, bool> bareGrounds;
    const auto isBare = [&](const OtbmTile *tile) {
        const int id = groundServerIdAt(tile);
        if (id <= 0) return false;
        auto bare = bareGrounds.find(id);
        if (bare == bareGrounds.end()) bare = bareGrounds.insert(id, leavesTileBare(id));
        return *bare;
    };

    QSet<quint64> candidates = draft.marks.cleared;
    for (auto it = staged.cbegin(); it != staged.cend(); ++it) {
        if (groundBrush(&*it) == groundBrush(m_otbm->tileAt(it->x, it->y, it->z))) continue;
        const bool plain = draft.marks.plain.contains(it.key());
        for (int y = it->y - 1; y <= it->y + 1; ++y)
            for (int x = it->x - 1; x <= it->x + 1; ++x)
                if (mapArea.contains(x, y) && (!plain || isBare(currentTile(x, y, it->z))))
                    candidates.insert(selKey(x, y, it->z));
    }
    candidates.subtract(draft.marks.borders);
    candidates.subtract(draft.marks.plain);

    int skipped = 0;
    for (const quint64 key : std::as_const(candidates)) {
        const int x = selX(key), y = selY(key), z = selZ(key);
        const OtbmTile *tile = currentTile(x, y, z);
        const QString brush = groundBrush(tile);
        // Beside a floor that meets every ground without a border, bare rock would show a black strip. It gets
        // the edge that it has beside empty tiles.
        const bool bare = isBare(tile);
        QStringList neighbours;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                if (!dx && !dy) continue;
                const QString other = groundBrush(currentTile(x + dx, y + dy, z));
                neighbours.append(bare && store->areFriends(brush, other) ? QString() : other);
            }

        QVector<int> before;
        bool optional = m_optionalBorderTiles.contains(key);
        if (tile)
            for (const OtbmMapItem &item : tile->items) {
                if (store->isManagedBorderItem(item.server_id)) before.append(item.server_id);
                optional |= store->isOptionalBorderItem(item.server_id);
            }
        QVector<int> after = borderItemsFor(brush, neighbours, optional);
        after.removeIf([this](int id) { return m_otb->clientIdForServerId(id) <= 0; });
        if (after == before) continue;
        if (!aiMayEdit(x, y, z, limits)) {
            ++skipped;
            continue;
        }

        OtbmTile bordered = tile ? *tile : OtbmTile{};
        bordered.x = static_cast<uint16_t>(x);
        bordered.y = static_cast<uint16_t>(y);
        bordered.z = static_cast<uint8_t>(z);
        auto &items = bordered.items;
        for (int i = static_cast<int>(items.size()) - 1; i >= 0; --i)
            if (store->isManagedBorderItem(items[static_cast<size_t>(i)].server_id))
                items.erase(items.begin() + i);
        int index = !items.empty() && itemCategory(items[0].server_id) == 0 ? 1 : 0;
        for (int id : std::as_const(after))
            items.insert(items.begin() + index++, m_otbm->makeItem(static_cast<uint16_t>(id)));
        staged.insert(key, std::move(bordered));
    }
    return skipped;
}
