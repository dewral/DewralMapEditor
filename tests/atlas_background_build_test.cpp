#include "mapatlasservice.h"
#include "creaturestore.h"
#include "datreader.h"
#include "dmedatadir.h"
#include "otbreader.h"
#include "sprreader.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QDebug>

#include <thread>

namespace {

void appendU16(QByteArray &data, quint16 value)
{
    data.append(static_cast<char>(value & 0xff));
    data.append(static_cast<char>((value >> 8) & 0xff));
}

void appendU32(QByteArray &data, quint32 value)
{
    data.append(static_cast<char>(value & 0xff));
    data.append(static_cast<char>((value >> 8) & 0xff));
    data.append(static_cast<char>((value >> 16) & 0xff));
    data.append(static_cast<char>((value >> 24) & 0xff));
}

bool require(bool condition, const char *message)
{
    if (condition) return true;
    qCritical().noquote() << message;
    return false;
}

bool writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

bool checkCreatureItemOutfits(const QTemporaryDir &directory)
{
    QByteArray datData;
    appendU32(datData, 0x12345678);
    appendU16(datData, 5711);
    datData.append(QByteArray(6, '\0')); // No outfits, effects or missiles.
    for (int clientId = 100; clientId <= 5711; ++clientId) {
        datData.append(static_cast<char>(0xff)); // End of flags.
        datData.append(QByteArray(7, '\1')); // Size, layers, patterns, frames.
        appendU16(datData, clientId == 100 ? 1 : clientId >= 5710 ? 2 : 0);
    }

    QByteArray otbData("OTBI");
    otbData.append(static_cast<char>(0xfe));
    otbData.append(QByteArray(5, '\0')); // Root type and flags.
    QByteArray item(5, '\0'); // Item group and flags.
    item.append(static_cast<char>(0x10));
    appendU16(item, 2);
    appendU16(item, 5710); // Server ID.
    item.append(static_cast<char>(0x11));
    appendU16(item, 2);
    appendU16(item, 100); // Different client ID.
    otbData.append(static_cast<char>(0xfe));
    for (char byte : item) {
        if (static_cast<uchar>(byte) >= 0xfd) otbData.append(static_cast<char>(0xfd));
        otbData.append(byte);
    }
    otbData.append(QByteArray(2, static_cast<char>(0xff)));

    const QString datPath = directory.filePath(QStringLiteral("creature.dat"));
    const QString otbPath = directory.filePath(QStringLiteral("creature.otb"));
    const QString monsterPath = directory.filePath(QStringLiteral("monster.xml"));
    if (!require(writeFile(datPath, datData) && writeFile(otbPath, otbData)
                     && writeFile(monsterPath, QByteArrayLiteral(
                         "<monster name=\"Item Monster\">"
                         "<look typeex=\"5710\" corpse=\"8311\"/></monster>")),
                 "Could not write creature item outfit fixtures")) return false;

    DatReader dat;
    dat.setClientVersion(860);
    OtbReader otb;
    if (!require(dat.loadFile(datPath) && otb.loadFile(otbPath),
                 "Could not load creature item outfit fixtures")) return false;

    QDir().mkpath(dmeDataDir());
    QTemporaryDir profileDirectory(QDir(dmeDataDir()).filePath(
        QStringLiteral("creature-atlas-test-XXXXXX")));
    if (!require(profileDirectory.isValid(), "Could not create creature profile")) return false;
    const QString profile = QFileInfo(profileDirectory.path()).fileName();
    CreatureStore creatures;
    creatures.loadForDir(profile);
    if (!require(creatures.importOtFile(monsterPath).value(QStringLiteral("success")).toBool(),
                 "Could not import creature with a server item outfit")) return false;
    if (!require(MapAtlasService::collectSpriteIds(QVector<uint16_t>{}, &otb, &dat,
                         &creatures, 0) == QSet<uint32_t>{1},
                 "Creature atlas must resolve server ID 5710 to client ID 100")) return false;

    if (!require(creatures.saveCreature({}, false, QStringLiteral("Unmapped Item"), false,
                                        0, 5711, 0, 0, 0, 0)
                     && creatures.loadForDir(profile),
                 "Could not reload creatures with item outfits")) return false;
    return require(MapAtlasService::collectSpriteIds(QVector<uint16_t>{}, &otb, &dat,
                       &creatures, 0) == QSet<uint32_t>{1},
                   "Reloaded and unmapped server outfits must never use a client ID directly");
}

}

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    QTemporaryDir directory;
    if (!require(directory.isValid(), "Could not create temporary directory")) return 1;
    if (!checkCreatureItemOutfits(directory)) return 1;

    QByteArray fileData;
    appendU32(fileData, 0x12345678);
    appendU16(fileData, 2);
    appendU32(fileData, 14);
    appendU32(fileData, 26);
    fileData.append(QByteArray(3, '\0'));
    appendU16(fileData, 7);
    appendU16(fileData, 0);
    appendU16(fileData, 1);
    fileData.append(static_cast<char>(20));
    fileData.append(static_cast<char>(40));
    fileData.append(static_cast<char>(60));
    fileData.append(QByteArray(3, '\0'));
    appendU16(fileData, 7);
    appendU16(fileData, 0);
    appendU16(fileData, 1);
    fileData.append(static_cast<char>(70));
    fileData.append(static_cast<char>(80));
    fileData.append(static_cast<char>(90));

    const QString path = directory.filePath(QStringLiteral("background.spr"));
    QFile file(path);
    if (!require(file.open(QIODevice::WriteOnly), "Could not create test SPR")) return 1;
    if (!require(file.write(fileData) == fileData.size(), "Could not write test SPR")) return 1;
    file.close();

    MapAtlasService atlas;
    QString error;
    std::thread worker([&] {
        SprReader decoder;
        if (!decoder.loadFile(path)) {
            error = decoder.errorString();
            return;
        }
        atlas.addSprites(&decoder, QSet<uint32_t>{1});
    });
    worker.join();

    if (!require(error.isEmpty(), "Background SPR decoder rejected test data")) return 1;
    if (!require(atlas.spriteCount() == 1, "Atlas has an invalid sprite count")) return 1;
    if (!require(atlas.slotForSprite(1) == 0, "Sprite was not assigned to the first slot")) return 1;
    if (!require(!atlas.image().isNull(), "Background atlas image is empty")) return 1;
    const QColor pixel = atlas.image().pixelColor(0, 0);
    if (!require(pixel.red() == 20 && pixel.green() == 40 && pixel.blue() == 60
                 && pixel.alpha() == 255,
                 "Decoded atlas pixel differs from the SPR data")) return 1;

    const auto firstUpload = atlas.uploadSince(0, 0);
    const int reusedCount = atlas.spriteCount();
    SprReader reuseDecoder;
    if (!reuseDecoder.loadFile(path)) return 1;
    atlas.addSprites(&reuseDecoder, QSet<uint32_t>{1});
    if (!require(atlas.spriteCount() == reusedCount,
                 "Reusing a client atlas must not duplicate existing sprites")) return 1;
    if (!require(firstUpload.image.size() == atlas.image().size(),
                 "New renderer did not receive a complete atlas")) return 1;
    MapAtlasService incremental = atlas;
    SprReader incrementalDecoder;
    if (!require(incrementalDecoder.loadFile(path),
                 "Incremental SPR decoder rejected test data")) return 1;
    if (!require(!incremental.addSprites(&incrementalDecoder, QSet<uint32_t>{2}),
                 "Incremental sprite unexpectedly resized the atlas")) return 1;
    atlas.adoptBuilt(std::move(incremental));

    const auto adopted = atlas.uploadSince(firstUpload.epoch, firstUpload.spriteCount);
    if (!require(!adopted.image.isNull() && adopted.epoch != firstUpload.epoch,
                 "Atlas adoption did not invalidate existing renderer snapshots")) return 1;
    const QColor patchPixel = adopted.image.pixelColor(32, 0);
    if (!require(patchPixel.red() == 70 && patchPixel.green() == 80
                 && patchPixel.blue() == 90 && patchPixel.alpha() == 255,
                 "Incremental atlas patch differs from the SPR data")) return 1;

    MapAtlasService fastAtlas;
    SprReader fastDecoder;
    if (!require(fastDecoder.loadFile(path),
                 "Fast incremental SPR decoder rejected test data")) return 1;
    fastAtlas.addSprites(&fastDecoder, QSet<uint32_t>{1});
    const auto fastInitial = fastAtlas.uploadSince(0, 0);
    const auto secondSprite = fastDecoder.loadSpriteUncached(2);
    if (!require(secondSprite && !secondSprite->image.isNull(),
                 "Could not decode fast incremental sprite")) return 1;
    QVector<MapAtlasService::DecodedSprite> decoded;
    decoded.push_back({2, secondSprite->image});
    if (!require(fastAtlas.addDecodedSprites(std::move(decoded)),
                 "Fast incremental sprite could not be appended")) return 1;
    const auto updateA = fastAtlas.uploadSince(fastInitial.epoch, fastInitial.spriteCount);
    const auto updateB = fastAtlas.uploadSince(fastInitial.epoch, fastInitial.spriteCount);
    if (!require(updateA.image.height() == 32 && fastAtlas.slotForSprite(2) == 1,
                 "Fast incremental atlas did not produce a row upload")) return 1;
    if (!require(updateA.image == updateB.image && updateA.image.pixelColor(32, 0) == patchPixel,
                 "One renderer consumed another window's atlas update")) return 1;
    if (!require(fastAtlas.uploadSince(updateA.epoch, updateA.spriteCount).image.isNull(),
                 "Unchanged atlas generated a redundant upload")) return 1;
    const auto lateWindow = fastAtlas.uploadSince(0, 0);
    if (!require(lateWindow.image.size() == fastAtlas.image().size()
                 && lateWindow.image.pixelColor(32, 0) == patchPixel,
                 "Late preview or recreated device could not recover the atlas")) return 1;
    fastAtlas.reset();
    const auto empty = fastAtlas.uploadSince(updateA.epoch, updateA.spriteCount);
    if (!require(empty.size == QSize(1, 1) && empty.image.pixelColor(0, 0).alpha() == 0,
                 "Atlas reset retained stale sprite pixels")) return 1;
    return 0;
}
