#include "aiconnection.h"
#include "aimaptools.h"
#include "brushstore.h"
#include "mapview.h"
#include "mcpprotocol.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSettings>
#include <QTime>

namespace {
constexpr int kMaxActivity = 100;
constexpr int kMaxSummary = 200;
constexpr qint64 kMaxRequestBytes = 8 * 1024 * 1024;
constexpr int kProbeTimeoutMs = 300;

const QString EnabledKey = QStringLiteral("aiConnection/enabled");
const QString ModeKey = QStringLiteral("aiConnection/mode");
const QString SelectionOnlyKey = QStringLiteral("aiConnection/selectionOnly");
const QString AllFloorsKey = QStringLiteral("aiConnection/allFloors");
const QString ProtectContentKey = QStringLiteral("aiConnection/protectContent");

bool isMode(const QString &mode)
{
    return mode == QLatin1String("read") || mode == QLatin1String("ask") || mode == QLatin1String("auto");
}

/** AI apps introduce themselves with package-like names; the user knows them by their product name. */
QString displayName(const QString &client)
{
    static const QHash<QString, QString> names{{QStringLiteral("claude-code"), QStringLiteral("Claude Code")},
        {QStringLiteral("claude-ai"), QStringLiteral("Claude Desktop")},
        {QStringLiteral("codex-mcp-client"), QStringLiteral("Codex")}};
    return names.value(client, client);
}

QString areaText(const QVariantMap &area)
{
    return QStringLiteral("%1 x %2 tiles from x=%3 y=%4 z=%5")
        .arg(area.value(QStringLiteral("width")).toInt())
        .arg(area.value(QStringLiteral("height")).toInt())
        .arg(area.value(QStringLiteral("x")).toInt())
        .arg(area.value(QStringLiteral("y")).toInt())
        .arg(area.value(QStringLiteral("z")).toInt());
}

QString areaLabel(const QRect &area, int z)
{
    return AiConnection::tr("%1 × %2 at %3, %4, %5")
        .arg(area.width())
        .arg(area.height())
        .arg(area.x())
        .arg(area.y())
        .arg(z);
}
}

AiConnection::AiConnection(BrushStore *brushStore, TilesetStore *tilesetStore, QObject *parent)
    : QObject(parent), m_brushStore(brushStore), m_tilesetStore(tilesetStore)
{
    const QSettings settings;
    m_enabled = settings.value(EnabledKey, false).toBool();
    m_mode = settings.value(ModeKey).toString();
    if (!isMode(m_mode)) m_mode = QStringLiteral("ask");
    m_selectionOnly = settings.value(SelectionOnlyKey, true).toBool();
    m_allFloors = settings.value(AllFloorsKey, true).toBool();
    m_protectContent = settings.value(ProtectContentKey, true).toBool();
}

AiConnection::~AiConnection()
{
    for (auto it = m_clients.cbegin(); it != m_clients.cend(); ++it) it.key()->disconnect(this);
}

void AiConnection::setEnabled(bool enabled)
{
    if (m_enabled == enabled) return;
    m_enabled = enabled;
    QSettings().setValue(EnabledKey, enabled);
    if (enabled)
        startListening();
    else
        stopListening();
    emit connectionChanged();
}

QString AiConnection::clientName() const
{
    return displayName(m_lastClient);
}

void AiConnection::setMode(const QString &mode)
{
    if (!isMode(mode) || mode == m_mode) return;
    m_mode = mode;
    QSettings().setValue(ModeKey, mode);
    emit permissionsChanged();
}

void AiConnection::setSelectionOnly(bool selectionOnly)
{
    if (selectionOnly == m_selectionOnly) return;
    m_selectionOnly = selectionOnly;
    QSettings().setValue(SelectionOnlyKey, selectionOnly);
    emit permissionsChanged();
}

void AiConnection::setAllFloors(bool allFloors)
{
    if (allFloors == m_allFloors) return;
    m_allFloors = allFloors;
    QSettings().setValue(AllFloorsKey, allFloors);
    emit permissionsChanged();
}

void AiConnection::setProtectContent(bool protectContent)
{
    if (protectContent == m_protectContent) return;
    m_protectContent = protectContent;
    QSettings().setValue(ProtectContentKey, protectContent);
    emit permissionsChanged();
}

QVariantMap AiConnection::editArea() const
{
    return m_view ? m_view->aiEditArea() : QVariantMap{};
}

QVariantMap AiConnection::proposal() const
{
    if (!m_view || m_proposalState != ProposalState::Waiting) return {};
    QVariantMap proposal = m_view->aiProposalArea();
    proposal.insert(QStringLiteral("summary"), m_proposalSummary);
    proposal.insert(QStringLiteral("skippedOutside"), m_skippedOutside);
    proposal.insert(QStringLiteral("skippedProtected"), m_skippedProtected);
    return proposal;
}

bool AiConnection::proposalShown() const
{
    return m_view && m_view->aiProposalShown();
}

void AiConnection::setProposalShown(bool shown)
{
    if (m_view && shown != proposalShown()) m_view->showAiProposal(shown);
}

QString AiConnection::bridgePath() const
{
#ifdef Q_OS_WIN
    const QString name = QStringLiteral("dme-mcp.exe");
#else
    const QString name = QStringLiteral("dme-mcp");
#endif
    return QDir::toNativeSeparators(QDir(QCoreApplication::applicationDirPath()).filePath(name));
}

void AiConnection::setMapView(QObject *view)
{
    auto *mapView = qobject_cast<MapView *>(view);
    if (mapView == m_view) return;
    if (m_view) m_view->disconnect(this);
    m_view = mapView;
    if (m_view) {
        connect(m_view, &MapView::selectionChanged, this, &AiConnection::editAreaChanged);
        connect(m_view, &MapView::aiProposalChanged, this, [this] {
            if (m_proposalState == ProposalState::Waiting && !m_view->aiProposalActive())
                finishProposal(
                    ProposalState::Discarded, tr("Proposal closed: another map or preview was opened"));
            emit proposalChanged();
        });
        if (m_enabled && !m_server) startListening();
    }
    emit editAreaChanged();
    emit connectionChanged();
}

QString AiConnection::applyProposal()
{
    if (!m_view || m_proposalState != ProposalState::Waiting) return tr("There is no proposal to apply.");
    const QString summary = m_proposalSummary;
    m_proposalState = ProposalState::Applied;
    const QString error = m_view->applyAiProposal();
    finishProposal(error.isEmpty() ? ProposalState::Applied : ProposalState::Outdated,
        error.isEmpty() ? tr("Applied: %1").arg(summary) : tr("Not applied: %1").arg(error));
    return error.isEmpty() ? QString() : tr("%1 Ask the AI for a new proposal.").arg(error);
}

void AiConnection::rejectProposal()
{
    if (!m_view || m_proposalState != ProposalState::Waiting) return;
    finishProposal(ProposalState::Rejected, tr("Rejected: %1").arg(m_proposalSummary));
    m_view->dropAiProposal();
}

QString AiConnection::setupText(const QString &app) const
{
    const QString path = bridgePath();
    if (app == QLatin1String("claude-code"))
        return QStringLiteral("claude mcp add --scope user --transport stdio dme -- \"%1\"").arg(path);
    if (app == QLatin1String("codex")) return QStringLiteral("codex mcp add dme -- \"%1\"").arg(path);
    const QJsonObject server{{QStringLiteral("command"), path}};
    const QJsonObject configuration{
        {QStringLiteral("mcpServers"), QJsonObject{{QStringLiteral("dme"), server}}}};
    return QString::fromUtf8(QJsonDocument(configuration).toJson(QJsonDocument::Indented)).trimmed();
}

void AiConnection::startListening()
{
    m_error.clear();
    const QString name = Mcp::socketName();
    QLocalSocket probe;
    probe.connectToServer(name);
    if (probe.waitForConnected(kProbeTimeoutMs)) {
        m_error = tr("Another DME window is using the AI connection. Turn it off there first.");
        emit connectionChanged();
        return;
    }

    // Nobody answers, so a socket file left by a crash can be replaced.
    QLocalServer::removeServer(name);
    m_server = new QLocalServer(this);
    m_server->setSocketOptions(QLocalServer::UserAccessOption);
    connect(m_server, &QLocalServer::newConnection, this, &AiConnection::acceptConnections);
    if (!m_server->listen(name)) {
        m_error = tr("The AI connection could not start: %1").arg(m_server->errorString());
        delete m_server;
        m_server = nullptr;
    }
    emit connectionChanged();
}

void AiConnection::stopListening()
{
    rejectProposal();
    const QList<QLocalSocket *> sockets = m_clients.keys();
    m_clients.clear();
    m_lastClient.clear();
    for (QLocalSocket *socket : sockets) {
        socket->disconnect(this);
        socket->disconnectFromServer();
        socket->deleteLater();
    }
    delete m_server;
    m_server = nullptr;
    m_error.clear();
}

void AiConnection::acceptConnections()
{
    while (QLocalSocket *socket = m_server->nextPendingConnection()) {
        m_clients.insert(socket, {});
        connect(socket, &QLocalSocket::readyRead, this, [this, socket] { readRequests(socket); });
        connect(socket, &QLocalSocket::disconnected, this, [this, socket] {
            const QString client = m_clients.take(socket);
            socket->deleteLater();
            if (client.isEmpty()) return;
            addActivity(tr("%1 disconnected").arg(displayName(client)));
            const QStringList remaining = m_clients.values();
            if (!remaining.contains(m_lastClient)) m_lastClient = remaining.value(0);
            emit connectionChanged();
        });
        readRequests(socket);
    }
}

void AiConnection::readRequests(QLocalSocket *socket)
{
    const QPointer<QLocalSocket> guard(socket);
    while (guard && m_clients.contains(socket) && socket->canReadLine()) {
        const QJsonObject request = QJsonDocument::fromJson(socket->readLine()).object();
        const QString client = request.value(QStringLiteral("client")).toString().left(40);
        const QString introduced = client.isEmpty() ? tr("AI app") : client;
        if (m_clients.value(socket) != introduced) {
            m_clients.insert(socket, introduced);
            addActivity(tr("%1 connected").arg(displayName(introduced)));
        }
        if (m_lastClient != introduced) {
            m_lastClient = introduced;
            emit connectionChanged();
        }
        const QString tool = request.value(QStringLiteral("tool")).toString();
        const QJsonObject reply = tool.isEmpty()
            ? QJsonObject{}
            : callTool(tool, request.value(QStringLiteral("arguments")).toObject());
        if (guard) socket->write(QJsonDocument(reply).toJson(QJsonDocument::Compact) + '\n');
    }
    if (guard && socket->bytesAvailable() > kMaxRequestBytes) socket->abort();
}

void AiConnection::addActivity(const QString &text)
{
    m_activity.prepend(
        QVariantMap{{QStringLiteral("time"), QTime::currentTime().toString(QStringLiteral("HH:mm"))},
            {QStringLiteral("text"), text}});
    if (m_activity.size() > kMaxActivity) m_activity.removeLast();
    emit activityChanged();
}

void AiConnection::finishProposal(ProposalState state, const QString &activity)
{
    m_proposalState = state;
    addActivity(activity);
    emit proposalChanged();
}

bool AiConnection::mapReady() const
{
    return m_view && m_view->otbm() && m_view->otbm()->isLoaded() && !m_view->otbm()->isLoading()
        && m_view->otb() && m_view->otb()->isLoaded();
}

QJsonObject AiConnection::callTool(const QString &tool, const QJsonObject &arguments)
{
    if (!mapReady()) {
        return Mcp::textResult(
            QStringLiteral("No map is open in DME. Ask the user to load a client and open a map."), true);
    }
    if (tool == QLatin1String("get_map_info")) return mapInfo();
    if (tool == QLatin1String("get_selection")) return selectionInfo();
    if (tool == QLatin1String("read_area")) {
        QRect area;
        int z = 0;
        const QString error = AiMapTools::areaFromArguments(arguments, 100, 2500, area, z);
        if (!error.isEmpty()) return Mcp::textResult(error, true);
        addActivity(tr("Read %1").arg(areaLabel(area, z)));
        return AiMapTools::readArea(
            *m_view, area, z, arguments.value(QStringLiteral("proposal")).toBool(true));
    }
    if (tool == QLatin1String("list_brushes")) {
        return AiMapTools::listBrushes(*m_view, *m_brushStore,
            arguments.value(QStringLiteral("kind")).toString(),
            arguments.value(QStringLiteral("search")).toString().trimmed());
    }
    if (tool == QLatin1String("find_items")) return AiMapTools::findItems(*m_view, arguments);
    if (tool == QLatin1String("view_items"))
        return AiMapTools::viewItems(*m_view, *m_brushStore, m_tilesetStore, arguments);
    if (tool == QLatin1String("view_map")) return viewMap(arguments);
    if (tool == QLatin1String("check_access")) return checkAccess(arguments);
    if (tool == QLatin1String("propose_changes")) return proposeChanges(arguments);
    return Mcp::textResult(
        QStringLiteral("This version of DME has no tool %1. Restart the AI app.").arg(tool), true);
}

QString AiConnection::proposalStateText() const
{
    switch (m_proposalState) {
    case ProposalState::None: return QStringLiteral("none yet");
    case ProposalState::Waiting: return QStringLiteral("waiting for the user to apply or reject it");
    case ProposalState::Applied: return QStringLiteral("applied to the map");
    case ProposalState::Rejected: return QStringLiteral("rejected by the user");
    case ProposalState::Outdated: return QStringLiteral("not applied, because the map changed under it");
    case ProposalState::Discarded: return QStringLiteral("closed without applying");
    }
    return {};
}

QJsonObject AiConnection::mapInfo() const
{
    const OtbmReader &map = *m_view->otbm();
    const QString fileName = QFileInfo(map.filePath()).fileName();
    const double tileSize = std::max(1, m_view->tileSize());
    QStringList lines{QStringLiteral("Map: %1, %2 x %3 tiles")
                          .arg(fileName.isEmpty() ? QStringLiteral("(not saved yet)") : fileName)
                          .arg(map.width())
                          .arg(map.height()),
        QStringLiteral("Client version: %1").arg(m_view->dat() ? m_view->dat()->clientVersion() : 0),
        QStringLiteral("Visible to the user: x=%1..%2 y=%3..%4 z=%5")
            .arg(static_cast<int>(m_view->renderOriginX()))
            .arg(static_cast<int>(m_view->renderOriginX() + m_view->width() / tileSize))
            .arg(static_cast<int>(m_view->renderOriginY()))
            .arg(static_cast<int>(m_view->renderOriginY() + m_view->height() / tileSize))
            .arg(m_view->floor())};
    const QVariantMap area = editArea();
    lines.append(area.isEmpty() ? QStringLiteral("Selection: nothing is selected")
                                : QStringLiteral("Selection: ") + areaText(area));
    if (m_mode == QLatin1String("read"))
        lines.append(QStringLiteral("Changes: not allowed, the user chose \"Read only\""));
    else
        lines.append((m_mode == QLatin1String("auto")
                             ? QStringLiteral("Changes: applied at once as one undo step")
                             : QStringLiteral("Changes: the user applies or rejects each proposal"))
            + (!m_selectionOnly   ? QStringLiteral(", anywhere on the map")
                    : m_allFloors ? QStringLiteral(", inside the selected area on every floor")
                                  : QStringLiteral(", only inside the selection on its floor"))
            + (m_protectContent
                    ? QStringLiteral(
                          ", except tiles with a house, spawn, zone or an item with its own attributes")
                    : QString()));
    lines.append(QStringLiteral("Your last proposal: ") + proposalStateText());
    if (m_view->aiDraftActive())
        lines.append(QStringLiteral("Draft: one is open. Show it with propose_changes, extend true and draft "
                                    "false."));
    return Mcp::textResult(lines.join(QLatin1Char('\n')));
}

QJsonObject AiConnection::selectionInfo() const
{
    const QVariantMap area = editArea();
    if (area.isEmpty())
        return Mcp::textResult(
            QStringLiteral("Nothing is selected. Ask the user to drag a box over an area of the map "
                           "with the selection tool while holding Shift. Empty areas count too."));
    const int tiles = area.value(QStringLiteral("tiles")).toInt();
    const bool rectangle
        = tiles == area.value(QStringLiteral("width")).toInt() * area.value(QStringLiteral("height")).toInt();
    return Mcp::textResult(rectangle
            ? areaText(area)
            : QStringLiteral("%1. Only %2 tiles of this rectangle are selected; changes to the "
                             "others are skipped.")
                  .arg(areaText(area))
                  .arg(tiles));
}

QJsonObject AiConnection::viewMap(const QJsonObject &arguments)
{
    QRect area;
    int z = 0;
    const QString error = AiMapTools::areaFromArguments(arguments, 128, 128 * 128, area, z);
    if (!error.isEmpty()) return Mcp::textResult(error, true);
    const bool draft = m_view->aiDraftActive();
    MapView::AiViewOptions options;
    options.withProposal = arguments.value(QStringLiteral("proposal")).toBool(true)
        && (draft || m_proposalState == ProposalState::Waiting);
    options.light = arguments.value(QStringLiteral("light")).toBool();
    options.floorsBelow = arguments.value(QStringLiteral("floors_below")).toBool();
    const QImage picture = m_view->renderAiView(area, z, options);
    if (picture.isNull())
        return Mcp::textResult(
            QStringLiteral("DME is still loading sprites. Try again in a few seconds."), true);
    addActivity(tr("Looked at %1").arg(areaLabel(area, z)));
    return AiMapTools::pictureResult(picture, area, z,
        !options.withProposal ? QStringLiteral("The current map,")
            : draft           ? QStringLiteral("The map with your draft,")
                              : QStringLiteral("The map with your waiting proposal,"));
}

QJsonObject AiConnection::checkAccess(const QJsonObject &arguments)
{
    const auto number = [&](const char *name) { return arguments.value(QLatin1String(name)).toInt(-1); };
    const int startX = number("start_x"), startY = number("start_y"), startZ = number("start_z");
    if (startX < 0 || startY < 0 || startZ < 0 || startZ > 15)
        return Mcp::textResult(QStringLiteral("start_x, start_y and start_z are required."), true);
    QJsonObject areaArguments = arguments;
    areaArguments.insert(QStringLiteral("z"), startZ);
    QRect area;
    int z = 0;
    const QString error = AiMapTools::areaFromArguments(areaArguments, 256, 160 * 160, area, z);
    if (!error.isEmpty()) return Mcp::textResult(error, true);
    addActivity(tr("Checked the ways in %1").arg(areaLabel(area, z)));
    const QPoint goal(number("goal_x"), number("goal_y"));
    const int goalZ = number("goal_z");
    const bool hasGoal = goal.x() >= 0 && goal.y() >= 0 && goalZ >= 0 && goalZ <= 15;
    const MapView::AiAccess access
        = m_view->checkAiAccess(QPoint(startX, startY), startZ, area, goal, hasGoal ? goalZ : -1);
    QJsonObject result = AiMapTools::accessResult(access, area);
    if (!hasGoal || access.startBlocked) return result;
    const QString way = access.stepsToGoal < 0
        ? QStringLiteral("There is NO way from the start to the goal inside this area.")
        : QStringLiteral("The goal is %1 steps from the start.").arg(access.stepsToGoal);
    return Mcp::textResult(way + QLatin1Char('\n')
        + result.value(QStringLiteral("content"))
              .toArray()
              .first()
              .toObject()
              .value(QStringLiteral("text"))
              .toString());
}

QJsonObject AiConnection::proposeChanges(const QJsonObject &arguments)
{
    if (m_mode == QLatin1String("read"))
        return Mcp::textResult(
            QStringLiteral("The user allows only reading. Ask them to choose \"Ask me first\" in the "
                           "AI Connection panel."),
            true);
    const QString summary
        = arguments.value(QStringLiteral("summary")).toString().simplified().left(kMaxSummary);
    if (summary.isEmpty()) return Mcp::textResult(QStringLiteral("summary is required."), true);

    MapView::AiProposalOptions options;
    options.borders = arguments.value(QStringLiteral("borders")).toBool(true);
    options.extend = arguments.value(QStringLiteral("extend")).toBool();
    options.draft = arguments.value(QStringLiteral("draft")).toBool();
    options.origin = QPoint(arguments.value(QStringLiteral("origin_x")).toInt(),
        arguments.value(QStringLiteral("origin_y")).toInt());
    if (arguments.contains(QStringLiteral("seed")))
        options.seed = static_cast<quint32>(arguments.value(QStringLiteral("seed")).toInt());
    const QJsonObject result
        = m_view->proposeAiChanges(arguments.value(QStringLiteral("operations")).toArray(),
            {m_selectionOnly, m_protectContent, m_allFloors}, options);
    const QString error = result.value(QStringLiteral("error")).toString();
    if (!error.isEmpty()) return Mcp::textResult(error, true);

    const int skippedOutside = result.value(QStringLiteral("skippedOutside")).toInt();
    const int skippedProtected = result.value(QStringLiteral("skippedProtected")).toInt();
    QString text = QStringLiteral("%1 tiles change.").arg(result.value(QStringLiteral("tiles")).toInt());
    if (skippedOutside > 0)
        text += QStringLiteral(" Skipped %1 tiles outside the selection.").arg(skippedOutside);
    if (skippedProtected > 0) text += QStringLiteral(" Skipped %1 protected tiles.").arg(skippedProtected);
    const int skippedBorders = result.value(QStringLiteral("skippedBorders")).toInt();
    if (skippedBorders > 0)
        text += QStringLiteral(" %1 tiles next to the change need other borders but are protected or outside "
                               "the selection. Keep new ground one tile away from such tiles.")
                    .arg(skippedBorders);
    const QJsonArray notes = result.value(QStringLiteral("notes")).toArray();
    if (!notes.isEmpty()) text += QStringLiteral(" Check these:");
    for (const QJsonValue &note : notes) text += QStringLiteral("\n- ") + note.toString();
    if (options.draft) {
        addActivity(tr("Worked on a draft: %1").arg(summary));
        return Mcp::textResult(text
            + QStringLiteral(
                "\nThis is a draft that only you see. view_map and check_access use it. Correct it "
                "with extend true, and show it to the user with draft false."));
    }

    m_proposalState = ProposalState::Waiting;
    m_proposalSummary = summary;
    m_skippedOutside = skippedOutside;
    m_skippedProtected = skippedProtected;
    if (m_mode == QLatin1String("auto")) {
        const QString applyError = applyProposal();
        if (!applyError.isEmpty()) return Mcp::textResult(applyError, true);
        return Mcp::textResult(text + QStringLiteral("\nApplied to the map as one undo step."));
    }
    addActivity(tr("Proposed: %1").arg(summary));
    emit proposalChanged();
    emit proposalReceived(summary);
    return Mcp::textResult(text
        + QStringLiteral(
            "\nThe proposal is shown on the map and waits for the user to press Apply or Reject in DME."));
}
