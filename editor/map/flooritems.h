#ifndef FLOORITEMS_H
#define FLOORITEMS_H

#include <QHash>
#include <cstdint>
#include <functional>
#include <optional>

class OtbReader;
struct OtbmTile;

/**
 * Knows which items lead to another floor and where a creature lands.
 *
 * The data comes from items.xml or items.otb. Some profiles, usually for clients before 8.0, have neither.
 * Server IDs up to about 5100 mean the same item in every known item file, so a built-in list of stairs,
 * holes and ramps stands in for them.
 */
class FloorItems {
public:
    enum Flag : uint32_t {
        Down = 1u << 8,
        North = 1u << 9,
        East = 1u << 10,
        South = 1u << 11,
        West = 1u << 12,
        SouthAlt = 1u << 13,
        EastAlt = 1u << 14
    };

    using TileAt = std::function<const OtbmTile *(int x, int y, int z)>;

    struct Position {
        int x = 0, y = 0, z = 0;
    };

    explicit FloorItems(const OtbReader &items);

    /** Flags of an item that moves whoever steps on it, or 0. */
    uint32_t stepFlags(int serverId) const;
    /** Ladders go up and are climbed by using them. */
    bool isLadder(int serverId) const;
    uint32_t tileFlags(const OtbmTile *tile) const;
    bool hasLadder(const OtbmTile *tile) const;
    /** Where the stairs, hole or ladder on a tile lead. The landing tile itself is not checked. */
    std::optional<Position> destination(const TileAt &tileAt, Position from, bool useItem) const;

private:
    const OtbReader &m_items;
    QHash<int, uint32_t> m_builtIn;
};

#endif
