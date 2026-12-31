#include "brushstore.h"
#include "mapbrushcontroller.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDebug>

#define CHECK(expr) do { if (!(expr)) { qCritical() << "Failed at" << __LINE__ << #expr; return 1; } } while (false)

/** Lays a rectangular and a cross-shaped rug and checks every edge, outer corner and inner corner against the RME piece names. */
static bool carpetEdgesFollowRme()
{
    const QStringList alignments{"n", "e", "s", "w", "cnw", "cne", "cse", "csw", "dnw", "dne", "dse", "dsw", "center"};
    QJsonObject items;
    for (int i = 0; i < alignments.size(); ++i)
        items.insert(alignments[i], QJsonArray{QJsonValue(QJsonArray{300 + i, 1})});
    const QJsonObject carpet{{"lookid", 312}, {"items", items}};
    QTemporaryDir dir;
    QFile file(dir.filePath("brushes.json"));
    if (!file.open(QIODevice::WriteOnly)) return false;
    const QJsonObject wall{
        {"lookid", 100}, {"items", QJsonObject{{"6", QJsonArray{QJsonValue(QJsonArray{100, 1})}}}}};
    const QJsonObject root{{"walls", QJsonObject{{"wall", wall}}}, {"carpets", QJsonObject{{"rug", carpet}}}};
    file.write(QJsonDocument(root).toJson());
    file.close();
    BrushStore store;
    if (!store.loadForDir(dir.path())) return false;

    const auto matches = [&](const QStringList &shape, const QList<QStringList> &expected) {
        const auto filled = [&](int x, int y) {
            return y >= 0 && y < shape.size() && x >= 0 && x < shape[y].size() && shape[y][x] == '#';
        };
        for (int y = 0; y < shape.size(); ++y) {
            for (int x = 0; x < shape[y].size(); ++x) {
                if (!filled(x, y)) continue;
                const int id = store.computeCarpetItem("rug", filled(x - 1, y - 1), filled(x, y - 1),
                    filled(x + 1, y - 1), filled(x - 1, y), filled(x + 1, y), filled(x - 1, y + 1),
                    filled(x, y + 1), filled(x + 1, y + 1));
                const QString actual = alignments.value(id - 300);
                if (actual != expected[y][x]) {
                    qCritical() << "Carpet piece at" << x << y << "is" << actual << "instead of" << expected[y][x];
                    return false;
                }
            }
        }
        return true;
    };
    return matches({"###", "###", "###"}, {{"cse", "s", "csw"}, {"e", "center", "w"}, {"cne", "n", "cnw"}})
        && matches({".##.", "####", "####", ".##."},
            {{"", "cse", "csw", ""}, {"cse", "dse", "dsw", "csw"}, {"cne", "dne", "dnw", "cnw"},
                {"", "cne", "cnw", ""}});
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    CHECK(carpetEdgesFollowRme());
    QTemporaryDir dir;
    QFile source(dir.filePath("brushes.json"));
    CHECK(source.open(QIODevice::WriteOnly));
    source.write(R"({"grounds":{},"walls":{"wall":{"lookid":100,"custom":"keep","items":{"6":[[100,1],[101,3],[102,0]],"9":[[103,1]],"16":[[104,1],[105,1]]}},"ambiguous":{"lookid":100,"items":{"9":[[100,1]]}}},"carpets":{"rug":{"lookid":200,"items":{"center":[[200,3],[201,7]],"cnw":[[202,1]]}}},"doors":{"door":{"custom":true},"120":{"brush":"wall","type":"normal","align":6,"to":121,"custom":"keep"},"121":{"brush":"wall","type":"normal","align":6,"to":120,"open":true},"122":{"brush":"ambiguous","type":"normal","align":9}},"doodads":{}})");
    source.close();
    BrushStore store;
    CHECK(store.loadForDir(dir.path()));
    MapBrushController activeBrush;
    activeBrush.wallBrush() = "wall";
    activeBrush.carpetBrush() = "rug";
    activeBrush.doodadBrush() = "learned";
    int renameCount = 0;
    QObject::connect(&store, &BrushStore::advancedBrushRenamed,
                     [&](const QString &kind, const QString &oldName, const QString &newName) {
        ++renameCount;
        activeBrush.renameBrush(kind, oldName, newName);
    });
    const auto wall = store.advancedBrushEdit("walls", "wall");
    CHECK(store.saveAdvancedBrush("walls", "wall", "wall", wall).value("success").toBool());
    CHECK(store.advancedBrushEdit("walls", "wall") == wall);
    CHECK(!store.saveAdvancedBrush("walls", "wall", "", wall).value("success").toBool());
    CHECK(!store.saveAdvancedBrush("walls", "ambiguous", "wall", wall).value("success").toBool());
    CHECK(renameCount == 0);
    int first = 0, second = 0;
    for (int i = 0; i < 3000; ++i) {
        const int id = store.computeWallItem("wall", false, true, true, false);
        CHECK(id == 100 || id == 101);
        first += id == 100; second += id == 101;
    }
    CHECK(first > 450 && first < 1050 && second > first);
    CHECK(store.advancedBrushEdit("walls", "wall").value("items").toMap().value("16").toList().size() == 2);
    const auto rug = store.advancedBrushEdit("carpets", "rug");
    CHECK(store.saveAdvancedBrush("carpets", "rug", "rug", rug).value("success").toBool());
    CHECK(store.computeCarpetItem("rug", true,true,true,true,true,true,true,true) >= 200);
    QVariantList tiles{QVariantMap{{"dx",0},{"dy",0},{"dz",0},{"items",QVariantList{100,101,999}}},
                       QVariantMap{{"dx",1},{"dy",0},{"dz",1},{"items",QVariantList{101,202}}}};
    auto learned = store.learnBrushSelection("walls", tiles);
    CHECK(learned.value("unassigned").toList().size() == 3); // 100 ambiguous, 999/202 unknown
    auto align = learned.value("draft").toMap().value("items").toMap();
    CHECK(align.value("6").toList().first().toList() == QVariantList({101,2}));
    CHECK(store.learnBrushSelection("carpets", tiles).value("draft").toMap().value("items").toMap().contains("cnw"));
    auto doodad = store.learnBrushSelection("doodads", tiles).value("draft").toMap();
    doodad.insert("custom", "preserved");
    auto alts = doodad.value("alternates").toList();
    alts.append(QVariantMap{{"singles",QVariantList{QVariant::fromValue(QVariantList{300,9}),QVariant::fromValue(QVariantList{301,0})}}, {"composites",QVariantList{}}});
    doodad.insert("alternates", alts);
    CHECK(store.saveAdvancedBrush("doodads", "learned", "", doodad).value("success").toBool());
    CHECK(store.advancedBrushEdit("doodads", "learned") == doodad);
    CHECK(store.doodadVariantCount("learned") == 2);
    CHECK(store.doodadVariantTiles("learned", 0).size() == 2);
    CHECK(store.doodadVariantTiles("learned", 0)[1].dz == 1);
    CHECK(store.doodadBrushForItem(300) == "learned");
    CHECK(store.doodadBrushForItem(301).isEmpty());
    CHECK(store.doodadBrushForServerId(300).isEmpty());
    auto invalid = doodad;
    invalid.insert("lookid", 1.5);
    CHECK(!store.saveAdvancedBrush("doodads", "learned", "learned", invalid).value("success").toBool());
    CHECK(store.advancedBrushEdit("doodads", "learned") == doodad);

    auto renamedWall = wall;
    renamedWall.insert("lookid", 103);
    CHECK(store.saveAdvancedBrush("walls", "  lava wall  ", "wall", renamedWall).value("success").toBool());
    CHECK(activeBrush.wallBrush() == "lava wall");
    CHECK(activeBrush.carpetBrush() == "rug" && activeBrush.doodadBrush() == "learned");
    CHECK(renameCount == 1);
    CHECK(store.advancedBrushEdit("walls", "wall").isEmpty());
    CHECK(store.advancedBrushEdit("walls", "lava wall") == renamedWall);
    CHECK(!store.advancedBrushNames("walls").contains("wall"));
    CHECK(store.wallBrushForServerId(101) == "lava wall");
    CHECK(store.wallBrushForServerId(120) == "lava wall");
    CHECK(store.wallBrushForServerId(121) == "lava wall");
    CHECK(store.wallBrushForServerId(122) == "ambiguous");
    CHECK(store.doorBrushItem(101, 120) == 120);
    CHECK(store.switchedDoorItem(120) == 121);
    CHECK(!store.saveAdvancedBrush("walls", "ambiguous", "lava wall", renamedWall).value("success").toBool());
    CHECK(!store.saveAdvancedBrush("walls", "other", "wall", renamedWall).value("success").toBool());
    CHECK(store.advancedBrushEdit("walls", "lava wall") == renamedWall);
    CHECK(store.saveAdvancedBrush("carpets", "red rug", "rug", rug).value("success").toBool());
    CHECK(activeBrush.carpetBrush() == "red rug" && activeBrush.wallBrush() == "lava wall");
    CHECK(renameCount == 2);
    CHECK(store.advancedBrushEdit("carpets", "rug").isEmpty());
    CHECK(store.carpetBrushForServerId(200) == "red rug");
    CHECK(store.computeCarpetItem("red rug", true,true,true,true,true,true,true,true) >= 200);
    CHECK(store.saveAdvancedBrush("doodads", "rock pile", "learned", doodad).value("success").toBool());
    CHECK(activeBrush.doodadBrush() == "rock pile");
    CHECK(renameCount == 3);
    CHECK(store.advancedBrushEdit("doodads", "learned").isEmpty());
    CHECK(store.doodadVariantCount("rock pile") == 2);
    CHECK(store.doodadVariantTiles("rock pile", 0)[1].dz == 1);

    BrushStore reload;
    CHECK(reload.loadForDir(dir.path()));
    CHECK(reload.advancedBrushEdit("doodads", "rock pile") == doodad);
    CHECK(reload.advancedBrushEdit("doodads", "learned").isEmpty());
    CHECK(reload.advancedBrushEdit("walls", "lava wall") == renamedWall);
    CHECK(reload.advancedBrushEdit("walls", "wall").isEmpty());
    CHECK(reload.advancedBrushEdit("carpets", "red rug") == rug);
    CHECK(reload.advancedBrushEdit("carpets", "rug").isEmpty());
    CHECK(reload.doorBrushItem(101, 120) == 120);
    CHECK(reload.doodadBrushForItem(300) == "rock pile");
    CHECK(source.open(QIODevice::ReadOnly));
    const auto doors = QJsonDocument::fromJson(source.readAll()).object().value("doors").toObject();
    CHECK(doors.contains("door"));
    CHECK(doors.value("120").toObject().value("brush").toString() == "lava wall");
    CHECK(doors.value("120").toObject().value("custom").toString() == "keep");
    source.close();
    // A failed disk write must leave the old name and its door links intact.
    CHECK(source.rename(dir.filePath("brushes-backup.json")));
    CHECK(QDir().mkdir(dir.filePath("brushes.json")));
    CHECK(!store.saveAdvancedBrush("walls", "unsaved rename", "lava wall", renamedWall).value("success").toBool());
    CHECK(renameCount == 3 && activeBrush.wallBrush() == "lava wall");
    CHECK(store.advancedBrushEdit("walls", "lava wall") == renamedWall);
    CHECK(store.advancedBrushEdit("walls", "unsaved rename").isEmpty());
    CHECK(store.wallBrushForServerId(120) == "lava wall");
    CHECK(QDir().rmdir(dir.filePath("brushes.json")));
    CHECK(source.rename(dir.filePath("brushes.json")));

    // The simple composer stores individual choices in the existing weighted picker.
    const QVariantList choices{QVariantMap{{"id",500},{"chance",1}},
                               QVariantMap{{"id",501},{"chance",3}},
                               QVariantMap{{"id",502},{"chance",0}}};
    BrushStore unloaded;
    CHECK(!unloaded.saveRandomDoodad("flowers", "Nature", choices, "").value("success").toBool());
    CHECK(store.saveRandomDoodad("flowers", "Nature", choices, "").value("success").toBool());
    CHECK(store.isPrefab("flowers"));
    CHECK(store.prefabsForPalette("Nature").size() == 1);
    CHECK(store.prefabEdit("flowers").value("mode").toString() == "random");
    CHECK(store.prefabEdit("flowers").value("items").toList() == choices);
    CHECK(store.doodadVariantCount("flowers") == 2);
    first = 0; second = 0;
    for (int i = 0; i < 10000; ++i) {
        const auto picked = store.pickDoodad("flowers");
        CHECK(picked.size() == 1 && picked[0].items.size() == 1);
        CHECK(picked[0].dx == 0 && picked[0].dy == 0 && picked[0].dz == 0);
        const int id = picked[0].items[0];
        CHECK(id == 500 || id == 501); // Disabled choice must never be placed.
        first += id == 500; second += id == 501;
    }
    CHECK(first > 2000 && first < 3000 && second > first * 2);
    CHECK(store.saveRandomDoodad("wild flowers", "Nature", choices, "flowers").value("success").toBool());
    CHECK(!store.isPrefab("flowers") && store.isPrefab("wild flowers"));
    CHECK(store.prefabEdit("wild flowers").value("items").toList() == choices);
    CHECK(!store.saveRandomDoodad("rock pile", "Nature", choices, "").value("success").toBool());
    CHECK(!store.saveRandomDoodad("wild flowers", "Nature", choices, "").value("success").toBool());
    CHECK(!store.saveRandomDoodad("bad", "", choices, "").value("success").toBool());
    for (const QVariantList &badChoices : {
             QVariantList{},
             QVariantList{QVariantMap{{"id",500},{"chance",0}}},
             QVariantList{QVariantMap{{"id",500},{"chance",-1}}},
             QVariantList{QVariantMap{{"id",500},{"chance",1000001}}},
             QVariantList{QVariantMap{{"id",500},{"chance",1.5}}},
             QVariantList{QVariantMap{{"id",65536},{"chance",1}}},
             QVariantList{QVariantMap{{"id",500},{"chance",1}}, QVariantMap{{"id",500},{"chance",3}}}}) {
        CHECK(!store.saveRandomDoodad("wild flowers", "Nature", badChoices, "wild flowers").value("success").toBool());
        CHECK(store.prefabEdit("wild flowers").value("items").toList() == choices);
    }
    CHECK(reload.loadForDir(dir.path()));
    CHECK(reload.prefabEdit("wild flowers").value("items").toList() == choices);
    const QVariantList onlySecond{QVariantMap{{"id",500},{"chance",0}}, QVariantMap{{"id",501},{"chance",1}}};
    CHECK(store.saveRandomDoodad("wild flowers", "Nature", onlySecond, "wild flowers").value("success").toBool());
    CHECK(store.prefabLookId("wild flowers") == 501);
    for (int i = 0; i < 100; ++i) CHECK(store.pickDoodad("wild flowers")[0].items[0] == 501);
    CHECK(source.rename(dir.filePath("brushes-backup.json")));
    CHECK(QDir().mkdir(dir.filePath("brushes.json")));
    CHECK(!store.saveRandomDoodad("unsaved flowers", "Nature", choices, "wild flowers").value("success").toBool());
    CHECK(store.prefabEdit("wild flowers").value("items").toList() == onlySecond);
    CHECK(!store.isPrefab("unsaved flowers"));
    QStringList failures;
    QObject::connect(&store, &BrushStore::saveFailed, [&](const QString &error) { failures.append(error); });
    CHECK(!store.savePrefab("unsaved room", "Structures", tiles) && !store.isPrefab("unsaved room"));
    CHECK(!store.deletePrefab("wild flowers") && store.isPrefab("wild flowers"));
    CHECK(!store.deleteWallBrush("lava wall") && !store.advancedBrushEdit("walls", "lava wall").isEmpty());
    CHECK(!store.saveGroundBrush("grass", 1, {QVariantMap{{"id", 100}, {"chance", 1}}}, {}, {}));
    CHECK(!store.isGroundBrush("grass"));
    CHECK(failures.size() == 4 && !failures.contains(QString()));
    CHECK(QDir().rmdir(dir.filePath("brushes.json")));
    CHECK(source.rename(dir.filePath("brushes.json")));

    // Existing fixed compositions retain their tile stacks and offsets.
    CHECK(store.savePrefab("room", "Structures", tiles));
    CHECK(store.prefabEdit("room").value("mode").toString() != "random");
    CHECK(store.doodadPreviewTiles("room").size() == 2);
    CHECK(store.doodadPreviewTiles("room")[0].items == QVector<int>({100,101,999}));
    CHECK(store.doodadPreviewTiles("room")[1].dz == 1);

    // A taken name is refused; only editing the prefab itself may replace or rename it.
    const QVariantList chair{QVariantMap{{"dx", 0}, {"dy", 0}, {"dz", 0}, {"items", QVariantList{102}}}};
    CHECK(!store.savePrefab("room", "Furniture", chair) && !store.errorString().isEmpty());
    CHECK(!store.savePrefab("rock pile", "Furniture", chair));
    CHECK(store.savePrefab("chair", "Furniture", chair));
    CHECK(!store.savePrefab("room", "Furniture", chair, "chair") && store.isPrefab("chair"));
    CHECK(store.doodadPreviewTiles("room").size() == 2);
    CHECK(store.savePrefab("stool", "Furniture", chair, "chair"));
    CHECK(!store.isPrefab("chair") && store.isPrefab("stool"));
    CHECK(reload.loadForDir(dir.path()) && reload.isPrefab("stool") && !reload.isPrefab("chair"));

    QTemporaryDir damaged;
    QFile damagedFile(damaged.filePath("brushes.json"));
    const QByteArray contents = R"({"grounds":{"grass":{"lookid":1},})";
    CHECK(damagedFile.open(QIODevice::WriteOnly) && damagedFile.write(contents) == contents.size());
    damagedFile.close();
    BrushStore unreadable;
    CHECK(!unreadable.loadForDir(damaged.path()));
    CHECK(!unreadable.savePrefab("room", "Structures", tiles));
    CHECK(unreadable.errorString().contains("could not be read"));
    CHECK(damagedFile.open(QIODevice::ReadOnly) && damagedFile.readAll() == contents);
    damagedFile.close();
    CHECK(damagedFile.remove());
    CHECK(!unreadable.loadForDir(damaged.path()));
    CHECK(unreadable.savePrefab("room", "Structures", tiles));
    qInfo() << "Advanced brushes: round trips, renaming, validation, learning and weighted picking passed";
    return 0;
}
