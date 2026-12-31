#include "aiconnection.h"
#include "aishape.h"
#include "brushstore.h"
#include "itemsxmlreader.h"
#include "mapview.h"
#include "mcpprotocol.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QMouseEvent>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>
#include <numeric>

namespace {
constexpr int Grass = 100;
constexpr int Dirt = 101;
constexpr int Wall = 102;
constexpr int Gem = 103;
constexpr int FirstBorder = 104;
constexpr int NorthWestBorder = FirstBorder + 8;
constexpr int NorthEastBorder = FirstBorder + 9;
constexpr int SouthEastBorder = FirstBorder + 10;
constexpr int SouthWestBorder = FirstBorder + 11;
constexpr int TallGrass = 116;
constexpr int Hole = 117;
constexpr int StairsNorth = 118;
constexpr int BrickHorizontal = 119;
constexpr int BrickVertical = 120;
constexpr int BrickPole = 121;
constexpr int BrickCorner = 122;
constexpr int ClosedDoor = 123;
constexpr int OpenDoor = 124;
constexpr int Torch = 125;
constexpr int Window = 126;
constexpr int CounterWest = 127;
constexpr int CounterEast = 128;
constexpr int Rock = 129;
constexpr int RockEdge = 130;
constexpr int Tiles = 131;
constexpr int Shore = 132;
constexpr int Sea = 133;

void appendU16(QByteArray &data, quint16 value)
{
    data.append(static_cast<char>(value & 0xff));
    data.append(static_cast<char>(value >> 8));
}

void appendU32(QByteArray &data, quint32 value)
{
    appendU16(data, value & 0xffff);
    appendU16(data, value >> 16);
}

bool writeFile(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

/**
 * Writes a synthetic 8.60 client: three grounds, a wall, a stackable item, twelve border pieces, a way down
 * and up, a brick wall with a door, a torch, and a sea with a shore that is a ground itself.
 */
bool writeClient(const QTemporaryDir &directory)
{
    const QByteArray ground("\0\x64\0", 3);
    QList<QByteArray> flags{ground, ground, "\x02", "\x05"};
    QList<QColor> colors{QColor(0, 160, 0), QColor(120, 80, 40), QColor(150, 150, 150), QColor(200, 0, 60)};
    flags.append("\x01\x0c");
    flags += QList<QByteArray>(TallGrass - FirstBorder - 1, "\x01");
    const QByteArray solid("\x0c"), light("\x15\5\0\xd7\0", 5);
    // Rock is drawn one tile to the north-west of its own.
    const QByteArray rock = ground + solid + QByteArray("\x18\x20\0\x20\0", 5);
    flags += QList<QByteArray>{ground, ground, "", solid, solid, solid, solid, solid, "", light, solid, solid,
        solid, rock, "\x01", ground, ground, ground + solid};
    colors += QList<QColor>(flags.size() - colors.size(), QColor(0, 200, 0));
    QByteArray dat, otb("OTBI"), spr;
    appendU32(dat, 0x12345678);
    appendU16(dat, static_cast<quint16>(99 + flags.size()));
    dat.append(QByteArray(6, '\0'));
    otb.append('\xfe').append(QByteArray(5, '\0'));
    appendU32(spr, 0x12345678);
    appendU16(spr, static_cast<quint16>(colors.size()));
    constexpr int kSpriteBytes = 3 + 2 + 4 + 1024 * 3;
    for (int i = 0; i < flags.size(); ++i) {
        dat.append(flags[i]).append('\xff').append(QByteArray(7, '\1'));
        appendU16(dat, static_cast<quint16>(i + 1));

        const quint16 id = static_cast<quint16>(Grass + i);
        QByteArray item(1, '\0');
        appendU32(item, id == Gem ? 1u << 7 : 0);
        for (char attribute : {'\x10', '\x11'}) {
            item.append(attribute);
            appendU16(item, 2);
            appendU16(item, id);
        }
        otb.append('\xfe').append(item).append('\xff');
        appendU32(spr, static_cast<quint32>(6 + 4 * colors.size() + i * kSpriteBytes));
    }
    otb.append('\xff');
    for (const QColor &color : colors) {
        spr.append(QByteArray(3, '\0'));
        appendU16(spr, 4 + 1024 * 3);
        appendU16(spr, 0);
        appendU16(spr, 1024);
        const char pixel[] = {static_cast<char>(color.red()), static_cast<char>(color.green()),
            static_cast<char>(color.blue())};
        for (int i = 0; i < 1024; ++i) spr.append(pixel, 3);
    }
    const QByteArray xml
        = "<items><item id=\"100\" name=\"grass\"/><item id=\"101\" name=\"dirt\"/>"
          "<item id=\"102\" name=\"stone wall\"/><item id=\"103\" name=\"ruby\"/>"
          "<item id=\"117\" name=\"hole\"><attribute key=\"floorchange\" value=\"down\"/></item>"
          "<item id=\"118\" name=\"stairs\"><attribute key=\"floorchange\" value=\"north\"/>"
          "</item></items>";
    return writeFile(directory.filePath("Tibia.dat"), dat) && writeFile(directory.filePath("Tibia.spr"), spr)
        && writeFile(directory.filePath("items.otb"), otb) && writeFile(directory.filePath("items.xml"), xml);
}

/** Grass borders every other ground; each piece is a separate item in the order used by BrushStore. */
bool writeBrushes(const QTemporaryDir &directory)
{
    return writeFile(directory.filePath("brushes.json"), R"({
        "borders": {"1": [0, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115],
                    "2": [0, 130, 130, 130, 130, 130, 130, 130, 130, 130, 130, 130, 130],
                    "3": [0, 132, 132, 132, 132, 132, 132, 132, 132, 132, 132, 132, 132]},
        "grounds": {
            "grass": {"zorder": 2, "lookid": 100, "items": [[100, 3], [116, 1], [60000, 5]],
                      "borders": [{"align": "outer", "to": "*", "border": "1"}]},
            "rock": {"zorder": 4, "lookid": 129, "items": [[129, 1]],
                     "borders": [{"align": "inner", "to": "*", "border": "2"},
                                 {"align": "inner", "to": "", "border": "2"}]},
            "tiles": {"zorder": 3, "lookid": 131, "items": [[131, 1]], "borders": [], "friends": ["*"]},
            "sea": {"zorder": 5, "lookid": 133, "items": [[133, 1]],
                    "borders": [{"align": "outer", "to": "*", "border": "3"}]},
            "dirt": {"zorder": 1, "lookid": 101, "items": [[101, 1]], "borders": []}},
        "carpets": {"rug": {"lookid": 103, "items": {"center": [[103, 1]], "n": [[60000, 1]]}}},
        "walls": {"brick": {"lookid": 119, "items": {"6": [[119, 1]], "9": [[120, 1]], "0": [[121, 1]],
                                                     "3": [[122, 1]]}}},
        "doors": {"123": {"to": 124, "open": false, "brush": "brick", "align": 6, "type": "normal"},
                  "126": {"to": 0, "open": true, "brush": "brick", "align": 6, "type": "window"},
                  "124": {"to": 123, "open": true, "brush": "brick", "align": 6, "type": "normal"}},
        "doodads": {"ramp": {"lookid": 118, "alternates": [{"singles": [], "composites": [{"chance": 1,
            "tiles": [{"dx": 0, "dy": 0, "dz": 0, "items": [118]}, {"dx": 0, "dy": 1, "dz": 0, "items": [103]},
                      {"dx": 0, "dy": 0, "dz": -1, "items": [117]}]}]}]},
            "camp": {"lookid": 125, "alternates": [
            {"singles": [[125, 1]], "composites": []},
            {"singles": [], "composites": [{"chance": 1, "tiles": [
                {"dx": 0, "dy": 0, "dz": 0, "items": [125]}, {"dx": 1, "dy": 0, "dz": 0, "items": [103]}]}]}]}},
        "tables": {"desk": {"lookid": 102, "items": {"alone": [[102, 1]]}},
                   "counter": {"lookid": 127, "items": {"west": [[127, 1]], "east": [[128, 1]]}}}})");
}

QJsonObject paint(const char *brush, int x, int y, int width, int height)
{
    return {{"type", "set_ground"}, {"brush", brush}, {"x", x}, {"y", y}, {"z", 7}, {"width", width},
        {"height", height}};
}

QJsonObject operation(const char *type, int x, int y, int width, int height, int itemId = 0)
{
    QJsonObject result{{"type", type}, {"x", x}, {"y", y}, {"z", 7}, {"width", width}, {"height", height}};
    if (itemId) result.insert("item_id", itemId);
    return result;
}

QJsonObject proposal(const QJsonArray &operations)
{
    return {{"summary", "Test change"}, {"operations", operations}};
}

QString text(const QJsonObject &result)
{
    return result.value("content").toArray().first().toObject().value("text").toString();
}

bool failed(const QJsonObject &result)
{
    return result.value("isError").toBool();
}

QByteArray request(const QString &method, const QJsonObject &params = {}, int id = 1)
{
    return QJsonDocument(QJsonObject{{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}})
               .toJson(QJsonDocument::Compact)
        + '\n';
}

QJsonObject parsed(const QByteArray &line)
{
    return QJsonDocument::fromJson(line).object();
}

QVector<int> itemIds(const OtbmReader &map, int x, int y, int z = 7)
{
    QVector<int> ids;
    if (const OtbmTile *tile = map.tileAt(x, y, z))
        for (const OtbmMapItem &item : tile->items) ids.append(item.server_id);
    return ids;
}

/** Selects and paints tiles the way the user does, with the mouse. */
class SelectableMapView : public MapView {
public:
    /** Drags with Shift. */
    void selectBox(const QRect &tiles)
    {
        setSelectionMode(true);
        const QPointF first = pixel(tiles.topLeft()), last = pixel(tiles.bottomRight());
        QMouseEvent press(
            QEvent::MouseButtonPress, first, first, Qt::LeftButton, Qt::LeftButton, Qt::ShiftModifier);
        QMouseEvent move(QEvent::MouseMove, last, last, Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
        QMouseEvent release(
            QEvent::MouseButtonRelease, last, last, Qt::LeftButton, Qt::NoButton, Qt::ShiftModifier);
        mousePressEvent(&press);
        mouseMoveEvent(&move);
        advancePointerFrame();
        mouseReleaseEvent(&release);
    }

    bool paintTile(const QString &groundBrush, const QPoint &tile)
    {
        setSelectionMode(false);
        if (!useGroundBrushName(groundBrush)) return false;
        const QPointF place = pixel(tile);
        QMouseEvent press(
            QEvent::MouseButtonPress, place, place, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent release(
            QEvent::MouseButtonRelease, place, place, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        mousePressEvent(&press);
        mouseReleaseEvent(&release);
        return true;
    }

private:
    QPointF pixel(const QPoint &tile) const
    {
        return QPointF(
            (tile.x() + 0.5 - renderOriginX()) * tileSize(), (tile.y() + 0.5 - renderOriginY()) * tileSize());
    }
};
}

class AiConnectionTest : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanup();

    void protocolHandshake();
    void protocolStateless();
    void protocolErrors();

    void readsMap();
    void findsItems();
    void drawsMap();
    void proposalIsPreviewOnly();
    void appliesAsOneUndoStep();
    void rejects();
    void keepsStackOrderAndAttributes();
    void limitsToSelection();
    void allowsEmptySelectedArea();
    void protectsContent();
    void refusesInvalidOperations();
    void refusesOutdatedProposal();
    void dropsProposalWithDocument();
    void readOnlyAndAutomaticModes();
    void listsBrushes();
    void paintsGroundWithBrushChances();
    void addsBorders();
    void putsShoresBelowOtherBorders();
    void keepsHandmadeBorders();
    void keepsBordersInsideLimits();
    void joinsWallsAndDoors();
    void reportsPiecesThatDoNotFit();
    void readsProposals();
    void leavesOutBordersOfSingleOperations();
    void repeatsRandomChoicesWithSeed();
    void drawsNaturalShapes();
    void bendsLongEdges();
    void buildsRamps();
    void leavesLedges();
    void limitsChangesToGround();
    void clearsBouldersFromStairs();
    void keepsPathsClear();
    void keepsLandingsClear();
    void edgesRockBesideFloors();
    void refreshesTilesBeforeListeners();
    void countsFromOrigin();
    void findsDetoursAndGoals();
    void drawsPlans();
    void reportsOneWayStairs();
    void draftsStayHidden();
    void changesEveryFloorOfTheSelection();
    void checksAccess();
    void findsStraightBorders();
    void findsUnfinishedEdges();
    void drawsLightAndFloorsBelow();
    void showsItems();
    void bridgeProgram();

private:
    void useBrushes()
    {
        m_view->setBrushStore(&m_borderBrushes);
        m_connection = std::make_unique<AiConnection>(&m_borderBrushes);
        m_connection->setMapView(m_view.get());
        m_connection->setSelectionOnly(false);
    }

    QJsonObject propose(const QJsonArray &operations)
    {
        return m_connection->callTool("propose_changes", proposal(operations));
    }

    QTemporaryDir m_directory;
    OtbReader m_otb;
    DatReader m_dat;
    SprReader m_spr;
    ItemsXmlReader m_xml;
    BrushStore m_brushes;
    BrushStore m_borderBrushes;
    std::unique_ptr<OtbmReader> m_map;
    std::unique_ptr<SelectableMapView> m_view;
    std::unique_ptr<AiConnection> m_connection;
};

void AiConnectionTest::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QCoreApplication::setOrganizationName("DewralTests");
    QCoreApplication::setApplicationName("AiConnectionTest");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_directory.path());
    qputenv("DME_MCP_SERVER", "dme-ai-test-" + QByteArray::number(QCoreApplication::applicationPid()));

    QVERIFY(writeClient(m_directory) && writeBrushes(m_directory));
    QVERIFY(m_borderBrushes.loadForDir(m_directory.path()));
    m_dat.setClientVersion(860);
    m_otb.setDatReader(&m_dat);
    m_otb.setItemsXml(&m_xml);
    QVERIFY(m_dat.loadFile(m_directory.filePath("Tibia.dat")));
    QVERIFY(m_spr.loadFile(m_directory.filePath("Tibia.spr")));
    QVERIFY(m_otb.loadFile(m_directory.filePath("items.otb")));
    QVERIFY(m_xml.loadFile(m_directory.filePath("items.xml")));
}

void AiConnectionTest::init()
{
    QSettings().clear();
    m_map = std::make_unique<OtbmReader>();
    m_map->newMap(256, 256, 860, 2, 22);
    m_view = std::make_unique<SelectableMapView>();
    m_view->setOtb(&m_otb);
    m_view->setDat(&m_dat);
    m_view->setSpr(&m_spr);
    m_view->setOtbm(m_map.get());
    m_view->setBrushStore(&m_brushes);
    for (int y = 10; y < 14; ++y)
        for (int x = 10; x < 14; ++x) m_view->placeItemAt(x, y, Grass);
    QTRY_VERIFY(!m_view->atlasBuilding());
    m_connection = std::make_unique<AiConnection>(&m_brushes);
    m_connection->setMapView(m_view.get());
    m_connection->setSelectionOnly(false);
}

void AiConnectionTest::cleanup()
{
    m_connection.reset();
    m_view.reset();
    m_map.reset();
}

void AiConnectionTest::protocolHandshake()
{
    QString client;
    Mcp::Session session(
        "1.2.3", [](const QString &tool, const QJsonObject &) { return Mcp::textResult(tool); },
        [&](const QString &name) { client = name; });
    const QJsonObject parameters{{"protocolVersion", "2025-06-18"},
        {"clientInfo", QJsonObject{{"name", "claude-code"}, {"version", "2"}}}};
    const QJsonObject result
        = parsed(session.handleLine(request("initialize", parameters))).value("result").toObject();
    QCOMPARE(result.value("protocolVersion").toString(), "2025-06-18");
    QCOMPARE(result.value("serverInfo").toObject().value("version").toString(), "1.2.3");
    QVERIFY(result.value("capabilities").toObject().contains("tools"));
    QCOMPARE(client, "claude-code");
    QVERIFY(session.handleLine(R"({"jsonrpc":"2.0","method":"notifications/initialized"})").isEmpty());

    const QJsonObject unknownVersion
        = parsed(session.handleLine(request("initialize", {{"protocolVersion", "1999-01-01"}})))
              .value("result")
              .toObject();
    QCOMPARE(unknownVersion.value("protocolVersion").toString(), "2025-11-25");

    const QJsonObject listed = parsed(session.handleLine(request("tools/list"))).value("result").toObject();
    QCOMPARE(listed.value("tools").toArray().size(), 9);
    QVERIFY(!listed.contains("resultType"));
    const QJsonObject called
        = parsed(session.handleLine(request("tools/call", {{"name", "get_map_info"}}, 7)));
    QCOMPARE(called.value("id").toInt(), 7);
    QCOMPARE(text(called.value("result").toObject()), "get_map_info");
    QVERIFY(parsed(session.handleLine(request("ping"))).value("result").toObject().isEmpty());
}

void AiConnectionTest::protocolStateless()
{
    QString client;
    Mcp::Session session(
        "1.2.3", [](const QString &tool, const QJsonObject &) { return Mcp::textResult(tool); },
        [&](const QString &name) { client = name; });
    const auto parameters = [](const QString &version, QJsonObject values = {}) {
        values.insert("_meta",
            QJsonObject{{"io.modelcontextprotocol/protocolVersion", version},
                {"io.modelcontextprotocol/clientInfo", QJsonObject{{"name", "codex"}, {"version", "1"}}},
                {"io.modelcontextprotocol/clientCapabilities", QJsonObject{}}});
        return values;
    };
    const QJsonObject discovered
        = parsed(session.handleLine(request("server/discover", parameters("2026-07-28"))))
              .value("result")
              .toObject();
    QCOMPARE(discovered.value("supportedVersions").toArray(), QJsonArray{"2026-07-28"});
    QCOMPARE(client, "codex");
    const QJsonObject listed = parsed(session.handleLine(request("tools/list", parameters("2026-07-28"))))
                                   .value("result")
                                   .toObject();
    QCOMPARE(listed.value("resultType").toString(), "complete");
    QVERIFY(listed.value("ttlMs").toInt() > 0);
    const QJsonObject called
        = parsed(session.handleLine(request("tools/call", parameters("2026-07-28", {{"name", "view_map"}}))))
              .value("result")
              .toObject();
    QCOMPARE(called.value("resultType").toString(), "complete");
    const QJsonObject refused = parsed(session.handleLine(request("tools/list", parameters("2030-01-01"))))
                                    .value("error")
                                    .toObject();
    QCOMPARE(refused.value("code").toInt(), -32022);
    QCOMPARE(refused.value("data").toObject().value("requested").toString(), "2030-01-01");
}

void AiConnectionTest::protocolErrors()
{
    Mcp::Session session("1", [](const QString &, const QJsonObject &) { return QJsonObject{}; });
    const auto code = [&](const QByteArray &line) {
        return parsed(session.handleLine(line)).value("error").toObject().value("code").toInt();
    };
    QCOMPARE(code("{broken"), -32700);
    QCOMPARE(code("[]"), -32600);
    QCOMPARE(code(request("resources/list")), -32601);
    QCOMPARE(code(request("tools/call", {{"name", "delete_map"}})), -32602);
    QVERIFY(session.handleLine("\n").isEmpty());
}

void AiConnectionTest::readsMap()
{
    m_view->placeItemAt(11, 10, Wall);
    const QString read = text(
        m_connection->callTool("read_area", {{"x", 9}, {"y", 10}, {"z", 7}, {"width", 3}, {"height", 2}}));
    QVERIFY2(read.contains("y=10: . 100 100+102\n"), qPrintable(read));
    QVERIFY2(read.contains("102 stone wall"), qPrintable(read));
    QVERIFY(failed(m_connection->callTool(
        "read_area", {{"x", 0}, {"y", 0}, {"z", 7}, {"width", 100}, {"height", 100}})));
    const QString info = text(m_connection->callTool("get_map_info", {}));
    QVERIFY2(info.contains("256 x 256 tiles") && info.contains("none yet"), qPrintable(info));
}

void AiConnectionTest::findsItems()
{
    QCOMPARE(text(m_connection->callTool("find_items", {{"name", "wall"}})), "102 stone wall");
    QCOMPARE(text(m_connection->callTool("find_items", {{"item_id", Grass}})), "100 grass [ground]");
    QVERIFY(failed(m_connection->callTool("find_items", {})));
}

void AiConnectionTest::drawsMap()
{
    QVERIFY(!failed(propose({operation("set_ground", 11, 10, 1, 1, Dirt)})));
    const auto colorAt = [&](bool withProposal, int column) {
        const QJsonObject result = m_connection->callTool("view_map",
            {{"x", 10}, {"y", 10}, {"z", 7}, {"width", 4}, {"height", 4}, {"proposal", withProposal}});
        const QJsonObject image = result.value("content").toArray().at(1).toObject();
        const QImage picture
            = QImage::fromData(QByteArray::fromBase64(image.value("data").toString().toLatin1()), "PNG");
        return picture.pixelColor(
            picture.width() - 4 * 32 + column * 32 + 16, picture.height() - 4 * 32 + 16);
    };
    QCOMPARE(colorAt(true, 0), QColor(0, 160, 0));
    QCOMPARE(colorAt(true, 1), QColor(120, 80, 40));
    QCOMPARE(colorAt(false, 1), QColor(0, 160, 0));
}

void AiConnectionTest::proposalIsPreviewOnly()
{
    const int undoCount = m_map->undoCount();
    const QJsonObject result = propose({operation("set_ground", 10, 10, 2, 2, Dirt)});
    QVERIFY2(!failed(result), qPrintable(text(result)));
    QCOMPARE(m_connection->proposal().value("tiles").toInt(), 4);
    QVERIFY(m_view->luaPreviewActive());
    QCOMPARE(itemIds(*m_map, 10, 10), QVector<int>{Grass});
    QCOMPARE(m_map->undoCount(), undoCount);
    m_connection->setProposalShown(false);
    QVERIFY(!m_view->luaPreviewActive());
    QCOMPARE(m_connection->proposal().value("tiles").toInt(), 4);
    m_connection->setProposalShown(true);
    QVERIFY(m_view->luaPreviewActive());
}

void AiConnectionTest::appliesAsOneUndoStep()
{
    const int undoCount = m_map->undoCount();
    propose({operation("set_ground", 10, 10, 2, 2, Dirt), operation("add_item", 20, 20, 1, 1, Wall)});
    QCOMPARE(m_connection->applyProposal(), QString());
    QCOMPARE(itemIds(*m_map, 11, 11), QVector<int>{Dirt});
    QCOMPARE(itemIds(*m_map, 20, 20), QVector<int>{Wall});
    QCOMPARE(m_map->undoCount(), undoCount + 1);
    QVERIFY(m_connection->proposal().isEmpty());
    QVERIFY(!m_view->luaPreviewActive());
    QVERIFY(text(m_connection->callTool("get_map_info", {})).contains("applied to the map"));
    m_view->undo();
    QCOMPARE(itemIds(*m_map, 11, 11), QVector<int>{Grass});
    QVERIFY(itemIds(*m_map, 20, 20).isEmpty());
    m_view->redo();
    QCOMPARE(itemIds(*m_map, 11, 11), QVector<int>{Dirt});
}

void AiConnectionTest::rejects()
{
    propose({operation("set_ground", 10, 10, 2, 2, Dirt)});
    m_connection->rejectProposal();
    QVERIFY(m_connection->proposal().isEmpty());
    QVERIFY(!m_view->luaPreviewActive());
    QCOMPARE(itemIds(*m_map, 10, 10), QVector<int>{Grass});
    QVERIFY(text(m_connection->callTool("get_map_info", {})).contains("rejected by the user"));
    QVERIFY(!m_connection->applyProposal().isEmpty());
}

void AiConnectionTest::keepsStackOrderAndAttributes()
{
    m_connection->setProtectContent(false);
    OtbmMapItem gem = m_map->makeItem(Gem);
    gem.count = 5;
    gem.setActionId(1234);
    m_map->placeItem(10, 10, 7, gem, 1, false, false);
    QJsonObject stack = operation("add_item", 10, 10, 1, 1, Gem);
    stack.insert("count", 9);
    propose({operation("add_item", 10, 10, 1, 1, Wall), stack, operation("set_ground", 10, 10, 1, 1, Dirt)});
    QCOMPARE(m_connection->applyProposal(), QString());
    QCOMPARE(itemIds(*m_map, 10, 10), (QVector<int>{Dirt, Wall, Gem, Gem}));
    const OtbmTile *tile = m_map->tileAt(10, 10, 7);
    QCOMPARE(tile->items[2].actionId(), 1234u);
    QCOMPARE(tile->items[2].count, 5);
    QCOMPARE(tile->items[3].count, 9);

    propose({operation("remove_item", 10, 10, 1, 1, Wall)});
    m_connection->applyProposal();
    QCOMPARE(itemIds(*m_map, 10, 10), (QVector<int>{Dirt, Gem, Gem}));
    propose({operation("clear_items", 10, 10, 1, 1)});
    m_connection->applyProposal();
    QCOMPARE(itemIds(*m_map, 10, 10), QVector<int>{Dirt});
    propose({operation("clear_tile", 10, 10, 1, 1)});
    m_connection->applyProposal();
    QVERIFY(itemIds(*m_map, 10, 10).isEmpty());
}

void AiConnectionTest::limitsToSelection()
{
    m_connection->setSelectionOnly(true);
    QVERIFY(text(propose({operation("set_ground", 10, 10, 4, 4, Dirt)})).contains("Nothing is selected"));
    m_view->selectBox(QRect(10, 10, 2, 1));
    const QJsonObject result = propose({operation("set_ground", 10, 10, 4, 4, Dirt)});
    QVERIFY2(text(result).startsWith("2 tiles change. Skipped 14 tiles outside"), qPrintable(text(result)));
    QCOMPARE(m_connection->proposal().value("skippedOutside").toInt(), 14);
    m_connection->applyProposal();
    QCOMPARE(itemIds(*m_map, 12, 10), QVector<int>{Grass});
}

void AiConnectionTest::allowsEmptySelectedArea()
{
    m_connection->setSelectionOnly(true);
    m_view->selectBox(QRect(30, 30, 5, 4));
    QCOMPARE(m_connection->editArea().value("tiles").toInt(), 20);
    QVERIFY(text(m_connection->callTool("get_selection", {})).startsWith("5 x 4 tiles from x=30 y=30 z=7"));
    QVERIFY(text(propose({operation("set_ground", 30, 30, 5, 4, Dirt)})).startsWith("20 tiles change."));
    m_view->clearSelection();
    QVERIFY(m_connection->editArea().isEmpty());
}

void AiConnectionTest::protectsContent()
{
    m_map->setCreatureAt(10, 10, 7, "Rat", 60, false);
    OtbmMapItem gem = m_map->makeItem(Gem);
    gem.setActionId(7);
    m_map->placeItem(11, 10, 7, gem, 1, false, false);
    const QJsonObject result = propose({operation("clear_tile", 10, 10, 4, 1)});
    QVERIFY2(text(result).startsWith("2 tiles change. Skipped 2 protected tiles."), qPrintable(text(result)));
    m_connection->applyProposal();
    QCOMPARE(itemIds(*m_map, 11, 10), (QVector<int>{Grass, Gem}));
    QVERIFY(itemIds(*m_map, 12, 10).isEmpty());
}

void AiConnectionTest::refusesInvalidOperations()
{
    const QList<QJsonArray> invalid{{}, {operation("explode", 1, 1, 1, 1)},
        {operation("set_ground", 1, 1, 1, 1)}, {operation("set_ground", 1, 1, 1, 1, Wall)},
        {operation("add_item", 1, 1, 1, 1, Grass)}, {operation("add_item", 1, 1, 1, 1, 60000)},
        {operation("clear_tile", 250, 60, 10, 1)}, {operation("clear_tile", 1, 1, 0, 1)},
        {operation("clear_tile", -1, 1, 1, 1)}, {operation("remove_item", 10, 10, 1, 1, Wall)}, {42}};
    for (const QJsonArray &operations : invalid) {
        const QJsonObject result = propose(operations);
        QVERIFY2(failed(result), QJsonDocument(operations).toJson().constData());
        QVERIFY(m_connection->proposal().isEmpty());
    }
}

void AiConnectionTest::refusesOutdatedProposal()
{
    propose({operation("set_ground", 10, 10, 2, 1, Dirt)});
    m_view->placeItemAt(11, 10, Wall);
    QVERIFY(m_connection->applyProposal().contains("11, 10, 7"));
    QCOMPARE(itemIds(*m_map, 10, 10), QVector<int>{Grass});
    QCOMPARE(itemIds(*m_map, 11, 10), (QVector<int>{Grass, Wall}));
    QVERIFY(text(m_connection->callTool("get_map_info", {})).contains("the map changed under it"));
}

void AiConnectionTest::dropsProposalWithDocument()
{
    propose({operation("set_ground", 10, 10, 2, 1, Dirt)});
    m_connection->setProposalShown(false);
    OtbmReader other;
    other.newMap(256, 256, 860, 2, 22);
    m_view->setOtbm(&other);
    QVERIFY(m_connection->proposal().isEmpty());
    QVERIFY(!m_connection->applyProposal().isEmpty());
    QVERIFY(itemIds(other, 10, 10).isEmpty());
    m_view->setOtbm(m_map.get());
}

void AiConnectionTest::readOnlyAndAutomaticModes()
{
    m_connection->setMode("read");
    QVERIFY(text(propose({operation("set_ground", 10, 10, 1, 1, Dirt)})).contains("allows only reading"));
    m_connection->setMode("auto");
    QVERIFY(text(propose({operation("set_ground", 10, 10, 1, 1, Dirt)})).contains("Applied to the map"));
    QCOMPARE(itemIds(*m_map, 10, 10), QVector<int>{Dirt});
    m_connection->setMode("anything");
    QCOMPARE(m_connection->mode(), "auto");
    QCOMPARE(AiConnection(&m_brushes).mode(), "auto");
}

void AiConnectionTest::listsBrushes()
{
    useBrushes();
    const auto list = [&](const QJsonObject &arguments) {
        return text(m_connection->callTool("list_brushes", arguments)).section('\n', 1);
    };
    QCOMPARE(list({}),
        "ground \"dirt\": 101=100%\nground \"grass\": 100=75% 116=25%\nground \"rock\": 129=100%\n"
        "ground \"sea\": 133=100%\nground \"tiles\": 131=100%\n"
        "wall \"brick\": alone=121 NW=122 WE=119(normal,window) NS=120\ndoodad \"camp\": 103,125\n"
        "doodad \"ramp\": 103,117,118\ncarpet \"rug\": center=103\n"
        "table \"counter\": east=128 west=127\ntable \"desk\": alone=102");
    QCOMPARE(list({{"kind", "border"}, {"search", "grass"}}),
        "border \"grass\": placed on any other ground next to it: n=104 e=105 s=106 w=107 cnw=108 cne=109 "
        "csw=110 cse=111 dnw=112 dne=113 dse=114 dsw=115");
}

void AiConnectionTest::paintsGroundWithBrushChances()
{
    useBrushes();
    const QJsonObject result = propose({paint("grass", 50, 50, 50, 50)});
    QVERIFY2(text(result).startsWith("2500 tiles change."), qPrintable(text(result)));
    QCOMPARE(m_connection->applyProposal(), QString());
    int tall = 0;
    for (int y = 50; y < 100; ++y)
        for (int x = 50; x < 100; ++x) {
            const QVector<int> ids = itemIds(*m_map, x, y);
            QVERIFY(ids == QVector<int>{Grass} || ids == QVector<int>{TallGrass});
            tall += ids.first() == TallGrass;
        }
    QVERIFY2(tall > 500 && tall < 750, qPrintable(QString::number(tall)));
    QVERIFY(text(propose({paint("lava", 50, 50, 1, 1)})).contains("no ground brush \"lava\""));
}

void AiConnectionTest::addsBorders()
{
    useBrushes();
    const int undoCount = m_map->undoCount();
    propose({paint("dirt", 11, 11, 2, 2)});
    QCOMPARE(itemIds(*m_map, 11, 11), QVector<int>{Grass});
    QCOMPARE(m_connection->applyProposal(), QString());
    QCOMPARE(itemIds(*m_map, 11, 11), (QVector<int>{Dirt, NorthWestBorder}));
    QCOMPARE(itemIds(*m_map, 12, 11), (QVector<int>{Dirt, NorthEastBorder}));
    QCOMPARE(itemIds(*m_map, 12, 12), (QVector<int>{Dirt, SouthEastBorder}));
    QCOMPARE(itemIds(*m_map, 11, 12), (QVector<int>{Dirt, SouthWestBorder}));
    QCOMPARE(itemIds(*m_map, 10, 10), QVector<int>{Grass});
    QCOMPARE(m_map->undoCount(), undoCount + 1);

    QVERIFY(text(propose({operation("clear_items", 11, 11, 2, 2)})).contains("change nothing"));

    propose({operation("set_ground", 11, 11, 2, 2, Grass)});
    m_connection->applyProposal();
    QCOMPARE(itemIds(*m_map, 11, 11), QVector<int>{Grass});
    m_map->undo();
    m_map->undo();
    QCOMPARE(itemIds(*m_map, 11, 11), QVector<int>{Grass});
}

void AiConnectionTest::putsShoresBelowOtherBorders()
{
    useBrushes();
    propose({paint("grass", 40, 40, 5, 5), paint("dirt", 45, 40, 1, 5), paint("sea", 46, 40, 5, 5)});
    m_connection->applyProposal();
    QCOMPARE(itemIds(*m_map, 45, 42), (QVector<int>{Dirt, Shore, FirstBorder + 3}));

    QVERIFY(m_view->paintTile("dirt", QPoint(12, 12)) && m_view->paintTile("sea", QPoint(13, 12)));
    const QVector<int> painted = itemIds(*m_map, 12, 12);
    QCOMPARE(painted.mid(0, 2), (QVector<int>{Dirt, Shore}));
    QVERIFY(painted.size() > 2);
}

void AiConnectionTest::keepsHandmadeBorders()
{
    useBrushes();
    const QJsonArray operations{
        paint("dirt", 11, 11, 2, 2), operation("add_item", 11, 11, 1, 1, FirstBorder)};
    propose(operations);
    m_connection->applyProposal();
    QCOMPARE(itemIds(*m_map, 11, 11), (QVector<int>{Dirt, FirstBorder}));
    QCOMPARE(itemIds(*m_map, 12, 11), (QVector<int>{Dirt, NorthEastBorder}));
    m_map->undo();

    QJsonObject withoutBorders = proposal(operations);
    withoutBorders.insert("borders", false);
    m_connection->callTool("propose_changes", withoutBorders);
    m_connection->applyProposal();
    QCOMPARE(itemIds(*m_map, 12, 11), QVector<int>{Dirt});
}

void AiConnectionTest::keepsBordersInsideLimits()
{
    useBrushes();
    m_connection->setSelectionOnly(true);
    m_map->placeItem(13, 11, 7, Dirt, 0, true, true);
    m_map->placeItem(14, 11, 7, Dirt, 0, false, true);
    m_view->selectBox(QRect(10, 10, 4, 4));
    const QJsonObject result = propose({operation("set_ground", 13, 11, 1, 1, Grass)});
    QVERIFY2(
        text(result).contains(" 1 tiles next to the change need other borders"), qPrintable(text(result)));
    m_connection->applyProposal();
    QCOMPARE(itemIds(*m_map, 13, 11), QVector<int>{Grass});
    QCOMPARE(itemIds(*m_map, 14, 11), QVector<int>{Dirt});
}

void AiConnectionTest::joinsWallsAndDoors()
{
    useBrushes();
    QJsonObject walls = operation("add_wall", 10, 10, 4, 4);
    walls.insert("brush", "brick");
    walls.insert("outline", true);
    const QJsonObject result = propose({walls, operation("add_door", 12, 10, 1, 1)});
    QVERIFY2(!failed(result), qPrintable(text(result)));
    m_connection->applyProposal();
    QCOMPARE(itemIds(*m_map, 11, 10), (QVector<int>{Grass, BrickHorizontal}));
    QCOMPARE(itemIds(*m_map, 12, 10), (QVector<int>{Grass, ClosedDoor}));
    QCOMPARE(itemIds(*m_map, 13, 11), (QVector<int>{Grass, BrickVertical}));
    QCOMPARE(itemIds(*m_map, 13, 13), (QVector<int>{Grass, BrickCorner}));
    QCOMPARE(itemIds(*m_map, 10, 10), (QVector<int>{Grass, BrickPole}));
    QCOMPARE(itemIds(*m_map, 11, 11), QVector<int>{Grass});

    propose({operation("remove_item", 11, 10, 1, 1, BrickHorizontal)});
    m_connection->applyProposal();
    QCOMPARE(itemIds(*m_map, 11, 10), QVector<int>{Grass});
    QVERIFY(text(propose({operation("add_item", 20, 20, 1, 1, Gem), operation("add_door", 21, 20, 1, 1)}))
                .contains("No door at 21, 20, 7"));

    QVERIFY(text(propose({operation("add_door", 10, 11, 1, 1)})).contains("\"brick\" there takes no doors"));
    QJsonObject window = operation("add_door", 12, 13, 1, 1);
    window.insert("door", "window");
    propose({window});
    m_connection->applyProposal();
    QCOMPARE(itemIds(*m_map, 12, 13), (QVector<int>{Grass, Window}));
}

void AiConnectionTest::reportsPiecesThatDoNotFit()
{
    useBrushes();
    const auto counter = [](int width) {
        QJsonObject change = operation("add_table", 10, 12, width, 1);
        change.insert("brush", "counter");
        return change;
    };
    QVERIFY(
        text(propose({counter(3)})).contains("no piece that fits its neighbours on 1 tiles, such as 11, 12"));
    QVERIFY(!text(propose({counter(2)})).contains("Check these"));
    m_connection->applyProposal();
    QCOMPARE(itemIds(*m_map, 10, 12), (QVector<int>{Grass, CounterWest}));
    QCOMPARE(itemIds(*m_map, 11, 12), (QVector<int>{Grass, CounterEast}));
}

void AiConnectionTest::readsProposals()
{
    propose({operation("set_ground", 10, 10, 1, 1, Dirt)});
    QJsonObject area{{"x", 10}, {"y", 10}, {"z", 7}, {"width", 1}, {"height", 1}};
    QVERIFY(text(m_connection->callTool("read_area", area)).contains("y=10: 101"));
    area.insert("proposal", false);
    QVERIFY(text(m_connection->callTool("read_area", area)).contains("y=10: 100"));
}

void AiConnectionTest::leavesOutBordersOfSingleOperations()
{
    useBrushes();
    QJsonObject plain = paint("dirt", 11, 11, 2, 2);
    plain.insert("borders", false);
    propose({plain, paint("dirt", 13, 13, 1, 1)});
    m_connection->applyProposal();
    QCOMPARE(itemIds(*m_map, 11, 11), QVector<int>{Dirt});
    QVERIFY(itemIds(*m_map, 13, 13).size() > 1);
}

void AiConnectionTest::repeatsRandomChoicesWithSeed()
{
    useBrushes();
    const auto scattered = [&](int seed) {
        QJsonObject trees = operation("add_doodad", 40, 40, 30, 1);
        trees.insert("brush", "camp");
        trees.insert("chance", 50);
        QJsonObject arguments = proposal({paint("grass", 40, 40, 31, 1), trees});
        arguments.insert("seed", seed);
        m_connection->callTool("propose_changes", arguments);
        return text(m_connection->callTool(
            "read_area", {{"x", 40}, {"y", 40}, {"z", 7}, {"width", 31}, {"height", 1}}));
    };
    const QString first = scattered(7);
    QCOMPARE(scattered(7), first);
    QVERIFY(scattered(8) != first);
}

void AiConnectionTest::drawsNaturalShapes()
{
    const QRect area(5, 7, 30, 16);
    const QVector<QPoint> lake = AiShape::blob(area, 60, 3);
    QCOMPARE(AiShape::blob(area, 60, 3), lake);
    QVERIFY(AiShape::blob(area, 60, 4) != lake);
    QRect bounds;
    for (const QPoint &cell : lake) bounds |= QRect(cell, QSize(1, 1));
    QVERIFY(area.contains(bounds));
    QVERIFY(bounds.width() > 25 && bounds.height() > 12);
    QVERIFY(lake.size() < area.width() * area.height());

    const QVector<QPoint> path = AiShape::path({{2, 3}, {20, 8}, {40, 3}}, 2, 60, 5);
    QVERIFY(path.contains(QPoint(2, 3)) && path.contains(QPoint(40, 3)));

    const QVector<QPoint> field = AiShape::blob(QRect(0, 0, 60, 60), 0, 1);
    const QVector<int> chances = AiShape::groveChances(field, 20, 9);
    const double average = std::accumulate(chances.begin(), chances.end(), 0.0) / chances.size();
    QVERIFY2(average > 15 && average < 25, qPrintable(QString::number(average)));
    QVERIFY(chances.count(0) > chances.size() / 8);
}

void AiConnectionTest::leavesLedges()
{
    useBrushes();
    const auto upstairs = [](QJsonObject change) {
        change.insert("z", 6);
        change.insert("above", QJsonArray{"dirt"});
        return change;
    };
    QJsonObject rock = upstairs(paint("dirt", 38, 38, 14, 14));
    rock.insert("inset", 2);
    QVERIFY(
        !failed(propose({paint("dirt", 40, 40, 10, 10), upstairs(paint("grass", 38, 38, 14, 14)), rock})));
    m_connection->applyProposal();
    const auto ground = [&](int x, int y) { return itemIds(*m_map, x, y, 6).value(0); };
    QCOMPARE(ground(39, 45), 0);
    QVERIFY(ground(41, 45) == Grass || ground(41, 45) == TallGrass);
    QCOMPARE(ground(42, 45), Dirt);
    QCOMPARE(ground(47, 47), Dirt);
    QVERIFY(ground(48, 48) == Grass || ground(48, 48) == TallGrass);

    QJsonObject unbound = paint("dirt", 40, 40, 5, 5);
    unbound.insert("inset", 2);
    QVERIFY(failed(propose({unbound})));
}

void AiConnectionTest::buildsRamps()
{
    useBrushes();
    QJsonObject top = paint("grass", 40, 40, 10, 6);
    top.insert("z", 6);
    QJsonObject ramp = operation("add_ramp", 38, 38, 14, 14);
    ramp.insert("lanes", 2);
    const QString report
        = text(propose({paint("dirt", 38, 38, 14, 14), paint("rock", 40, 40, 10, 6), top, ramp}));
    QVERIFY2(report.contains("Ramp north from 44, 47, 7 up to 44, 45, 6, 2 wide."), qPrintable(report));
    m_connection->applyProposal();
    for (int x : {44, 45}) {
        QVERIFY(itemIds(*m_map, x, 46).contains(StairsNorth));
        QCOMPARE(itemIds(*m_map, x, 46, 6), QVector<int>{Hole});
    }
    const QString walk = text(m_connection->callTool("check_access",
        {{"x", 38}, {"y", 38}, {"width", 14}, {"height", 14}, {"start_x", 38}, {"start_y", 50},
            {"start_z", 7}, {"goal_x", 41}, {"goal_y", 41}, {"goal_z", 6}}));
    QVERIFY2(walk.startsWith("The goal is ") && walk.contains("blocked: 0"), qPrintable(walk));

    ramp.insert("direction", "west");
    QVERIFY(text(propose({ramp, paint("dirt", 60, 60, 1, 1)})).contains("has no ramp for that"));
    QVERIFY(text(propose({operation("add_ramp", 60, 60, 3, 3), paint("dirt", 60, 60, 1, 1)}))
                .contains("No place for a ramp"));
}

void AiConnectionTest::bendsLongEdges()
{
    const QRect area(1, 1, 60, 45);
    int longest = 0;
    for (quint32 seed = 1; seed <= 20; ++seed) {
        const QVector<QPoint> cells = AiShape::blob(area, 40, seed);
        const QSet<QPoint> lake(cells.begin(), cells.end());
        for (int y = 1; y <= 45; ++y)
            for (int x = 1, north = 0, south = 0; x <= 60; ++x) {
                const bool inside = lake.contains(QPoint(x, y));
                north = inside && !lake.contains(QPoint(x, y - 1)) ? north + 1 : 0;
                south = inside && !lake.contains(QPoint(x, y + 1)) ? south + 1 : 0;
                longest = std::max({longest, north, south});
            }
    }
    QVERIFY2(longest < 10, qPrintable(QString::number(longest)));
}

void AiConnectionTest::limitsChangesToGround()
{
    useBrushes();
    QJsonObject gems = operation("add_item", 10, 10, 4, 4, Gem);
    gems.insert("on", QJsonArray{"dirt"});
    QJsonObject upstairs = operation("set_ground", 10, 10, 4, 4, Grass);
    upstairs.insert("z", 6);
    upstairs.insert("above", "dirt");
    upstairs.insert("borders", false);
    propose({paint("dirt", 11, 11, 1, 1), gems, upstairs});
    m_connection->applyProposal();
    QVERIFY(itemIds(*m_map, 11, 11).contains(Gem));
    QCOMPARE(itemIds(*m_map, 12, 12), QVector<int>{Grass});
    QCOMPARE(itemIds(*m_map, 11, 11, 6), QVector<int>{Grass});
    QVERIFY(itemIds(*m_map, 12, 12, 6).isEmpty());
    QVERIFY(
        text(propose({QJsonObject{{"type", "set_ground"}, {"brush", "dirt"}, {"z", 7}, {"shape", "path"}}}))
            .contains("a path needs from 2"));
}

void AiConnectionTest::clearsBouldersFromStairs()
{
    useBrushes();
    const auto upstairs = [](QJsonObject change) {
        change.insert("z", 6);
        return change;
    };
    const QJsonArray terrain{upstairs(paint("grass", 10, 10, 3, 1)), upstairs(paint("dirt", 10, 11, 3, 2))};
    propose(terrain);
    QVERIFY(text(
        m_connection->callTool("read_area", {{"x", 11}, {"y", 11}, {"z", 6}, {"width", 1}, {"height", 1}}))
                .contains(QString::number(FirstBorder)));
    QJsonArray withStairs = terrain;
    withStairs.append(upstairs(operation("set_ground", 11, 12, 1, 1, Hole)));
    withStairs.append(operation("add_item", 11, 12, 1, 1, StairsNorth));
    const QString result = text(propose(withStairs));
    QVERIFY2(!result.contains("blocked"), qPrintable(result));
    m_connection->applyProposal();
    QCOMPARE(itemIds(*m_map, 11, 11, 6), QVector<int>{Dirt});
    QVERIFY(itemIds(*m_map, 10, 11, 6).contains(FirstBorder));
}

void AiConnectionTest::keepsPathsClear()
{
    useBrushes();
    QJsonObject path = paint("dirt", 10, 11, 4, 1);
    path.insert("keep_clear", true);
    QJsonObject gems = operation("add_item", 10, 10, 4, 4, Gem);
    gems.insert("chance", 99);
    QJsonObject arguments = proposal({path, gems});
    arguments.insert("seed", 3);
    m_connection->callTool("propose_changes", arguments);
    m_connection->applyProposal();
    int gemsBesidePath = 0;
    for (int x = 10; x < 14; ++x) {
        const QVector<int> ids = itemIds(*m_map, x, 11);
        QVERIFY(ids.contains(Dirt) && !ids.contains(Gem) && !ids.contains(FirstBorder));
        gemsBesidePath += itemIds(*m_map, x, 12).contains(Gem);
    }
    QVERIFY(gemsBesidePath > 0);
}

void AiConnectionTest::keepsLandingsClear()
{
    useBrushes();
    QJsonObject upstairs = paint("dirt", 40, 40, 6, 6);
    upstairs.insert("z", 6);
    QJsonObject trees = operation("add_doodad", 40, 40, 6, 6);
    trees.insert("brush", "camp");
    trees.insert("variant", 0);
    trees.insert("chance", 99);
    QJsonObject treesAbove = trees;
    treesAbove.insert("z", 6);
    const QJsonObject hole{
        {"type", "add_items"}, {"z", 6}, {"items", QJsonArray{QJsonValue(QJsonArray{Hole, 42, 43})}}};
    QJsonObject arguments = proposal({paint("dirt", 40, 40, 6, 6),
        operation("add_item", 42, 43, 1, 1, StairsNorth), upstairs, hole, trees, treesAbove});
    arguments.insert("seed", 4);
    const QJsonObject result = m_connection->callTool("propose_changes", arguments);
    QVERIFY2(!failed(result), qPrintable(text(result)));
    m_connection->applyProposal();
    QCOMPARE(itemIds(*m_map, 42, 43, 6), QVector<int>{Hole});
    QCOMPARE(itemIds(*m_map, 42, 42, 6), QVector<int>{Dirt});
    QCOMPARE(itemIds(*m_map, 42, 44), QVector<int>{Dirt});
    int occupied = 0;
    for (int y = 40; y < 46; ++y)
        for (int x = 40; x < 46; ++x) occupied += itemIds(*m_map, x, y, 6).size() > 1;
    QVERIFY2(occupied > 30, qPrintable(QString::number(occupied)));
}

void AiConnectionTest::edgesRockBesideFloors()
{
    useBrushes();
    for (const bool borders : {true, false}) {
        QJsonObject floor = paint("tiles", 53, 53, 4, 4);
        floor.insert("borders", borders);
        propose({paint("rock", 50, 50, 10, 10), floor});
        m_connection->applyProposal();
        QCOMPARE(itemIds(*m_map, 53, 52), (QVector<int>{Rock, RockEdge}));
        QCOMPARE(itemIds(*m_map, 52, 55), (QVector<int>{Rock, RockEdge}));
        QCOMPARE(itemIds(*m_map, 51, 51), QVector<int>{Rock});
        QCOMPARE(itemIds(*m_map, 53, 53), QVector<int>{Tiles});
        m_view->undo();
    }
}

void AiConnectionTest::refreshesTilesBeforeListeners()
{
    useBrushes();
    m_view->setSize(QSizeF(1200, 1200));
    m_view->centerOnPosition(60, 60, 7);
    const auto lights = [this] { return m_view->mapOverlayData(false, false, false, true).size(); };
    propose({paint("dirt", 50, 50, 20, 20), operation("add_item", 50, 50, 20, 20, Torch)});
    m_connection->applyProposal();
    QCOMPARE(lights(), 400);

    QVector<int> seen;
    QObject listener;
    connect(m_map.get(), &OtbmReader::mapChanged, &listener, [&] { seen.append(lights()); });
    m_view->undo();
    m_view->redo();
    propose({operation("clear_tile", 50, 50, 10, 20)});
    m_connection->applyProposal();
    m_view->cleanupMap(false, true, false, false, false);
    QCOMPARE(seen, (QVector<int>{0, 400, 200, 200}));
}

void AiConnectionTest::countsFromOrigin()
{
    QJsonObject arguments = proposal({operation("set_ground", 0, 0, 2, 1, Dirt),
        QJsonObject{{"type", "add_items"}, {"z", 7},
            {"items", QJsonArray{QJsonArray{Wall, 0, 0}, QJsonArray{Gem, 1, 0}}}}});
    arguments.insert("origin_x", 40);
    arguments.insert("origin_y", 50);
    m_connection->callTool("propose_changes", arguments);
    m_connection->applyProposal();
    QCOMPARE(itemIds(*m_map, 40, 50), (QVector<int>{Dirt, Wall}));
    QCOMPARE(itemIds(*m_map, 41, 50), (QVector<int>{Dirt, Gem}));

    arguments.insert("operations",
        QJsonArray{operation("set_ground", -2, -1, 1, 1, Dirt),
            QJsonObject{{"type", "add_items"}, {"z", 7},
                {"items", QJsonArray{QJsonValue(QJsonArray{Gem, -2, -1})}}}});
    m_connection->callTool("propose_changes", arguments);
    m_connection->applyProposal();
    QCOMPARE(itemIds(*m_map, 38, 49), (QVector<int>{Dirt, Gem}));

    arguments.insert("origin_x", 1);
    const QString error = text(m_connection->callTool("propose_changes", arguments));
    QVERIFY2(error.contains("-1, 49 is outside the map"), qPrintable(error));
}

void AiConnectionTest::findsDetoursAndGoals()
{
    useBrushes();
    const auto onFloor = [](QJsonObject change, int z) {
        change.insert("z", z);
        return change;
    };
    QJsonObject wall = operation("add_wall", 34, 30, 1, 8);
    wall.insert("brush", "brick");
    propose({operation("set_ground", 30, 30, 9, 8, Dirt), wall,
        operation("add_item", 32, 34, 1, 1, StairsNorth), operation("add_item", 36, 34, 1, 1, StairsNorth),
        onFloor(operation("set_ground", 30, 30, 9, 8, Dirt), 6),
        onFloor(operation("set_ground", 32, 34, 1, 1, Hole), 6),
        onFloor(operation("set_ground", 36, 34, 1, 1, Hole), 6)});
    QJsonObject arguments{{"x", 30}, {"y", 30}, {"width", 9}, {"height", 8}, {"start_x", 30}, {"start_y", 30},
        {"start_z", 7}, {"goal_x", 38}, {"goal_y", 37}, {"goal_z", 7}};
    const QString report = text(m_connection->callTool("check_access", arguments));
    QVERIFY2(report.startsWith("The goal is "), qPrintable(report));
    QVERIFY2(
        report.contains("only over another floor") && report.contains("- z=7 x=35..38 y=30..37: 32 tiles"),
        qPrintable(report));
    arguments.insert("width", 5);
    QVERIFY(text(m_connection->callTool("check_access", arguments)).startsWith("There is NO way"));
}

void AiConnectionTest::drawsPlans()
{
    useBrushes();
    const QJsonObject floor{{"type", "set_ground"}, {"item_id", Dirt}};
    QJsonObject plan{{"type", "plan"}, {"x", 40}, {"y", 40}, {"z", 6},
        {"rows", QJsonArray{"###", "#,.", "###"}},
        {"legend",
            QJsonObject{{"#", QJsonArray{floor, QJsonObject{{"type", "add_wall"}, {"brush", "brick"}}}},
                {",", floor}}}};
    const QJsonObject result = propose({plan});
    QVERIFY2(text(result).startsWith("8 tiles change."), qPrintable(text(result)));
    m_connection->applyProposal();
    QCOMPARE(itemIds(*m_map, 41, 40, 6), (QVector<int>{Dirt, BrickHorizontal}));
    QCOMPARE(itemIds(*m_map, 41, 41, 6), QVector<int>{Dirt});
    QVERIFY(itemIds(*m_map, 42, 41, 6).isEmpty());

    plan.insert("rows", QJsonArray{"?"});
    QVERIFY(text(propose({plan})).contains("not in the legend"));
}

void AiConnectionTest::reportsOneWayStairs()
{
    QJsonObject upstairs = operation("set_ground", 11, 9, 1, 1, Dirt);
    upstairs.insert("z", 6);
    const QString problems = text(propose({operation("add_item", 11, 10, 1, 1, StairsNorth)}));
    QVERIFY2(problems.contains("11, 9, 6, which is empty") && problems.contains("no way back down"),
        qPrintable(problems));
    QJsonObject hole = operation("set_ground", 11, 10, 1, 1, Hole);
    hole.insert("z", 6);
    const QString linked = text(propose({operation("add_item", 11, 10, 1, 1, StairsNorth), upstairs, hole}));
    QVERIFY2(!linked.contains("Check these"), qPrintable(linked));
}

void AiConnectionTest::draftsStayHidden()
{
    const auto send = [&](const QJsonArray &operations, bool draft, bool extend) {
        QJsonObject arguments = proposal(operations);
        arguments.insert("draft", draft);
        arguments.insert("extend", extend);
        return text(m_connection->callTool("propose_changes", arguments));
    };
    QVERIFY(send({}, false, true).contains("no draft"));
    QVERIFY(send({operation("set_ground", 10, 10, 1, 1, Dirt)}, true, false).contains("only you see"));
    QVERIFY(m_connection->proposal().isEmpty());
    QVERIFY(!m_view->luaPreviewActive());
    QVERIFY(text(
        m_connection->callTool("view_map", {{"x", 10}, {"y", 10}, {"z", 7}, {"width", 2}, {"height", 2}}))
                .contains("with your draft"));
    send({operation("set_ground", 12, 10, 1, 1, Dirt)}, true, true);
    m_view->placeItemAt(12, 10, Wall);
    const QString shown = send({operation("add_item", 10, 10, 1, 1, Gem)}, false, true);
    QVERIFY2(shown.contains("The user edited 1 tiles"), qPrintable(shown));
    QCOMPARE(m_connection->proposal().value("tiles").toInt(), 1);
    QVERIFY(!m_view->aiDraftActive());
    QCOMPARE(m_connection->applyProposal(), QString());
    QCOMPARE(itemIds(*m_map, 10, 10), (QVector<int>{Dirt, Gem}));
    QCOMPARE(itemIds(*m_map, 12, 10), (QVector<int>{Grass, Wall}));
}

void AiConnectionTest::changesEveryFloorOfTheSelection()
{
    m_connection->setSelectionOnly(true);
    m_view->selectBox(QRect(30, 30, 2, 2));
    QJsonObject upstairs = operation("set_ground", 30, 30, 3, 1, Dirt);
    upstairs.insert("z", 5);
    QVERIFY(text(propose({upstairs})).startsWith("2 tiles change. Skipped 1 tiles outside"));
    m_connection->setAllFloors(false);
    QVERIFY(failed(propose({upstairs})));
    QVERIFY(!AiConnection(&m_brushes).allFloors());
}

void AiConnectionTest::checksAccess()
{
    useBrushes();
    const auto onFloor = [](QJsonObject change, int z) {
        change.insert("z", z);
        return change;
    };
    QJsonObject wall = onFloor(operation("add_wall", 34, 30, 1, 8), 6);
    wall.insert("brush", "brick");
    propose({operation("set_ground", 30, 30, 8, 8, Dirt), operation("add_item", 31, 33, 1, 1, StairsNorth),
        onFloor(operation("set_ground", 30, 30, 8, 8, Dirt), 6),
        onFloor(operation("set_ground", 31, 33, 1, 1, Hole), 6), wall});
    QJsonObject arguments{
        {"x", 30}, {"y", 30}, {"width", 8}, {"height", 8}, {"start_x", 36}, {"start_y", 36}, {"start_z", 7}};
    const QString report = text(m_connection->callTool("check_access", arguments));
    QVERIFY2(report.contains("z=6: 32 tiles, z=7: 64 tiles"), qPrintable(report));
    QVERIFY2(
        report.contains("31,33,7 to 31,32,6") && report.contains("31,33,6 to 31,34,7"), qPrintable(report));
    QVERIFY2(report.contains("- z=6 x=35..37 y=30..37: 24 tiles"), qPrintable(report));
    QVERIFY2(
        report.contains("- z=7 x=32..37 y=30..35, 6 x 6") || report.contains(", 6 x 6"), qPrintable(report));
    arguments.insert("start_x", 200);
    QVERIFY(failed(m_connection->callTool("check_access", arguments)));
}

void AiConnectionTest::findsStraightBorders()
{
    useBrushes();
    const QJsonObject arguments{{"x", 40}, {"y", 40}, {"width", 40}, {"height", 40}, {"start_x", 41},
        {"start_y", 41}, {"start_z", 7}};
    const auto report = [&] { return text(m_connection->callTool("check_access", arguments)); };

    propose({paint("grass", 40, 40, 40, 40), paint("dirt", 50, 50, 12, 6)});
    const QString ruler = report();
    QVERIFY2(ruler.contains("straight borders") && ruler.contains("- z=7 x=50..61 y=49..49: 12 tiles")
            && ruler.contains("- z=7 x=50..61 y=55..55: 12 tiles") && !ruler.contains(": 6 tiles"),
        qPrintable(ruler));

    QJsonObject wall = operation("add_wall", 50, 49, 12, 1);
    wall.insert("brush", "brick");
    propose({paint("grass", 40, 40, 40, 40), paint("dirt", 50, 50, 12, 6), wall});
    QVERIFY(!report().contains("y=49..49"));
    QVERIFY(report().contains("y=55..55"));
}

void AiConnectionTest::findsUnfinishedEdges()
{
    useBrushes();
    const auto report = [&](const QJsonArray &operations) {
        propose(operations);
        return text(m_connection->callTool("check_access",
            {{"x", 40}, {"y", 40}, {"width", 20}, {"height", 20}, {"start_x", 50}, {"start_y", 50},
                {"start_z", 7}}));
    };

    const QString cut = report({paint("grass", 40, 43, 20, 17)});
    for (const char *edge : {"x=40..59 y=43..43: 20 tiles", "x=40..59 y=59..59: 20 tiles",
             "x=40..40 y=43..59: 17 tiles", "x=59..59 y=43..59: 17 tiles"})
        QVERIFY2(cut.contains(QStringLiteral("ends at nothing")) && cut.contains(QLatin1String(edge))
                && !cut.contains("straight borders"),
            qPrintable(cut));
    const QString onward = report({paint("grass", 39, 39, 22, 22)});
    QVERIFY2(!onward.contains("ends at nothing"), qPrintable(onward));
    const QString rocky = report({paint("rock", 40, 40, 20, 20), paint("grass", 42, 42, 16, 16)});
    QVERIFY2(!rocky.contains("ends at nothing"), qPrintable(rocky));

    QJsonObject ledge = paint("rock", 45, 45, 6, 4), spike = paint("rock", 51, 46, 1, 1);
    for (QJsonObject *part : {&ledge, &spike}) part->insert("z", 6);
    const QString smooth = report({paint("grass", 39, 39, 22, 22), ledge});
    QVERIFY2(!smooth.contains("stick out"), qPrintable(smooth));
    const QString spiky = report({paint("grass", 39, 39, 22, 22), ledge, spike});
    QVERIFY2(spiky.endsWith("stick out of an edge and look like a mistake: 51,46,6"), qPrintable(spiky));

    const QJsonObject land = paint("grass", 39, 39, 22, 22);
    const QString thin = report({land, paint("dirt", 45, 44, 1, 4), paint("dirt", 46, 48, 1, 3)});
    QVERIFY2(thin.contains("one tile wide") && thin.contains("- z=7 x=45..46 y=44..50: 7 tiles"),
        qPrintable(thin));
    const QString wide = report({land, paint("dirt", 45, 44, 2, 8), paint("dirt", 50, 50, 3, 1)});
    QVERIFY2(!wide.contains("one tile wide"), qPrintable(wide));
}

void AiConnectionTest::drawsLightAndFloorsBelow()
{
    const auto brightness = [&](bool light, bool floorsBelow, int column) {
        const QJsonObject result = m_connection->callTool("view_map",
            {{"x", 10}, {"y", 10}, {"z", 6}, {"width", 4}, {"height", 4}, {"light", light},
                {"floors_below", floorsBelow}});
        const QImage picture = QImage::fromData(QByteArray::fromBase64(
            result.value("content").toArray().last().toObject().value("data").toString().toLatin1()));
        return picture.pixelColor(picture.width() - 4 * 32 + column * 32 + 16, picture.height() - 48).green();
    };
    QTRY_VERIFY(!m_view->atlasBuilding());
    QCOMPARE(brightness(false, false, 2), 0);
    QCOMPARE(brightness(false, true, 2), 160);
    const int dark = brightness(true, true, 2);
    QVERIFY2(dark > 0 && dark < 80, qPrintable(QString::number(dark)));
    m_view->placeItemAt(11, 11, Torch);
    QTRY_VERIFY(!m_view->atlasBuilding());
    QVERIFY(brightness(true, true, 2) > dark);
}

void AiConnectionTest::showsItems()
{
    useBrushes();
    const auto shown = [&](const QJsonObject &arguments) {
        const QJsonObject result = m_connection->callTool("view_items", arguments);
        return qMakePair(text(result), result.value("content").toArray().size());
    };
    QCOMPARE(shown({{"item_ids", QJsonArray{Grass, BrickPole}}}).second, 2);
    const auto doodad = shown({{"brush", "camp"}});
    QVERIFY2(doodad.first.contains("2 variants") && doodad.second == 2, qPrintable(doodad.first));
    QVERIFY(shown({{"brush", "nothing"}}).first.contains("no doodad brush"));
    QVERIFY(
        text(m_connection->callTool("list_brushes", {{"kind", "stairs"}})).contains("up to the north: 118"));

    QJsonObject camp = operation("add_doodad", 11, 11, 1, 1);
    camp.insert("brush", "camp");
    camp.insert("variant", 1);
    propose({camp});
    m_connection->applyProposal();
    QCOMPARE(itemIds(*m_map, 11, 11), (QVector<int>{Grass, Torch}));
    QCOMPARE(itemIds(*m_map, 12, 11), (QVector<int>{Grass, Gem}));
}

void AiConnectionTest::bridgeProgram()
{
    QProcess bridge;
    bridge.start(DME_MCP_PROGRAM, QStringList{});
    QVERIFY(bridge.waitForStarted());
    const auto ask = [&](const QByteArray &line) {
        bridge.write(line);
        if (!QTest::qWaitFor([&] { return bridge.canReadLine(); }, 10000)) return QJsonObject{};
        return parsed(bridge.readLine()).value("result").toObject();
    };
    const QJsonObject introduction{{"protocolVersion", "2025-11-25"},
        {"clientInfo", QJsonObject{{"name", "claude-code"}, {"version", "2"}}}};
    QCOMPARE(ask(request("initialize", introduction)).value("protocolVersion").toString(), "2025-11-25");
    const QByteArray infoRequest = request("tools/call", {{"name", "get_map_info"}});
    QVERIFY(text(ask(infoRequest)).contains("DME is not answering"));

    m_connection->setEnabled(true);
    QCOMPARE(m_connection->error(), QString());
    QVERIFY(!m_connection->connected());
    QVERIFY(text(ask(infoRequest)).contains("256 x 256 tiles"));
    QCOMPARE(m_connection->clientName(), "Claude Code");

    AiConnection second(&m_brushes);
    MapView secondView;
    second.setMapView(&secondView);
    QVERIFY(second.error().contains("Another DME window"));

    m_connection->setEnabled(false);
    QVERIFY(!m_connection->connected());
    QVERIFY(text(ask(infoRequest)).contains("DME is not answering"));
    m_connection->setEnabled(true);
    QVERIFY(text(ask(infoRequest)).contains("256 x 256 tiles"));
    QVERIFY(m_connection->connected());

    bridge.closeWriteChannel();
    QVERIFY(bridge.waitForFinished(5000));
    QCOMPARE(bridge.exitCode(), 0);
    QTRY_VERIFY(!m_connection->connected());
}

QTEST_MAIN(AiConnectionTest)
#include "ai_connection_test.moc"
