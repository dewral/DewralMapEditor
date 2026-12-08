#include "mapgeneration.h"
#include "terrainborderalignment.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QPoint>
#include <QQueue>
#include <QSet>
#include <algorithm>
#include <array>
#include <limits>
#include <random>
#include <set>

namespace MapGeneration {
quint64 key(int x, int y, int z)
{
    return (quint64(z) << 32) | (quint64(y) << 16) | quint64(x);
}

namespace {
bool stopped(const Cancel &cancel)
{
    return cancel && cancel->load();
}

QVariantMap fail(const QString &message)
{
    return {{"success", false}, {"error", message}};
}

QByteArray signature(const QVariant &value)
{
    return QJsonDocument::fromVariant(value).toJson(QJsonDocument::Compact);
}

int ground(const QVariantMap &tile)
{
    for (const auto &itemValue : tile.value("items").toList()) {
        const auto itemData = itemValue.toMap();
        if (itemData.value("ground").toBool()) return itemData.value("id").toInt();
    }
    return 0;
}

QVariantList ids(const QVariantMap &tile)
{
    QVariantList out;
    for (const auto &itemValue : tile.value("items").toList()) out.append(itemValue.toMap().value("id"));
    return out;
}

QVariantMap item(int id, bool isGround)
{
    return {{"id", id}, {"count", 1}, {"ground", isGround}};
}

struct Pattern {
    std::array<int, 9> g{};
    int weight = 1;
};

constexpr int dx[4] = {1, 0, -1, 0}, dy[4] = {0, 1, 0, -1};

bool compatible(const Pattern &first, const Pattern &second, int direction)
{
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            int otherX = x - dx[direction], otherY = y - dy[direction];
            if (otherX >= -1 && otherX <= 1 && otherY >= -1 && otherY <= 1
                && first.g[(y + 1) * 3 + x + 1] != second.g[(otherY + 1) * 3 + otherX + 1])
                return false;
        }
    return true;
}
} // namespace

QVariantMap learn(
    const QVariantList &examples, const QVariantList &prefabs, const Cancel &cancel, const Progress &progress)
{
    if (examples.isEmpty()) return fail("Choose at least one saved example.");
    QMap<QByteArray, int> patternIndex, decorationIndex, monsterIndex;
    QVariantList patterns, decorations, monsters, occurrences;
    auto observation = [](QVariantList &list, QMap<QByteArray, int> &lookup, QVariantMap value) {
        auto sig = signature(value);
        auto it = lookup.constFind(sig);
        if (it == lookup.cend()) {
            lookup.insert(sig, list.size());
            value["weight"] = 1;
            list.append(value);
        } else {
            auto entry = list[*it].toMap();
            entry["weight"] = entry.value("weight").toInt() + 1;
            list[*it] = entry;
        }
    };
    QVariantList terrainEdges;
    QMap<QByteArray, int> terrainEdgeIndex;
    QSet<int> learnedBorderIds;
    int knownCells = 0, completeNeighborhoods = 0, spacingSum = 0, spacingCount = 0;
    for (int exampleIndex = 0; exampleIndex < examples.size(); ++exampleIndex) {
        if (stopped(cancel)) return fail("Cancelled.");
        QHash<quint64, QVariantMap> tiles;
        QVector<quint64> order;
        for (const auto &tileValue : examples[exampleIndex].toMap().value("tiles").toList()) {
            auto tile = tileValue.toMap();
            auto tileKey = key(tile.value("x").toInt(), tile.value("y").toInt(), tile.value("z").toInt());
            tiles.insert(tileKey, tile);
            order.append(tileKey);
        }
        std::sort(order.begin(), order.end());
        QSet<quint64> prefabCells, observedDecorations;
        // Exact whole-stack matching: structures are never learned as loose decorations.
        for (const auto &prefabValue : prefabs) {
            auto prefab = prefabValue.toMap();
            const auto prefabTiles = prefab.value("tiles").toList();
            if (prefabTiles.isEmpty()) continue;
            const auto first = prefabTiles.first().toMap();
            for (auto tileKey : order) {
                if (stopped(cancel)) return fail("Cancelled.");
                const auto tile = tiles.value(tileKey);
                if (ids(tile) != first.value("items").toList()) continue;
                int originX = tile.value("x").toInt() - first.value("dx").toInt(),
                    originY = tile.value("y").toInt() - first.value("dy").toInt(),
                    originZ = tile.value("z").toInt() - first.value("dz").toInt();
                bool match = true;
                QVector<quint64> footprint;
                for (const auto &cellValue : prefabTiles) {
                    auto prefabCell = cellValue.toMap();
                    int x = originX + prefabCell.value("dx").toInt(),
                        y = originY + prefabCell.value("dy").toInt(),
                        z = originZ + prefabCell.value("dz").toInt();
                    auto cellKey = key(x, y, z);
                    if (x < 0 || y < 0 || z < 0 || !tiles.contains(cellKey) || prefabCells.contains(cellKey)
                        || ids(tiles.value(cellKey)) != prefabCell.value("items").toList()) {
                        match = false;
                        break;
                    }
                    footprint.append(cellKey);
                }
                if (match) {
                    for (auto cellKey : footprint) prefabCells.insert(cellKey);
                    occurrences.append(QVariantMap{{"name", prefab.value("name")}, {"ground", ground(tile)}});
                }
            }
        }
        // Infer custom-client edge pieces from spatial observations, rather than
        // assuming standard server IDs. Interior occurrences exclude decorations.
        QSet<int> interiorItems;
        QHash<quint64, QMap<int, int>> masks;
        static const int neighborDx[8] = {-1, 0, 1, -1, 1, -1, 0, 1},
                         neighborDy[8] = {-1, -1, -1, 0, 0, 1, 1, 1};
        for (auto tileKey : order) {
            const auto tile = tiles.value(tileKey);
            int groundId = ground(tile), x = tile.value("x").toInt(), y = tile.value("y").toInt(),
                z = tile.value("z").toInt();
            if (!groundId || prefabCells.contains(tileKey)) continue;
            bool full = true;
            QMap<int, int> other;
            for (int direction = 0; direction < 8; ++direction) {
                auto neighborKey = key(x + neighborDx[direction], y + neighborDy[direction], z);
                int neighborGround = tiles.contains(neighborKey) ? ground(tiles.value(neighborKey)) : 0;
                if (x + neighborDx[direction] < 0 || y + neighborDy[direction] < 0 || !neighborGround) {
                    full = false;
                    break;
                }
                if (neighborGround != groundId) other[neighborGround] |= 1 << direction;
            }
            if (!full) continue;
            masks[tileKey] = other;
            if (other.isEmpty())
                for (const auto &itemValue : tile.value("items").toList())
                    if (!itemValue.toMap().value("ground").toBool())
                        interiorItems.insert(itemValue.toMap().value("id").toInt());
        }
        for (auto tileKey : order) {
            if (!masks.contains(tileKey) || masks.value(tileKey).isEmpty()) continue;
            const auto tile = tiles.value(tileKey);
            QVariantList edges;
            for (const auto &itemValue : tile.value("items").toList()) {
                const auto itemData = itemValue.toMap();
                int id = itemData.value("id").toInt();
                if (!itemData.value("ground").toBool() && !itemData.value("structural").toBool()
                    && !interiorItems.contains(id)) {
                    edges.append(itemValue);
                }
            }
            if (edges.size() != 1) continue; // Ambiguous multi-part objects stay decorations/prefabs.
            for (auto it = masks[tileKey].cbegin(); it != masks[tileKey].cend(); ++it) {
                quint32 packed = TerrainBorderAlignment::kBorderTypes[it.value() & 255];
                if ((packed >> 8) != 0 || !packed) continue; // Learn an unambiguous single alignment.
                learnedBorderIds.insert(edges.first().toMap().value("id").toInt());
                observation(terrainEdges, terrainEdgeIndex,
                    QVariantMap{{"ground", ground(tile)}, {"outside", it.key()}, {"alignment", int(packed)},
                        {"id", edges.first().toMap().value("id")}});
            }
        }
        for (auto tileKey : order) {
            if (stopped(cancel)) return fail("Cancelled.");
            const auto tile = tiles.value(tileKey);
            int x = tile.value("x").toInt(), y = tile.value("y").toInt(), z = tile.value("z").toInt();
            const int groundId = ground(tile);
            if (!groundId) continue;
            ++knownCells;
            QVariantList neighborhood;
            bool full = true;
            for (int yy = -1; yy <= 1; ++yy)
                for (int xx = -1; xx <= 1; ++xx) {
                    auto neighbor = tiles.constFind(key(x + xx, y + yy, z));
                    int neighborGround = neighbor == tiles.cend() ? 0 : ground(*neighbor);
                    if (x + xx < 0 || y + yy < 0 || !neighborGround
                        || prefabCells.contains(key(x + xx, y + yy, z)))
                        full = false;
                    neighborhood.append(neighborGround);
                }
            if (full) {
                ++completeNeighborhoods;
                auto sig = signature(neighborhood);
                auto it = patternIndex.constFind(sig);
                if (it == patternIndex.cend()) {
                    patternIndex.insert(sig, patterns.size());
                    patterns.append(QVariantMap{{"grounds", neighborhood}, {"weight", 1}});
                } else {
                    auto pattern = patterns[*it].toMap();
                    pattern["weight"] = pattern.value("weight").toInt() + 1;
                    patterns[*it] = pattern;
                }
            }
            if (prefabCells.contains(tileKey)) continue;
            QVariantList decor;
            bool structural = false;
            for (const auto &itemValue : tile.value("items").toList()) {
                auto itemData = itemValue.toMap();
                if (!itemData.value("ground").toBool() && itemData.value("structural").toBool())
                    structural = true;
                if (learnedBorderIds.contains(itemData.value("id").toInt())) itemData["border"] = true;
                if (!itemData.value("ground").toBool()) decor.append(itemData);
            }
            bool decoration = false;
            for (const auto &itemValue : decor)
                if (!itemValue.toMap().value("border").toBool()) decoration = true;
            if (decoration && !structural) {
                int nearest = 9;
                for (int yy = -8; yy <= 0; ++yy)
                    for (int xx = -8; xx <= 8; ++xx) {
                        int distance = std::abs(xx) + std::abs(yy);
                        if (distance > 0 && distance < nearest && x + xx >= 0 && y + yy >= 0
                            && observedDecorations.contains(key(x + xx, y + yy, z)))
                            nearest = distance;
                    }
                if (nearest <= 8) {
                    spacingSum += nearest;
                    ++spacingCount;
                }
                observedDecorations.insert(tileKey);
            }
            if (!structural)
                observation(decorations, decorationIndex,
                    QVariantMap{{"ground", groundId}, {"items", decor}, {"neighborhood", neighborhood}});
            if (!tile.value("monster").toString().isEmpty())
                observation(monsters, monsterIndex,
                    QVariantMap{{"ground", groundId}, {"name", tile.value("monster")},
                        {"spawntime", tile.value("spawntime", 60)}, {"radius", tile.value("radius", 1)}});
        }
        if (progress) progress((exampleIndex + 1) * 100 / examples.size());
    }
    if (patterns.isEmpty())
        return fail(
            "Examples need complete 3 x 3 ground neighborhoods. Capture a larger connected area; unknown cells are not empty terrain.");
    if (patterns.size() > 512)
        return fail(
            "More than 512 distinct neighborhoods. Split these examples into smaller, coherent styles.");
    return {{"success", true}, {"version", ModelVersion}, {"patterns", patterns},
        {"decorations", decorations}, {"terrainEdges", terrainEdges}, {"monsters", monsters},
        {"prefabs", prefabs}, {"occurrences", occurrences}, {"sampleCells", knownCells},
        {"decorationSpacing", spacingCount ? std::clamp(spacingSum / spacingCount, 1, 8) : 1},
        {"completeNeighborhoods", completeNeighborhoods}};
}

GenerationResult generate(const GenerationRequest &request, const Cancel &cancel, const Progress &progress)
{
    if (request.blueprint.value("brush").toMap().value("procedural").toBool()
        || request.model.value("algorithm") == "procedural-v2")
        return generateProcedural(request, cancel, progress);

    if (request.blueprint.value("brush").toMap().value("rawLayout").toBool()
        || request.model.value("algorithm") == "raw-patch-v1")
        return generateRaw(request, cancel, progress);
    GenerationResult out;
    auto error = [&](QString message) {
        out.error = message;
        return out;
    };
    if (request.model.value("version").toInt() != ModelVersion)
        return error("This style uses an incompatible model version. Learn it again.");
    const auto mask = request.blueprint.value("mask").toList(),
               paths = request.blueprint.value("paths").toList();
    if (mask.isEmpty() || mask.size() > MaxCells) return error("Paint between 1 and 100000 mask cells.");
    QVector<QVariantMap> cells;
    QHash<quint64, int> index;
    for (const auto &entry : mask) {
        auto cell = entry.toMap();
        int x = cell.value("x", -1).toInt(), y = cell.value("y", -1).toInt(), z = cell.value("z", -1).toInt();
        if (x < 0 || y < 0 || x >= request.context.value("width", 65536).toInt()
            || y >= request.context.value("height", 65536).toInt() || z < 0 || z > 15)
            return error("The mask exceeds map bounds or floors 0–15.");
        if (!cells.isEmpty() && z != cells.first().value("z").toInt())
            return error("Paint terrain on one active floor. Whole prefabs may span several floors.");
        auto cellKey = key(x, y, z);
        if (!index.contains(cellKey)) {
            index.insert(cellKey, cells.size());
            cells.append(cell);
        }
    }
    std::sort(cells.begin(), cells.end(), [](const auto &left, const auto &right) {
        return key(left.value("x").toInt(), left.value("y").toInt(), left.value("z").toInt())
            < key(right.value("x").toInt(), right.value("y").toInt(), right.value("z").toInt());
    });
    index.clear();
    for (int i = 0; i < cells.size(); ++i) {
        auto cell = cells[i];
        index.insert(key(cell.value("x").toInt(), cell.value("y").toInt(), cell.value("z").toInt()), i);
    }
    QHash<quint64, QVariantMap> existing;
    for (const auto &entry : request.context.value("tiles").toList()) {
        auto tile = entry.toMap();
        existing.insert(key(tile.value("x").toInt(), tile.value("y").toInt(), tile.value("z").toInt()), tile);
    }
    const auto metadata = request.context.value("itemInfo").toMap();
    auto passable = [&](int id) {
        auto info = metadata.value(QString::number(id)).toMap();
        return info.value("valid").toBool() && !info.value("blocked").toBool();
    };
    QSet<quint64> guides;
    for (const auto &entry : paths) {
        auto cell = entry.toMap();
        auto cellKey = key(cell.value("x").toInt(), cell.value("y").toInt(), cell.value("z").toInt());
        if (!index.contains(cellKey)) return error("A path guide lies outside the mask.");
        guides.insert(cellKey);
    }
    const bool terrainPaint = request.blueprint.value("brush").toMap().value("terrainPaint").toBool();
    auto family = [&](int id) {
        const auto name = metadata.value(QString::number(id)).toMap().value("terrain").toString();
        return name.isEmpty() ? QString::number(id) : name;
    };
    int focusGround = request.model.value("focusGround").toInt();
    if (terrainPaint && !focusGround) {
        QMap<int, int> frequencies;
        for (const auto &entry : request.model.value("patterns").toList()) {
            auto learned = entry.toMap();
            auto grounds = learned.value("grounds").toList();
            if (grounds.size() == 9 && passable(grounds[4].toInt()))
                frequencies[grounds[4].toInt()] += learned.value("weight", 1).toInt();
        }
        int weight = -1;
        for (auto it = frequencies.cbegin(); it != frequencies.cend(); ++it)
            if (it.value() > weight) {
                weight = it.value();
                focusGround = it.key();
            }
    }
    QVector<Pattern> patterns;
    for (const auto &entry : request.model.value("patterns").toList()) {
        auto learned = entry.toMap();
        auto grounds = learned.value("grounds").toList();
        if (grounds.size() != 9) return error("Invalid learned neighborhood.");
        Pattern pattern;
        for (int i = 0; i < 9; ++i) {
            pattern.g[i] = grounds[i].toInt();
            if (!metadata.value(QString::number(pattern.g[i])).toMap().value("valid").toBool())
                return error(QString("Missing ground item %1 in this client.").arg(pattern.g[i]));
        }
        pattern.weight = learned.value("weight", 1).toInt();
        if (pattern.weight < 1 || pattern.weight > 1000000)
            return error("Invalid learned neighborhood weight. Learn the style again.");
        if (terrainPaint) {
            if (family(pattern.g[4]) != family(focusGround) || !passable(pattern.g[4])) continue;
            // Terrain variants belong to the same interior, rather than reproducing
            // a random slice of the example's surrounding terrain inside the path.
            pattern.g.fill(pattern.g[4]);
        }
        patterns.append(pattern);
    }
    if (patterns.isEmpty() || patterns.size() > 512 || qint64(cells.size()) * patterns.size() > 8000000)
        return error("Style or mask is too complex. Use a smaller mask or fewer example neighborhoods.");
    const bool replace = request.blueprint.value("replace", false).toBool();
    const bool liveMap = request.blueprint.value("brush").toMap().value("liveMap").toBool();
    QVector<bool> fixed(cells.size());
    QVector<QVector<int>> initial(cells.size());
    for (int cellIndex = 0; cellIndex < cells.size(); ++cellIndex) {
        auto cell = cells[cellIndex];
        int x = cell.value("x").toInt(), y = cell.value("y").toInt(), z = cell.value("z").toInt();
        auto cellKey = key(x, y, z);
        auto old = existing.value(cellKey);
        fixed[cellIndex] = !replace && old.value("occupied").toBool();
        if (guides.contains(cellKey) && fixed[cellIndex] && old.value("blocked").toBool())
            return error(QString("Protected content blocks the path at %1, %2, %3.").arg(x).arg(y).arg(z));
        for (int patternId = 0; patternId < patterns.size(); ++patternId) {
            bool fits = true;
            for (int yy = -1; yy <= 1 && fits; ++yy)
                for (int xx = -1; xx <= 1; ++xx) {
                    auto neighborKey = key(x + xx, y + yy, z);
                    const auto tile = existing.value(neighborKey);
                    // A normal on-map brush replaces the requested footprint even when
                    // its source style differs from the surrounding terrain. Protected
                    // cells inside the footprint remain hard constraints; nothing outside
                    // is written.
                    bool constrain = (!liveMap && !index.contains(neighborKey))
                        || (index.contains(neighborKey) && !replace && tile.value("occupied").toBool());
                    int groundId = ground(tile);
                    if (constrain && groundId && groundId != patterns[patternId].g[(yy + 1) * 3 + xx + 1]) {
                        fits = false;
                        break;
                    }
                }
            if (!fixed[cellIndex] && request.blueprint.value("brush").toMap().value("walkable").toBool()
                && !passable(patterns[patternId].g[4]))
                fits = false;
            if (guides.contains(cellKey) && !passable(patterns[patternId].g[4])) fits = false;
            if (fits) initial[cellIndex].append(patternId);
        }
        if (initial[cellIndex].isEmpty())
            return error(QString(
                "No learned neighborhood fits the context at %1, %2, %3. Add examples of this transition or change the mask.")
                    .arg(x)
                    .arg(y)
                    .arg(z));
    }
    // Precompute exact 3x3 overlap compatibility in an order independent of hash iteration.
    QVector<std::array<QSet<int>, 4>> allowed(patterns.size());
    for (int first = 0; first < patterns.size(); ++first) {
        if (stopped(cancel)) return error("Cancelled.");
        for (int second = 0; second < patterns.size(); ++second)
            for (int direction = 0; direction < 4; ++direction)
                if (terrainPaint || compatible(patterns[first], patterns[second], direction))
                    allowed[first][direction].insert(second);
    }
    QVector<QVector<int>> solution;
    quint32 seed = request.blueprint.value("seed", 1).toUInt();
    std::mt19937 rng(seed);
    for (int attempt = 0; attempt < 8; ++attempt) {
        auto domains = initial;
        std::set<std::pair<int, int>> entropy;
        for (int i = 0; i < domains.size(); ++i)
            if (domains[i].size() > 1) entropy.insert({int(domains[i].size()), i});
        QQueue<int> queue;
        QSet<int> queued;
        for (int i = 0; i < cells.size(); ++i) {
            queue.enqueue(i);
            queued.insert(i);
        }
        bool conflict = false;
        quint64 work = 0;
        auto propagate = [&]() {
            while (!queue.isEmpty()) {
                if (stopped(cancel)) return false;
                int current = queue.dequeue();
                queued.remove(current);
                auto cell = cells[current];
                for (int direction = 0; direction < 4; ++direction) {
                    auto it = index.constFind(key(cell.value("x").toInt() + dx[direction],
                        cell.value("y").toInt() + dy[direction], cell.value("z").toInt()));
                    if (it == index.cend()) continue;
                    int neighbor = *it;
                    QVector<int> keep;
                    for (int neighborPattern : domains[neighbor]) {
                        bool supported = false;
                        for (int patternId : domains[current]) {
                            if (++work > 150000000) return false;
                            if (allowed[patternId][direction].contains(neighborPattern)) {
                                supported = true;
                                break;
                            }
                        }
                        if (supported) keep.append(neighborPattern);
                    }
                    if (keep.isEmpty()) return false;
                    if (keep.size() != domains[neighbor].size()) {
                        entropy.erase({int(domains[neighbor].size()), neighbor});
                        domains[neighbor] = keep;
                        if (keep.size() > 1) entropy.insert({int(keep.size()), neighbor});
                        if (!queued.contains(neighbor)) {
                            queue.enqueue(neighbor);
                            queued.insert(neighbor);
                        }
                    }
                }
            }
            return true;
        };
        if (!propagate()) conflict = true;
        int collapsed = 0;
        while (!conflict) {
            if (stopped(cancel)) return error("Cancelled.");
            if (entropy.empty()) break;
            int chosen = entropy.begin()->second;
            entropy.erase(entropy.begin());
            quint64 total = 0;
            for (int patternId : domains[chosen]) total += patterns[patternId].weight;
            quint64 roll = rng() % total;
            int pick = domains[chosen].first();
            for (int patternId : domains[chosen]) {
                if (roll < quint64(patterns[patternId].weight)) {
                    pick = patternId;
                    break;
                }
                roll -= patterns[patternId].weight;
            }
            domains[chosen] = {pick};
            queue.enqueue(chosen);
            queued.insert(chosen);
            if (!propagate()) conflict = true;
            if (progress && ++collapsed % 32 == 0)
                progress(std::min(95, 5 + 90 * collapsed / int(cells.size())));
        }
        if (!conflict) {
            solution = std::move(domains);
            break;
        }
        if (work > 150000000)
            return error(
                "Constraint propagation exceeded the work budget. Reduce the mask or simplify this style.");
        out.diagnostics.append(
            QString("Attempt %1: contradictory neighborhood constraints.").arg(attempt + 1));
    }
    if (solution.isEmpty())
        return error(
            "No consistent solution after 8 seeded attempts. Add transition examples, simplify path guides or reduce the mask.");
    QMap<quint64, QVariantMap> generated;
    QSet<quint64> decorated;
    QMap<int, QVariantList> pools, monsterPools;
    QHash<int, QVariantList> matchedPools;
    auto weighted = [&](const QVariantList &pool) -> QVariantMap {
        quint64 total = 0;
        for (const auto &entry : pool) total += std::max(1, entry.toMap().value("weight", 1).toInt());
        if (!total) return {};
        quint64 roll = rng() % total;
        for (const auto &entry : pool) {
            auto option = entry.toMap();
            quint64 optionWeight = std::max(1, option.value("weight", 1).toInt());
            if (roll < optionWeight) return option;
            roll -= optionWeight;
        }
        return {};
    };
    for (const auto &entry : request.model.value("decorations").toList())
        pools[entry.toMap().value("ground").toInt()].append(entry);
    for (const auto &entry : request.model.value("monsters").toList())
        monsterPools[entry.toMap().value("ground").toInt()].append(entry);
    const int spacing = std::clamp(
        request.blueprint.value("spacing", request.model.value("decorationSpacing", 1)).toInt(), 0, 16);
    for (int cellIndex = 0; cellIndex < cells.size(); ++cellIndex) {
        if (stopped(cancel)) return error("Cancelled.");
        auto cell = cells[cellIndex];
        int x = cell.value("x").toInt(), y = cell.value("y").toInt(), z = cell.value("z").toInt();
        auto cellKey = key(x, y, z);
        if (fixed[cellIndex]) continue;
        int groundId = patterns[solution[cellIndex].first()].g[4];
        QVariantList items{item(groundId, true)};
        {
            auto pool = pools.value(groundId);
            if (!pool.isEmpty()) {
                const int patternId = solution[cellIndex].first();
                QVariantList matched = matchedPools.value(patternId);
                const auto &chosenPattern = patterns[patternId];
                if (!matchedPools.contains(patternId)) {
                    for (const auto &candidate : pool) {
                        auto hood = candidate.toMap().value("neighborhood").toList();
                        bool same = terrainPaint || hood.size() == 9;
                        for (int i = 0; !terrainPaint && i < hood.size() && same; ++i)
                            if (hood[i].toInt() && hood[i].toInt() != chosenPattern.g[i]) same = false;
                        if (same) matched.append(candidate);
                    }
                    matchedPools.insert(patternId, matched);
                }
                auto sample = weighted(matched);
                bool near = false;
                for (int yy = -spacing; yy <= spacing && !near; ++yy)
                    for (int xx = -spacing; xx <= spacing; ++xx)
                        if (std::abs(xx) + std::abs(yy) < spacing && x + xx >= 0 && y + yy >= 0
                            && decorated.contains(key(x + xx, y + yy, z))) {
                            near = true;
                            break;
                        }
                {
                    bool placedDecoration = false;
                    for (const auto &itemValue : sample.value("items").toList()) {
                        auto itemData = itemValue.toMap();
                        int id = itemData.value("id").toInt();
                        const bool border = itemData.value("border").toBool();
                        if (terrainPaint && border) continue;
                        if ((near && !border) || (guides.contains(cellKey) && (!border || !passable(id))))
                            continue;
                        if (!border) placedDecoration = true;
                        if (!metadata.value(QString::number(id)).toMap().value("valid").toBool())
                            return error(QString("Missing decoration item %1.").arg(id));
                        items.append(itemData);
                    }
                    if (placedDecoration) decorated.insert(cellKey);
                }
            }
        }
        bool walking = passable(groundId);
        for (const auto &itemValue : items)
            if (!passable(itemValue.toMap().value("id").toInt())) walking = false;
        cell["items"] = items;
        if (request.blueprint.value("monsters", false).toBool() && !guides.contains(cellKey) && walking) {
            auto pool = monsterPools.value(groundId);
            int observations = 0;
            for (const auto &entry : pool) observations += entry.toMap().value("weight", 1).toInt();
            if (!pool.isEmpty()
                && rng() % std::max(1, request.model.value("sampleCells").toInt()) < quint32(observations)) {
                auto monster = weighted(pool);
                cell["monster"] = monster.value("name");
                cell["spawntime"] = monster.value("spawntime");
                cell["radius"] = monster.value("radius");
            }
        }
        generated.insert(cellKey, cell);
    }
    // Whole prefabs reserve every projected XY footprint cell, including holes and all floors.
    QSet<quint64> reserved;
    const auto prefabs = request.model.value("prefabs").toList();
    auto place = [&](const QVariantMap &prefab, int x, int y, int z) -> bool {
        const auto tiles = prefab.value("tiles").toList();
        if (tiles.isEmpty()) return false;
        QVector<QVariantMap> staged;
        int minx = 65535, miny = 65535, maxx = 0, maxy = 0, minz = 15, maxz = -15;
        for (const auto &entry : tiles) {
            auto tile = entry.toMap();
            minx = std::min(minx, tile.value("dx").toInt());
            miny = std::min(miny, tile.value("dy").toInt());
            maxx = std::max(maxx, tile.value("dx").toInt());
            maxy = std::max(maxy, tile.value("dy").toInt());
            minz = std::min(minz, tile.value("dz").toInt());
            maxz = std::max(maxz, tile.value("dz").toInt());
        }
        for (int yy = miny; yy <= maxy; ++yy)
            for (int xx = minx; xx <= maxx; ++xx)
                if (!index.contains(key(x + xx, y + yy, z))) return false;
        if (qint64(maxx - minx + 1) * (maxy - miny + 1) * (maxz - minz + 1) > 100000) return false;
        for (int zz = minz; zz <= maxz; ++zz)
            for (int yy = miny; yy <= maxy; ++yy)
                for (int xx = minx; xx <= maxx; ++xx) {
                    int tx = x + xx, ty = y + yy, tz = z + zz;
                    auto cellKey = key(tx, ty, tz);
                    if (tx < 0 || ty < 0 || tx >= request.context.value("width", 65536).toInt()
                        || ty >= request.context.value("height", 65536).toInt() || tz < 0 || tz > 15
                        || guides.contains(key(tx, ty, z)) || reserved.contains(cellKey)
                        || (!replace && existing.value(cellKey).value("occupied").toBool()))
                        return false;
                }
        for (const auto &entry : tiles) {
            auto tile = entry.toMap();
            int tx = x + tile.value("dx").toInt(), ty = y + tile.value("dy").toInt(),
                tz = z + tile.value("dz").toInt();
            auto cellKey = key(tx, ty, tz);
            auto projected = key(tx, ty, z);
            if (tx < 0 || ty < 0 || tx >= request.context.value("width", 65536).toInt()
                || ty >= request.context.value("height", 65536).toInt() || tz < 0 || tz > 15
                || guides.contains(projected) || reserved.contains(cellKey)
                || (!replace && existing.value(cellKey).value("occupied").toBool()))
                return false;
            QVariantList items;
            for (const auto &idValue : tile.value("items").toList()) {
                int id = idValue.toInt();
                auto info = metadata.value(QString::number(id)).toMap();
                if (!info.value("valid").toBool()) return false;
                items.append(item(id, info.value("ground").toBool()));
            }
            staged.append(QVariantMap{{"x", tx}, {"y", ty}, {"z", tz}, {"items", items}});
        }
        for (auto tile : staged) {
            auto cellKey = key(tile.value("x").toInt(), tile.value("y").toInt(), tile.value("z").toInt());
            generated.insert(cellKey, tile);
            reserved.insert(cellKey);
        }
        for (int zz = minz; zz <= maxz; ++zz)
            for (int yy = miny; yy <= maxy; ++yy)
                for (int xx = minx; xx <= maxx; ++xx) reserved.insert(key(x + xx, y + yy, z + zz));
        return true;
    };
    for (const auto &entry : request.blueprint.value("pins").toList()) {
        auto pin = entry.toMap();
        bool found = false;
        for (const auto &prefabValue : prefabs) {
            auto prefab = prefabValue.toMap();
            if (prefab.value("name") == pin.value("name")) {
                found = place(prefab, pin.value("x").toInt(), pin.value("y").toInt(), pin.value("z").toInt());
                break;
            }
        }
        if (!found) return error("A pinned prefab does not fit the mask, bounds, paths or occupancy policy.");
    }
    auto occurrences = request.model.value("occurrences").toList();
    for (int cellIndex = 0; cellIndex < cells.size(); ++cellIndex) {
        if (stopped(cancel)) return error("Cancelled.");
        if (occurrences.isEmpty()
            || rng() % std::max(1, request.model.value("sampleCells").toInt()) >= quint32(occurrences.size()))
            continue;
        auto cell = cells[cellIndex], occurrence = occurrences[rng() % occurrences.size()].toMap();
        int groundId = patterns[solution[cellIndex].first()].g[4];
        if (groundId != occurrence.value("ground").toInt()) continue;
        for (const auto &prefabValue : prefabs) {
            auto prefab = prefabValue.toMap();
            if (prefab.value("name") == occurrence.value("name")
                && !place(prefab, cell.value("x").toInt(), cell.value("y").toInt(), cell.value("z").toInt()))
                out.diagnostics.append("Skipped a whole prefab because its footprint was constrained.");
        }
    }
    if (!guides.isEmpty()) {
        auto walkable = [&](quint64 cellKey) {
            auto tile = generated.contains(cellKey) ? generated.value(cellKey) : existing.value(cellKey);
            auto items = tile.value("items").toList();
            if (!ground(tile)) return false;
            for (const auto &itemValue : items)
                if (!passable(itemValue.toMap().value("id").toInt())) return false;
            return true;
        };
        auto order = guides.values();
        std::sort(order.begin(), order.end());
        QSet<quint64> reached;
        QQueue<quint64> queue;
        if (!walkable(order.first())) return error("A path guide is blocked.");
        reached.insert(order.first());
        queue.enqueue(order.first());
        while (!queue.isEmpty()) {
            if (stopped(cancel)) return error("Cancelled.");
            auto cellKey = queue.dequeue();
            int x = cellKey & 65535, y = (cellKey >> 16) & 65535, z = cellKey >> 32;
            for (int direction = 0; direction < 4; ++direction) {
                if (x + dx[direction] < 0 || y + dy[direction] < 0) continue;
                auto neighborKey = key(x + dx[direction], y + dy[direction], z);
                if (index.contains(neighborKey) && !reached.contains(neighborKey) && walkable(neighborKey)) {
                    reached.insert(neighborKey);
                    queue.enqueue(neighborKey);
                }
            }
        }
        for (auto cellKey : guides)
            if (!reached.contains(cellKey))
                return error(
                    "The path guides are disconnected by blocked terrain. Paint a continuous path or add passable transition examples.");
    }
    int count = 0;
    QVariantList result;
    for (auto it = generated.cbegin(); it != generated.cend(); ++it) {
        count += it->value("items").toList().size();
        result.append(*it);
    }
    if (result.isEmpty()) return error("No editable cells remain: existing content is protected.");
    if (result.size() > MaxCells || count > 500000)
        return error("Generated content exceeds the 100000 tile / 500000 item limit.");
    out.success = true;
    out.patch = {
        {"success", true}, {"originX", 0}, {"originY", 0}, {"originZ", 0}, {"tiles", result}, {"seed", seed}};
    if (terrainPaint) {
        out.patch["autoBorders"] = true;
        out.patch["terrainEdges"] = request.model.value("terrainEdges");
    }
    if (progress) progress(100);
    return out;
}
} // namespace MapGeneration
