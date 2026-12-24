#include "mcpprotocol.h"

#include <QCryptographicHash>
#include <QDir>
#include <QJsonDocument>
#include <QStringList>
#include <algorithm>

namespace {
constexpr int ParseError = -32700;
constexpr int InvalidRequest = -32600;
constexpr int MethodNotFound = -32601;
constexpr int InvalidParams = -32602;
constexpr int UnsupportedProtocolVersion = -32022;
constexpr int ToolListLifetimeMs = 3600000;

const QString StatelessVersion = QStringLiteral("2026-07-28");
const QString VersionKey = QStringLiteral("io.modelcontextprotocol/protocolVersion");
const QString ClientInfoKey = QStringLiteral("io.modelcontextprotocol/clientInfo");
const QString ServerInfoKey = QStringLiteral("io.modelcontextprotocol/serverInfo");

const QStringList &handshakeVersions()
{
    static const QStringList versions{QStringLiteral("2025-11-25"), QStringLiteral("2025-06-18"),
        QStringLiteral("2025-03-26"), QStringLiteral("2024-11-05")};
    return versions;
}

QString instructions()
{
    return QStringLiteral(
        "Tools for the map that is open in Dewral Map Editor (DME), an editor for Tibia-style OTBM maps. "
        "Coordinates are x to the east, y to the south and floor z from 0 to 15, where 7 is ground level, "
        "6 to 0 are the storeys above and 8 or more is underground. A tile is a stack of items: ground first, "
        "then borders, walls and objects. Items are server IDs; never guess them. list_brushes names brushes "
        "that join by themselves, view_items shows what items look like.\n"
        "Work in this order: get_map_info and get_selection; read_area or view_map to match the style around "
        "it; list_brushes and view_items to choose materials; propose_changes with draft true; view_map and "
        "check_access; corrections with extend true; at last extend true with draft false, which shows the "
        "result to the user, who applies or rejects it in DME. Saving the map is left to the user.\n"
        "What makes a map good: an irregular outline and rooms of different size and purpose; a plan "
        "operation per floor for buildings, drawn as text; walls and roofs that sit above each other from "
        "floor to floor; objects in groups that tell what a place is for, along walls and in corners, with "
        "the paths between them free; no large bare squares; light sources where people live and underground; "
        "nothing repeated in an obvious rhythm. No two buildings share a footprint: use L, U and T shapes, "
        "shared walls, a passage underneath, one long and one tiny house. The more important a room, the "
        "fuller it is, and each room shows who uses it. Hide a few discoveries away from the main way. A "
        "building with storeys needs ground on every upper floor inside its walls, a roof above the top one, "
        "and stairs that check_access confirms. To build an area anew, start with clear_tile on all its "
        "floors; otherwise new objects are added to the old ones.\n"
        "Terrain: never use rectangles for nature. Lay a base ground from two or three overlapping blobs with "
        "roughness 20, add patches of related grounds as smaller blobs, then paths and rivers with shape path "
        "and on, and lakes as blobs. Grounds without a border between them, see list_brushes with kind "
        "border, meet in a hard edge, so keep them inside walls. Then scatter trees of several kinds, bushes, "
        "stones and flowers with chance, groves and on, dense at the edges of the map and thin near paths. A "
        "mountain is one mass of a mountain ground brush, smaller on each floor above and kept over the rock "
        "below with above and inset 2 or more; the rest of each floor is walkable ledges of grass, earth or "
        "stone, set with above and no inset. Connect the ledges with add_ramp, after all rock and ground is "
        "laid. Cut caves and tunnels into rock as blobs and paths. Its borders put boulders on the tiles next "
        "to it, so give paths, tunnels and entrances keep_clear. A map that stands alone ends on every side in "
        "rock, or in a coast with bays and eight or more tiles of water; a forest cut off in a straight line "
        "looks unfinished. A road leads to a landing, a gate or a cave, not out of the map. Paths and beaches "
        "are two tiles wide or more, because borders cover most of a single tile. Beaches and bare rock need "
        "as much care as a town: mixed grounds and finds in groups. check_access lists borders that run "
        "straight for too long, land that is cut off and strips that are too narrow.\n"
        "Look at every floor before showing it, and at the main places in cuts of 15 x 11 tiles, which is what "
        "a player sees. Name what looks wrong, such as single tiles that stick out of a rock or a roof, and "
        "correct it at least twice.");
}

QJsonObject integerProperty(const QString &description, int minimum, int maximum)
{
    return {{QStringLiteral("type"), QStringLiteral("integer")}, {QStringLiteral("description"), description},
        {QStringLiteral("minimum"), minimum}, {QStringLiteral("maximum"), maximum}};
}

QJsonObject textProperty(const QString &description, const QJsonArray &choices = {})
{
    QJsonObject property{
        {QStringLiteral("type"), QStringLiteral("string")}, {QStringLiteral("description"), description}};
    if (!choices.isEmpty()) property.insert(QStringLiteral("enum"), choices);
    return property;
}

QJsonObject objectSchema(const QJsonObject &properties, const QJsonArray &required = {})
{
    QJsonObject schema{{QStringLiteral("type"), QStringLiteral("object")},
        {QStringLiteral("properties"), properties}, {QStringLiteral("additionalProperties"), false}};
    if (!required.isEmpty()) schema.insert(QStringLiteral("required"), required);
    return schema;
}

QJsonObject areaProperties(int maximumSide)
{
    return {{QStringLiteral("x"), integerProperty(QStringLiteral("West edge."), 0, 65535)},
        {QStringLiteral("y"), integerProperty(QStringLiteral("North edge."), 0, 65535)},
        {QStringLiteral("z"), integerProperty(QStringLiteral("Floor."), 0, 15)},
        {QStringLiteral("width"), integerProperty(QStringLiteral("Tiles east from x."), 1, maximumSide)},
        {QStringLiteral("height"), integerProperty(QStringLiteral("Tiles south from y."), 1, maximumSide)}};
}

QJsonObject tool(const QString &name, const QString &title, const QString &description,
    const QJsonObject &schema, bool readOnly = true)
{
    return {{QStringLiteral("name"), name}, {QStringLiteral("title"), title},
        {QStringLiteral("description"), description}, {QStringLiteral("inputSchema"), schema},
        {QStringLiteral("annotations"),
            QJsonObject{{QStringLiteral("readOnlyHint"), readOnly},
                {QStringLiteral("destructiveHint"), false}, {QStringLiteral("openWorldHint"), false}}}};
}

QJsonObject operationSchema()
{
    QJsonObject properties = areaProperties(256);
    properties.insert(QStringLiteral("type"),
        textProperty(
            QStringLiteral(
                "plan draws a floor from rows and legend. set_ground replaces the ground item and keeps "
                "everything on it. add_wall, add_carpet and add_table place a brush whose pieces join their "
                "neighbours. add_door turns the wall on a tile into a door or window. add_doodad places a "
                "doodad brush, which can cover several tiles. add_items places single items from a list, for "
                "furniture; a ground in the list, such as a hole, replaces the ground. add_item adds one item "
                "to every tile. add_ramp (brush ramp by default) finds a place in the rectangle where ground "
                "on z meets rock with ground on top, builds a ramp up to z-1 there and reports where it is. "
                "remove_item removes every copy of item_id. clear_items removes everything except ground. "
                "clear_tile also removes the ground."),
            {QStringLiteral("plan"), QStringLiteral("set_ground"), QStringLiteral("add_items"),
                QStringLiteral("add_wall"), QStringLiteral("add_door"), QStringLiteral("add_carpet"),
                QStringLiteral("add_table"), QStringLiteral("add_doodad"), QStringLiteral("add_ramp"),
                QStringLiteral("add_item"), QStringLiteral("remove_item"), QStringLiteral("clear_items"),
                QStringLiteral("clear_tile")}));
    properties.insert(QStringLiteral("rows"),
        QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
            {QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
            {QStringLiteral("description"),
                QStringLiteral("For plan: the floor drawn as text, one character per tile, starting at x, y. "
                               "A dot or space leaves the tile alone.")}});
    properties.insert(QStringLiteral("legend"),
        QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
            {QStringLiteral("description"),
                QStringLiteral(
                    "For plan: what each character does, as one operation or a list of them without "
                    "x, y, z, width and height. Example: {\"#\":[{\"type\":\"set_ground\",\"brush\":"
                    "\"wooden floor\"},{\"type\":\"add_wall\",\"brush\":\"brick wall\"}]}.")}});
    properties.insert(QStringLiteral("borders"),
        QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
            {QStringLiteral("description"),
                QStringLiteral(
                    "For set_ground and plan: false leaves out borders for this ground, as for floors "
                    "inside buildings and storeys above ground. Default true.")}});
    properties.insert(QStringLiteral("shape"),
        textProperty(
            QStringLiteral(
                "rectangle is the default. blob is an irregular natural patch inside the rectangle, for "
                "lakes, groves, caves, hills and patches of ground. path winds through points with "
                "width tiles, for paths, rivers and tunnels."),
            {QStringLiteral("rectangle"), QStringLiteral("blob"), QStringLiteral("path")}));
    properties.insert(QStringLiteral("points"),
        QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
            {QStringLiteral("items"),
                QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                    {QStringLiteral("items"),
                        QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")}}}}},
            {QStringLiteral("description"),
                QStringLiteral("For shape path: [x, y] pairs from start to end.")}});
    properties.insert(QStringLiteral("roughness"),
        integerProperty(QStringLiteral("How irregular a blob or path is. Default 40."), 0, 100));
    properties.insert(QStringLiteral("groves"),
        QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
            {QStringLiteral("description"),
                QStringLiteral(
                    "With chance: gather the objects in groves with clearings between them. Operations "
                    "of one call share the groves, so undergrowth grows where the trees are.")}});
    properties.insert(QStringLiteral("on"),
        QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
            {QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
            {QStringLiteral("description"),
                QStringLiteral(
                    "Only change tiles whose ground belongs to one of these ground brushes, such as "
                    "trees only on grass.")}});
    properties.insert(QStringLiteral("above"),
        QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
            {QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}},
            {QStringLiteral("description"),
                QStringLiteral(
                    "Only change tiles where the ground one floor below belongs to one of these ground "
                    "brushes, so that each floor of a mountain rests on the one below.")}});
    properties.insert(QStringLiteral("direction"),
        textProperty(QStringLiteral("For add_ramp: where it leads up to. Any direction by default."),
            {QStringLiteral("north"), QStringLiteral("east"), QStringLiteral("south"),
                QStringLiteral("west")}));
    properties.insert(QStringLiteral("lanes"),
        integerProperty(QStringLiteral("For add_ramp: width of the ramp in tiles. Default 1."), 1, 4));
    properties.insert(QStringLiteral("inset"),
        integerProperty(
            QStringLiteral("With on or above: keep this many tiles away from the edge of that ground. "
                           "Rock laid above rock with inset 2 leaves a ledge to walk on. Default 0."),
            0, 10));
    properties.insert(QStringLiteral("items"),
        QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
            {QStringLiteral("items"),
                QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                    {QStringLiteral("items"),
                        QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")}}}}},
            {QStringLiteral("description"),
                QStringLiteral("For add_items with z: entries [item_id, x, y], placed in order.")}});
    properties.insert(QStringLiteral("keep_clear"),
        QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
            {QStringLiteral("description"),
                QStringLiteral(
                    "Keep these tiles open for walking: later scattering avoids them and boulders of "
                    "rock borders are taken away. For paths, tunnels and entrances.")}});
    properties.insert(QStringLiteral("outline"),
        QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
            {QStringLiteral("description"),
                QStringLiteral("Only the edge of the rectangle, as for walls.")}});
    properties.insert(QStringLiteral("chance"),
        integerProperty(
            QStringLiteral("Share of the tiles in percent that get the change, at random. Doodads "
                           "then keep off occupied tiles."),
            1, 100));
    properties.insert(QStringLiteral("variant"),
        integerProperty(
            QStringLiteral("For add_doodad: the variant from view_items. Random by default."), 0, 9999));
    properties.insert(QStringLiteral("door"),
        textProperty(QStringLiteral("For add_door. Default normal."),
            {QStringLiteral("normal"), QStringLiteral("locked"), QStringLiteral("quest"),
                QStringLiteral("magic"), QStringLiteral("window"), QStringLiteral("hatch_window"),
                QStringLiteral("archway")}));
    properties.insert(QStringLiteral("open"),
        QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
            {QStringLiteral("description"), QStringLiteral("For add_door: an open door.")}});
    properties.insert(QStringLiteral("item_id"),
        integerProperty(QStringLiteral("Server ID for set_ground, add_item and remove_item."), 1, 65535));
    properties.insert(QStringLiteral("brush"),
        textProperty(QStringLiteral(
            "Brush name for add_wall, add_carpet, add_table and add_doodad. For set_ground, instead of "
            "item_id, a ground brush: each tile gets a random item with the chances of the brush.")));
    properties.insert(QStringLiteral("item_ids"),
        QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
            {QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")}}},
            {QStringLiteral("description"),
                QStringLiteral(
                    "Instead of item_id for set_ground and add_item: each tile gets a random one of "
                    "these server IDs, all equally often. Prefer brush for natural ground.")}});
    properties.insert(QStringLiteral("count"),
        integerProperty(
            QStringLiteral("Stack size or fluid type for add_item. Ignored for items without one."), 1, 255));
    return objectSchema(
        properties, {QStringLiteral("type"), QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("z")});
}

bool isKnownTool(const QString &name)
{
    const QJsonArray tools = Mcp::toolDefinitions();
    return std::any_of(tools.begin(), tools.end(),
        [&](const QJsonValue &tool) { return tool[QStringLiteral("name")].toString() == name; });
}

QJsonObject errorObject(int code, const QString &message, const QJsonObject &data = {})
{
    QJsonObject error{{QStringLiteral("code"), code}, {QStringLiteral("message"), message}};
    if (!data.isEmpty()) error.insert(QStringLiteral("data"), data);
    return error;
}

QByteArray reply(const QJsonValue &id, const QString &key, const QJsonObject &body)
{
    const QJsonObject message{
        {QStringLiteral("jsonrpc"), QStringLiteral("2.0")}, {QStringLiteral("id"), id}, {key, body}};
    return QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n';
}

QByteArray errorReply(const QJsonValue &id, const QJsonObject &error)
{
    return reply(id, QStringLiteral("error"), error);
}
}

QJsonArray Mcp::toolDefinitions()
{
    static const QJsonArray tools{
        tool(QStringLiteral("get_map_info"), QStringLiteral("Map info"),
            QStringLiteral(
                "Name, size and client version of the open map, the part the user is looking at, what "
                "you may change, and what happened to your last proposal."),
            objectSchema({})),
        tool(QStringLiteral("get_selection"), QStringLiteral("Selection"),
            QStringLiteral(
                "The area the user selected on the map. Unless get_map_info says otherwise, changes "
                "are possible only there."),
            objectSchema({})),
        tool(QStringLiteral("read_area"), QStringLiteral("Read area"),
            QStringLiteral(
                "The item stack of every tile in a rectangle of at most 2500 tiles, with item names. "
                "Shows your draft or waiting proposal unless proposal is false."),
            [] {
                QJsonObject properties = areaProperties(100);
                properties.insert(QStringLiteral("proposal"),
                    QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
                        {QStringLiteral("description"),
                            QStringLiteral("False reads the map without the draft or proposal.")}});
                return objectSchema(properties,
                    {QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("z"), QStringLiteral("width"),
                        QStringLiteral("height")});
            }()),
        tool(QStringLiteral("list_brushes"), QStringLiteral("List brushes"),
            QStringLiteral(
                "Ground, wall, doodad, carpet and table brushes of the loaded client with their item IDs. "
                "Search by words such as cave, grass or stone wall. Border pieces of ground brushes are "
                "listed only with kind border, and stairs, holes and ladders only with kind stairs."),
            objectSchema({{QStringLiteral("kind"),
                              textProperty(QStringLiteral("Limits the list to one kind."),
                                  {QStringLiteral("ground"), QStringLiteral("wall"), QStringLiteral("doodad"),
                                      QStringLiteral("carpet"), QStringLiteral("table"),
                                      QStringLiteral("border"), QStringLiteral("stairs")})},
                {QStringLiteral("search"), textProperty(QStringLiteral("Part of the brush name."))}})),
        tool(QStringLiteral("find_items"), QStringLiteral("Find items"),
            QStringLiteral("Items of the loaded client by part of the name or by server ID."),
            objectSchema({{QStringLiteral("name"), textProperty(QStringLiteral("At least two letters."))},
                {QStringLiteral("item_id"), integerProperty(QStringLiteral("Server ID."), 1, 65535)}})),
        tool(QStringLiteral("view_items"), QStringLiteral("View items"),
            QStringLiteral(
                "A picture of items with their server IDs, to choose by look. Give item_ids, a doodad brush to "
                "see its variants, or a palette. Without any of them it lists the palettes."),
            objectSchema({{QStringLiteral("item_ids"),
                              QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                  {QStringLiteral("items"),
                                      QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")}}}}},
                {QStringLiteral("brush"), textProperty(QStringLiteral("Name of a doodad brush."))},
                {QStringLiteral("palette"),
                    textProperty(QStringLiteral("Palette with its group, such as raw/Stairs."))},
                {QStringLiteral("page"), integerProperty(QStringLiteral("120 items per page."), 1, 999)}})),
        tool(QStringLiteral("check_access"), QStringLiteral("Check access"),
            QStringLiteral(
                "Walks from a start tile through the area on all floors, using stairs, holes, ladders and "
                "doors, with your draft or proposal in place. Reports tiles that cannot be reached, blocked "
                "stairs, large bare squares, long straight borders, land that is cut off, strips of ground "
                "that are too narrow, single tiles that stick out and dark places underground."),
            [] {
                QJsonObject properties = areaProperties(256);
                properties.remove(QStringLiteral("z"));
                properties.insert(QStringLiteral("start_x"),
                    integerProperty(QStringLiteral("Where a player enters."), 0, 65535));
                properties.insert(QStringLiteral("start_y"), integerProperty(QString(), 0, 65535));
                properties.insert(QStringLiteral("goal_x"),
                    integerProperty(
                        QStringLiteral("Optional: also ask whether this tile can be reached."), 0, 65535));
                properties.insert(QStringLiteral("goal_y"), integerProperty(QString(), 0, 65535));
                properties.insert(QStringLiteral("goal_z"), integerProperty(QString(), 0, 15));
                properties.insert(
                    QStringLiteral("start_z"), integerProperty(QStringLiteral("Floor of the start."), 0, 15));
                return objectSchema(properties,
                    {QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("width"),
                        QStringLiteral("height"), QStringLiteral("start_x"), QStringLiteral("start_y"),
                        QStringLiteral("start_z")});
            }()),
        tool(QStringLiteral("view_map"), QStringLiteral("View map"),
            QStringLiteral(
                "A picture of a rectangle seen from floor z, with x and y coordinates on the edges. Up to 32 "
                "tiles wide shows every detail, up to 128 the composition. Shows "
                "your draft or waiting proposal unless proposal is false."),
            [] {
                QJsonObject properties = areaProperties(128);
                properties.insert(QStringLiteral("proposal"),
                    QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
                        {QStringLiteral("description"),
                            QStringLiteral("False shows the map without the draft or proposal.")}});
                properties.insert(QStringLiteral("floors_below"),
                    QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
                        {QStringLiteral("description"),
                            QStringLiteral("True also draws the floors underneath, shifted as in the game. "
                                           "Use it for upper storeys and roofs.")}});
                properties.insert(QStringLiteral("light"),
                    QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
                        {QStringLiteral("description"),
                            QStringLiteral("True shows darkness and the light of items, as underground or at "
                                           "night.")}});
                return objectSchema(properties,
                    {QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("z"), QStringLiteral("width"),
                        QStringLiteral("height")});
            }()),
        tool(QStringLiteral("propose_changes"), QStringLiteral("Propose changes"),
            QStringLiteral(
                "Shows a set of changes on the user's map as a preview, on one floor or several. Operations "
                "run in order. In \"Ask me first\" mode the user applies or rejects it, so tell the user "
                "that it is waiting in DME. Work with draft true until it is finished. Tiles outside the "
                "selection and protected tiles are skipped and counted in the reply. At most 40000 tiles. "
                "Borders between grounds are added automatically, so check them with view_map."),
            objectSchema(
                {{QStringLiteral("summary"),
                     textProperty(QStringLiteral("What changes, in a few words, shown to the user."))},
                    {QStringLiteral("operations"),
                        QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                            {QStringLiteral("maxItems"), 5000},
                            {QStringLiteral("description"), QStringLiteral("width and height default to 1.")},
                            {QStringLiteral("items"), operationSchema()}}},
                    {QStringLiteral("borders"),
                        QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
                            {QStringLiteral("description"),
                                QStringLiteral(
                                    "True by default: after all operations, borders are recalculated where "
                                    "the ground changed. Tiles where you add or remove border items "
                                    "yourself keep yours. False leaves all borders to you.")}}},
                    {QStringLiteral("origin_x"),
                        integerProperty(
                            QStringLiteral("Added to every x of the operations, so that plans, points "
                                           "and items can count from 0. Default 0."),
                            0, 65535)},
                    {QStringLiteral("origin_y"),
                        integerProperty(QStringLiteral("Added to every y of the operations."), 0, 65535)},
                    {QStringLiteral("seed"),
                        integerProperty(
                            QStringLiteral("Any number. The same seed and operations give the same "
                                           "random ground, doodads and scattering again."),
                            0, 2147483647)},
                    {QStringLiteral("draft"),
                        QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
                            {QStringLiteral("description"),
                                QStringLiteral(
                                    "True keeps the result hidden from the user, so that you can check "
                                    "and correct it first.")}}},
                    {QStringLiteral("extend"),
                        QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
                            {QStringLiteral("description"),
                                QStringLiteral("True adds the operations to your draft, or to the waiting "
                                               "proposal, instead of starting again from the map. With draft "
                                               "false and an empty list it shows the draft to the user.")}}}},
                {QStringLiteral("summary"), QStringLiteral("operations")}),
            false)};
    return tools;
}

QString Mcp::socketName()
{
    const QString override = qEnvironmentVariable("DME_MCP_SERVER");
    if (!override.isEmpty()) return override;
    const QByteArray user
        = QCryptographicHash::hash(QDir::homePath().toUtf8(), QCryptographicHash::Sha256).toHex().left(16);
    return QStringLiteral("dewral-map-editor-ai-") + QString::fromLatin1(user);
}

QJsonObject Mcp::textResult(const QString &text, bool isError)
{
    return {{QStringLiteral("content"),
                QJsonArray{QJsonObject{
                    {QStringLiteral("type"), QStringLiteral("text")}, {QStringLiteral("text"), text}}}},
        {QStringLiteral("isError"), isError}};
}

Mcp::Session::Session(QString version, ToolCall callTool, ClientNamed clientNamed)
    : m_version(std::move(version)), m_callTool(std::move(callTool)), m_clientNamed(std::move(clientNamed))
{ }

QByteArray Mcp::Session::handleLine(const QByteArray &line)
{
    if (line.trimmed().isEmpty()) return {};
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(line, &parseError);
    if (parseError.error != QJsonParseError::NoError)
        return errorReply(QJsonValue::Null, errorObject(ParseError, QStringLiteral("Invalid JSON")));

    const QJsonObject message = document.object();
    const QJsonValue id = message.value(QStringLiteral("id"));
    const QString method = message.value(QStringLiteral("method")).toString();
    if (!document.isObject() || method.isEmpty())
        return errorReply(
            QJsonValue::Null, errorObject(InvalidRequest, QStringLiteral("Expected one JSON-RPC request")));
    if (id.isUndefined()) return {};

    const QJsonObject params = message.value(QStringLiteral("params")).toObject();
    const QJsonObject meta = params.value(QStringLiteral("_meta")).toObject();
    const bool stateless = meta.contains(VersionKey);
    if (stateless && meta.value(VersionKey).toString() != StatelessVersion) {
        return errorReply(id,
            errorObject(UnsupportedProtocolVersion, QStringLiteral("Unsupported protocol version"),
                {{QStringLiteral("supported"), QJsonArray{StatelessVersion}},
                    {QStringLiteral("requested"), meta.value(VersionKey)}}));
    }
    rememberClient(meta.value(ClientInfoKey).toObject());

    QJsonObject result;
    if (method == QLatin1String("initialize")) {
        rememberClient(params.value(QStringLiteral("clientInfo")).toObject());
        result = initialize(params);
    } else if (method == QLatin1String("server/discover")) {
        result = discover();
    } else if (method == QLatin1String("tools/list")) {
        result.insert(QStringLiteral("tools"), toolDefinitions());
        if (stateless) {
            result.insert(QStringLiteral("ttlMs"), ToolListLifetimeMs);
            result.insert(QStringLiteral("cacheScope"), QStringLiteral("public"));
        }
    } else if (method == QLatin1String("tools/call")) {
        const QString name = params.value(QStringLiteral("name")).toString();
        if (!isKnownTool(name))
            return errorReply(id, errorObject(InvalidParams, QStringLiteral("Unknown tool: %1").arg(name)));
        result = m_callTool(name, params.value(QStringLiteral("arguments")).toObject());
    } else if (method != QLatin1String("ping")) {
        return errorReply(
            id, errorObject(MethodNotFound, QStringLiteral("Method not found: %1").arg(method)));
    }
    if (stateless) result.insert(QStringLiteral("resultType"), QStringLiteral("complete"));
    return reply(id, QStringLiteral("result"), result);
}

QJsonObject Mcp::Session::initialize(const QJsonObject &params) const
{
    const QString requested = params.value(QStringLiteral("protocolVersion")).toString();
    return {{QStringLiteral("protocolVersion"),
                handshakeVersions().contains(requested) ? requested : handshakeVersions().first()},
        {QStringLiteral("capabilities"), QJsonObject{{QStringLiteral("tools"), QJsonObject{}}}},
        {QStringLiteral("serverInfo"), serverInfo()}, {QStringLiteral("instructions"), instructions()}};
}

QJsonObject Mcp::Session::discover() const
{
    return {{QStringLiteral("supportedVersions"), QJsonArray{StatelessVersion}},
        {QStringLiteral("capabilities"), QJsonObject{{QStringLiteral("tools"), QJsonObject{}}}},
        {QStringLiteral("_meta"), QJsonObject{{ServerInfoKey, serverInfo()}}},
        {QStringLiteral("instructions"), instructions()}, {QStringLiteral("ttlMs"), ToolListLifetimeMs},
        {QStringLiteral("cacheScope"), QStringLiteral("public")},
        {QStringLiteral("resultType"), QStringLiteral("complete")}};
}

QJsonObject Mcp::Session::serverInfo() const
{
    return {{QStringLiteral("name"), QStringLiteral("dewral-map-editor")},
        {QStringLiteral("title"), QStringLiteral("Dewral Map Editor")},
        {QStringLiteral("version"), m_version}};
}

void Mcp::Session::rememberClient(const QJsonObject &clientInfo)
{
    QString name = clientInfo.value(QStringLiteral("title")).toString().simplified();
    if (name.isEmpty()) name = clientInfo.value(QStringLiteral("name")).toString().simplified();
    name.truncate(40);
    if (name.isEmpty() || name == m_clientName) return;
    m_clientName = name;
    if (m_clientNamed) m_clientNamed(name);
}
