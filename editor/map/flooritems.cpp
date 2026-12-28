#include "flooritems.h"
#include "otbmreader.h"
#include "otbreader.h"

#include <algorithm>
#include <iterator>

namespace {
constexpr uint32_t kSteps = FloorItems::Down | FloorItems::North | FloorItems::East | FloorItems::South
    | FloorItems::West | FloorItems::SouthAlt | FloorItems::EastAlt;

constexpr int kDown[]{294, 369, 370, 383, 392, 408, 409, 410, 411, 423, 427, 428, 429, 432, 433, 459, 462,
    469, 470, 475, 476, 479, 480, 482, 484, 485, 489, 924, 3135, 3136, 3137, 3138, 3219, 3220, 3311, 3324,
    4834, 4835, 4836, 4837, 5081};
constexpr int kNorth[]{1385, 1394, 1396, 1404, 1553, 1555, 3685, 3687};
constexpr int kEast[]{1388, 1398, 1555, 1557, 3679};
constexpr int kSouth[]{1392, 1402, 1557, 1559, 3683};
constexpr int kWest[]{1390, 1400, 1553, 1559, 3681, 3688};
constexpr int kLadders[]{1386, 3678};
}

FloorItems::FloorItems(const OtbReader &items) : m_items(items)
{
    const auto isDescribed = [&](int id) { return items.floorChangeFlagsForServerId(id) != 0; };
    if (std::any_of(std::begin(kDown), std::end(kDown), isDescribed)
        || std::any_of(std::begin(kNorth), std::end(kNorth), isDescribed))
        return;
    const auto add = [this](const auto &ids, uint32_t flag) {
        for (int id : ids) m_builtIn[id] |= flag;
    };
    add(kDown, Down);
    add(kNorth, North);
    add(kEast, East);
    add(kSouth, South);
    add(kWest, West);
}

uint32_t FloorItems::stepFlags(int serverId) const
{
    const uint32_t flags = m_items.floorChangeFlagsForServerId(serverId) & kSteps;
    return flags ? flags : m_builtIn.value(serverId);
}

bool FloorItems::isLadder(int serverId) const
{
    const QString name = m_items.nameForServerId(serverId);
    if (!name.isEmpty()) return name.contains(QStringLiteral("ladder"), Qt::CaseInsensitive);
    return !m_builtIn.isEmpty()
        && std::find(std::begin(kLadders), std::end(kLadders), serverId) != std::end(kLadders);
}

uint32_t FloorItems::tileFlags(const OtbmTile *tile) const
{
    uint32_t flags = 0;
    if (tile)
        for (const OtbmMapItem &item : tile->items) flags |= stepFlags(item.server_id);
    return flags;
}

bool FloorItems::hasLadder(const OtbmTile *tile) const
{
    return tile && std::any_of(tile->items.begin(), tile->items.end(), [this](const OtbmMapItem &item) {
        return isLadder(item.server_id);
    });
}

std::optional<FloorItems::Position> FloorItems::destination(
    const TileAt &tileAt, Position from, bool useItem) const
{
    const OtbmTile *tile = tileAt(from.x, from.y, from.z);
    const uint32_t flags = tileFlags(tile);
    const bool down = flags & Down;
    const bool ladder = hasLadder(tile);
    if (ladder && !down && !useItem) return {};
    if (!flags && !ladder) return {};
    Position to{from.x, from.y, from.z + (down ? 1 : -1)};
    if (to.z < 0 || to.z > 15) return {};

    // Going down lands beside the stairs below, on the side opposite to where they lead up.
    const uint32_t directions = down ? tileFlags(tileAt(from.x, from.y, to.z)) : flags;
    const int sign = down ? -1 : 1;
    to.x += sign * ((directions & East ? 1 : 0) - (directions & West ? 1 : 0));
    to.y += sign * ((directions & South ? 1 : 0) - (directions & North ? 1 : 0));
    if (directions & SouthAlt) to.y += sign * 2;
    if (directions & EastAlt) to.x += sign * 2;
    if (down) {
        if (tileFlags(tileAt(from.x, from.y - 1, to.z)) & SouthAlt)
            to.y = from.y - 2;
        else if (tileFlags(tileAt(from.x - 1, from.y, to.z)) & EastAlt)
            to.x = from.x - 2;
    }
    // Scripted ladder actions conventionally land one tile south upstairs.
    if (ladder && !flags) ++to.y;
    return to;
}
