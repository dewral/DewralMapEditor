#include "aishape.h"
#include "mapproceduralbrush.h"

#include <QHash>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace {
constexpr double kGroveSize = 6.0;
/** Size of small bays and spits along the edge of a blob. */
constexpr double kBaySize = 2.5;
/** Share of the bay noise that may reach outwards; more would be cut off straight at the edge of the area. */
constexpr double kSpitShare = 0.3;
constexpr int kLongestStraightEdge = 7;
constexpr double kPathStep = 0.25;

/** Smooth noise from 0 to 1 with one random value per whole coordinate. */
double smoothNoise(double x, double y, quint32 seed)
{
    const int left = static_cast<int>(std::floor(x)), top = static_cast<int>(std::floor(y));
    const auto eased = [](double value) { return value * value * (3 - 2 * value); };
    const auto lattice = [seed](int column, int row) {
        return (MapProceduralBrush::noise(column, row, seed) & 0xffffffu) / double(0xffffffu);
    };
    const double across = eased(x - left), down = eased(y - top);
    return std::lerp(std::lerp(lattice(left, top), lattice(left + 1, top), across),
        std::lerp(lattice(left, top + 1), lattice(left + 1, top + 1), across), down);
}

/** Rounds off single tiles that stick out and fills single gaps, which borders would turn into hard squares. */
QSet<QPoint> smoothed(QSet<QPoint> cells, const QRect &area)
{
    const auto neighbours = [&cells](const QPoint &cell) {
        int count = 0;
        for (const QPoint &step : {QPoint(0, -1), QPoint(-1, 0), QPoint(1, 0), QPoint(0, 1)})
            count += cells.contains(cell + step);
        return count;
    };
    for (int pass = 0; pass < 2; ++pass) {
        QSet<QPoint> result;
        for (int y = area.top(); y <= area.bottom(); ++y)
            for (int x = area.left(); x <= area.right(); ++x) {
                const QPoint cell(x, y);
                const int count = neighbours(cell);
                if (cells.contains(cell) ? count >= 2 : count >= 3) result.insert(cell);
            }
        if (result.isEmpty()) break;
        cells = std::move(result);
    }
    return cells;
}

/** Cuts a shallow bay into every long straight stretch of the edge, at a place chosen by the seed. */
QSet<QPoint> bentEdges(QSet<QPoint> cells, const QRect &area, quint32 seed)
{
    const auto bend = [&](const QPoint &along, const QPoint &outwards) {
        const bool level = along.x() != 0;
        const int lines = level ? area.height() : area.width(), length = level ? area.width() : area.height();
        const QPoint across = level ? QPoint(0, 1) : QPoint(1, 0);
        for (int line = 0; line < lines; ++line) {
            int run = 0;
            for (int place = 0; place <= length; ++place) {
                const QPoint cell = area.topLeft() + across * line + along * place;
                if (cells.contains(cell) && !cells.contains(cell + outwards)) {
                    ++run;
                    continue;
                }
                if (run > kLongestStraightEdge) {
                    const quint32 noise = MapProceduralBrush::noise(cell.x(), cell.y(), seed);
                    const int bay = run / 3, first = 2 + static_cast<int>(noise % quint32(run - bay - 3));
                    for (int i = 0; i < bay; ++i) cells.remove(cell - along * (run - first - i));
                }
                run = 0;
            }
        }
    };
    for (const QPoint &outwards : {QPoint(0, -1), QPoint(0, 1)}) bend(QPoint(1, 0), outwards);
    for (const QPoint &outwards : {QPoint(-1, 0), QPoint(1, 0)}) bend(QPoint(0, 1), outwards);
    return cells;
}

/** Orders cells by row, so that random choices made for them do not depend on hashing. */
QVector<QPoint> ordered(const QSet<QPoint> &cells)
{
    QVector<QPoint> result(cells.begin(), cells.end());
    std::sort(result.begin(), result.end(),
        [](const QPoint &a, const QPoint &b) { return a.y() != b.y() ? a.y() < b.y() : a.x() < b.x(); });
    return result;
}

double alongCurve(double before, double from, double to, double after, double t)
{
    return 0.5
        * (2 * from + (to - before) * t + (2 * before - 5 * from + 4 * to - after) * t * t
            + (3 * from - before - 3 * to + after) * t * t * t);
}
}

QVector<QPoint> AiShape::blob(const QRect &area, int roughness, quint32 seed)
{
    const double strength = roughness / 100.0;
    // Waves around the centre; each finer wave is weaker, as on natural coasts.
    const auto edge = [&](double angle) {
        double wave = 0;
        for (int turns = 2; turns <= 9; ++turns) {
            const double phase = smoothNoise(turns, 0.5, seed) * 2 * std::numbers::pi;
            wave += std::cos(turns * angle + phase) / turns;
        }
        return 1 + 0.55 * strength * wave;
    };
    constexpr int kAngles = 360;
    double furthestWest = 0, furthestEast = 0, furthestNorth = 0, furthestSouth = 0;
    for (int i = 0; i < kAngles; ++i) {
        const double angle = 2 * std::numbers::pi * i / kAngles;
        const double x = edge(angle) * std::cos(angle), y = edge(angle) * std::sin(angle);
        furthestWest = std::min(furthestWest, x);
        furthestEast = std::max(furthestEast, x);
        furthestNorth = std::min(furthestNorth, y);
        furthestSouth = std::max(furthestSouth, y);
    }

    QSet<QPoint> cells;
    for (int y = area.top(); y <= area.bottom(); ++y)
        for (int x = area.left(); x <= area.right(); ++x) {
            const double across = (x - area.left() + 0.5) / area.width();
            const double down = (y - area.top() + 0.5) / area.height();
            const double dx = std::lerp(furthestWest, furthestEast, across);
            const double dy = std::lerp(furthestNorth, furthestSouth, down);
            const double bay = (smoothNoise(x / kBaySize, y / kBaySize, ~seed) - kSpitShare) * strength;
            if (std::hypot(dx, dy) + bay <= edge(std::atan2(dy, dx))) cells.insert(QPoint(x, y));
        }
    cells = smoothed(std::move(cells), area);
    return ordered(strength > 0 ? bentEdges(std::move(cells), area, seed) : cells);
}

QVector<QPoint> AiShape::path(const QVector<QPoint> &points, int width, int roughness, quint32 seed)
{
    const double strength = roughness / 100.0;
    QSet<QPoint> cells;
    double travelled = 0;
    for (qsizetype i = 0; i + 1 < points.size(); ++i) {
        const QPointF from = points.at(i), to = points.at(i + 1);
        const QPointF before = points.at(std::max<qsizetype>(0, i - 1));
        const QPointF after = points.at(std::min(points.size() - 1, i + 2));
        const double length = std::hypot(to.x() - from.x(), to.y() - from.y());
        const int steps = std::max(1, static_cast<int>(length / kPathStep));
        const QPointF side = length > 0 ? QPointF(from.y() - to.y(), to.x() - from.x()) / length : QPointF();
        for (int step = 0; step <= steps; ++step) {
            const double t = double(step) / steps;
            // Ends stay where they were asked for, so that the path meets doors and bridges.
            const double fromEnds = std::min(
                {1.0, (travelled + t * length) / 4, i + 2 == points.size() ? (1 - t) * length / 4 : 1.0});
            const double place = (travelled + t * length) / 5;
            const double bend
                = (smoothNoise(place, 3.5, seed) - 0.5) * 2 * strength * fromEnds * (1 + width / 2.0);
            const double radius
                = std::max(0.75, width / 2.0 * (1 + (smoothNoise(place, 9.5, seed) - 0.5) * strength));
            const double x = alongCurve(before.x(), from.x(), to.x(), after.x(), t) + side.x() * bend;
            const double y = alongCurve(before.y(), from.y(), to.y(), after.y(), t) + side.y() * bend;
            for (int row = std::floor(y - radius); row <= std::ceil(y + radius); ++row)
                for (int column = std::floor(x - radius); column <= std::ceil(x + radius); ++column)
                    if (std::hypot(column - x, row - y) < radius) cells.insert(QPoint(column, row));
        }
        travelled += length;
    }
    return ordered(cells);
}

QVector<int> AiShape::groveChances(const QVector<QPoint> &cells, int chance, quint32 seed)
{
    QVector<double> density;
    double total = 0;
    for (const QPoint &cell : cells) {
        const double noise = 0.7 * smoothNoise(cell.x() / kGroveSize, cell.y() / kGroveSize, seed)
            + 0.3 * smoothNoise(cell.x() / 2.5, cell.y() / 2.5, seed ^ 0x5bd1e995u);
        density.append(std::clamp((noise - 0.42) * 5, 0.0, 1.0));
        total += density.last();
    }
    QVector<int> result;
    for (double value : std::as_const(density))
        result.append(total > 0 ? std::min(100, qRound(chance * value * cells.size() / total)) : 0);
    return result;
}
