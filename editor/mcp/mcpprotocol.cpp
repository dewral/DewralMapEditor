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
        "Coordinates are x to the east, y to the south and floor z from 0 to 15, where 7 is ground level and "
        "8 or more is underground. A tile is a stack of items: ground first, then borders, walls and objects. "
        "Items are server IDs; use list_brushes and find_items to learn which IDs exist and never guess them. "
        "Work in this order: get_map_info, get_selection, read_area or view_map, then propose_changes, then "
        "view_map to check the proposal. The user normally reviews each proposal in DME and applies or rejects "
        "it. A new proposal replaces the one that is waiting. Saving the map is left to the user.");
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
        textProperty(QStringLiteral("set_ground replaces the ground item and keeps everything on it. "
                                    "add_item adds one item to every tile. remove_item removes every copy of "
                                    "item_id. clear_items removes everything except ground. clear_tile also "
                                    "removes the ground."),
            {QStringLiteral("set_ground"), QStringLiteral("add_item"), QStringLiteral("remove_item"),
                QStringLiteral("clear_items"), QStringLiteral("clear_tile")}));
    properties.insert(QStringLiteral("item_id"),
        integerProperty(QStringLiteral("Server ID for set_ground, add_item and remove_item."), 1, 65535));
    properties.insert(QStringLiteral("brush"),
        textProperty(QStringLiteral(
            "Instead of item_id for set_ground: the name of a ground brush. Each tile gets a random item with "
            "the chances of the brush. Best for natural ground.")));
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
                "Leaves out a waiting proposal."),
            objectSchema(areaProperties(100),
                {QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("z"), QStringLiteral("width"),
                    QStringLiteral("height")})),
        tool(QStringLiteral("list_brushes"), QStringLiteral("List brushes"),
            QStringLiteral(
                "Ground, wall, doodad, carpet and table brushes of the loaded client with their item IDs. "
                "Search by words such as cave, grass or stone wall. Border pieces of ground brushes are "
                "listed only with kind border."),
            objectSchema(
                {{QStringLiteral("kind"),
                     textProperty(QStringLiteral("Limits the list to one kind."),
                         {QStringLiteral("ground"), QStringLiteral("wall"), QStringLiteral("doodad"),
                             QStringLiteral("carpet"), QStringLiteral("table"), QStringLiteral("border")})},
                    {QStringLiteral("search"), textProperty(QStringLiteral("Part of the brush name."))}})),
        tool(QStringLiteral("find_items"), QStringLiteral("Find items"),
            QStringLiteral("Items of the loaded client by part of the name or by server ID."),
            objectSchema({{QStringLiteral("name"), textProperty(QStringLiteral("At least two letters."))},
                {QStringLiteral("item_id"), integerProperty(QStringLiteral("Server ID."), 1, 65535)}})),
        tool(QStringLiteral("view_map"), QStringLiteral("View map"),
            QStringLiteral(
                "A picture of one floor of a rectangle, with x and y coordinates on the edges. Shows "
                "your waiting proposal unless proposal is false."),
            [] {
                QJsonObject properties = areaProperties(64);
                properties.insert(QStringLiteral("proposal"),
                    QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
                        {QStringLiteral("description"),
                            QStringLiteral("False shows the map without the waiting proposal.")}});
                return objectSchema(properties,
                    {QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("z"), QStringLiteral("width"),
                        QStringLiteral("height")});
            }()),
        tool(QStringLiteral("propose_changes"), QStringLiteral("Propose changes"),
            QStringLiteral(
                "Shows a set of changes on the user's map as a preview. Operations run in order. In "
                "\"Ask me first\" mode the user applies or rejects it, so tell the user that it is "
                "waiting in DME. Tiles outside the selection and protected tiles are skipped and "
                "counted in the reply. At most 10000 tiles. Borders between grounds are added "
                "automatically, so check them with view_map."),
            objectSchema(
                {{QStringLiteral("summary"),
                     textProperty(QStringLiteral("What changes, in a few words, shown to the user."))},
                    {QStringLiteral("operations"),
                        QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                            {QStringLiteral("minItems"), 1}, {QStringLiteral("maxItems"), 5000},
                            {QStringLiteral("description"), QStringLiteral("width and height default to 1.")},
                            {QStringLiteral("items"), operationSchema()}}},
                    {QStringLiteral("borders"),
                        QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
                            {QStringLiteral("description"),
                                QStringLiteral(
                                    "True by default: after all operations, borders are recalculated where "
                                    "the ground changed. Tiles where you add or remove border items "
                                    "yourself keep yours. False leaves all borders to you.")}}}},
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
