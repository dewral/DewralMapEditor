#ifndef MAPSPAWNINDEXSERVICE_H
#define MAPSPAWNINDEXSERVICE_H

#include "maptypes.h"

#include <QHash>
#include <QPoint>

class MapSpawnIndexService
{
public:
    struct Center { int x, y, radius; };
    using FloorCenters = QHash<int, std::vector<Center>>;

    void invalidate() { m_byFloor.clear(); m_dirty = true; }
    void setPrebuilt(FloorCenters centers);
    void ensure(int floor, const MapFloorTileIndex &tiles);
    /** Records an edited spawn center in the index of `floor`, whichever floor was indexed last. */
    void upsert(int floor, const MapFloorTileIndex &tiles, const Center &center);
    bool contains(int x, int y) const;

    /**
     * Tells whether every indexed floor still agrees with `radiusAt(x, y, z)` at `positions`.
     * A radius of 0 means no spawn center. Floors that are not indexed yet always agree.
     */
    template <typename Positions, typename RadiusAt>
    bool matches(const Positions &positions, const RadiusAt &radiusAt) const
    {
        QHash<int, QHash<QPoint, int>> radiiByFloor;
        for (const auto &position : positions) {
            const auto floor = m_byFloor.constFind(position.z);
            if (floor == m_byFloor.cend()) continue;
            auto radii = radiiByFloor.find(position.z);
            if (radii == radiiByFloor.end()) {
                radii = radiiByFloor.insert(position.z, {});
                for (const Center &center : floor.value())
                    radii->insert(QPoint(center.x, center.y), center.radius);
            }
            const int indexed = radii->value(QPoint(position.x, position.y), 0);
            if (indexed != radiusAt(position.x, position.y, position.z)) return false;
        }
        return true;
    }
    const std::vector<Center> &centers() const { return m_centers; }

private:
    std::vector<Center> m_centers;
    FloorCenters m_byFloor;
    int m_floor = -1;
    bool m_dirty = true;
};

#endif
