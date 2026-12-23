#ifndef AICONNECTION_H
#define AICONNECTION_H

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class BrushStore;
class MapView;
class QLocalServer;
class QLocalSocket;
class TilesetStore;

/**
 * Lets an AI app (Claude Code, Claude Desktop and others) read the open map and propose changes.
 *
 * The AI app starts dme-mcp, which passes its tool calls to this service over a local socket that
 * only the current user can open. DME contacts no AI service itself and opens no network port. The
 * connection is off until the user turns it on.
 *
 * The user, not the AI, decides what may happen: the mode, the selection limit and the protection of
 * special tiles are checked here for every call. No tool saves, opens or closes files.
 */
class AiConnection : public QObject {
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool enabled READ enabled WRITE setEnabled NOTIFY connectionChanged)
    Q_PROPERTY(QString error READ error NOTIFY connectionChanged)
    Q_PROPERTY(bool connected READ connected NOTIFY connectionChanged)
    Q_PROPERTY(QString clientName READ clientName NOTIFY connectionChanged)
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY permissionsChanged)
    Q_PROPERTY(bool selectionOnly READ selectionOnly WRITE setSelectionOnly NOTIFY permissionsChanged)
    Q_PROPERTY(bool allFloors READ allFloors WRITE setAllFloors NOTIFY permissionsChanged)
    Q_PROPERTY(bool protectContent READ protectContent WRITE setProtectContent NOTIFY permissionsChanged)
    Q_PROPERTY(QVariantMap editArea READ editArea NOTIFY editAreaChanged)
    Q_PROPERTY(QVariantMap proposal READ proposal NOTIFY proposalChanged)
    Q_PROPERTY(bool proposalShown READ proposalShown WRITE setProposalShown NOTIFY proposalChanged)
    Q_PROPERTY(QVariantList activity READ activity NOTIFY activityChanged)
    Q_PROPERTY(QString bridgePath READ bridgePath CONSTANT)

public:
    explicit AiConnection(
        BrushStore *brushStore, TilesetStore *tilesetStore = nullptr, QObject *parent = nullptr);
    ~AiConnection() override;

    bool enabled() const { return m_enabled; }

    void setEnabled(bool enabled);

    QString error() const { return m_error; }

    bool connected() const { return !clientName().isEmpty(); }

    QString clientName() const;

    /** "read" allows no changes, "ask" waits for the user, "auto" applies each proposal at once. */
    QString mode() const { return m_mode; }

    void setMode(const QString &mode);

    bool selectionOnly() const { return m_selectionOnly; }

    void setSelectionOnly(bool selectionOnly);

    /** Whether the selected area is open to the AI on every floor or only where it was selected. */
    bool allFloors() const { return m_allFloors; }

    void setAllFloors(bool allFloors);

    bool protectContent() const { return m_protectContent; }

    void setProtectContent(bool protectContent);
    QVariantMap editArea() const;
    /** The waiting proposal with its summary, area and tile counts, or an empty map. */
    QVariantMap proposal() const;
    bool proposalShown() const;
    void setProposalShown(bool shown);

    QVariantList activity() const { return m_activity; }

    QString bridgePath() const;

    /** Sets the map the AI works on and starts listening when the connection was left on. */
    Q_INVOKABLE void setMapView(QObject *view);
    /** Returns an empty string on success, otherwise a user-visible error. */
    Q_INVOKABLE QString applyProposal();
    Q_INVOKABLE void rejectProposal();
    /** Setup text for one app: "claude-code", "codex" (commands) or "json" (configuration file entry). */
    Q_INVOKABLE QString setupText(const QString &app) const;

    /** Runs one tool call and returns an MCP tool result. */
    QJsonObject callTool(const QString &tool, const QJsonObject &arguments);

signals:
    void connectionChanged();
    void permissionsChanged();
    void editAreaChanged();
    void proposalChanged();
    void activityChanged();
    void proposalReceived(const QString &summary);

private:
    enum class ProposalState { None, Waiting, Applied, Rejected, Outdated, Discarded };

    void startListening();
    void stopListening();
    void acceptConnections();
    void readRequests(QLocalSocket *socket);
    void addActivity(const QString &text);
    void finishProposal(ProposalState state, const QString &activity);
    bool mapReady() const;
    QString proposalStateText() const;
    QJsonObject mapInfo() const;
    QJsonObject selectionInfo() const;
    QJsonObject viewMap(const QJsonObject &arguments);
    QJsonObject checkAccess(const QJsonObject &arguments);
    QJsonObject proposeChanges(const QJsonObject &arguments);

    BrushStore *m_brushStore;
    TilesetStore *m_tilesetStore;
    QPointer<MapView> m_view;
    QLocalServer *m_server = nullptr;
    /** Open connections with the name each AI app gave, empty until it introduces itself. */
    QHash<QLocalSocket *, QString> m_clients;
    QString m_lastClient;
    bool m_enabled = false;
    QString m_error;
    QString m_mode;
    bool m_selectionOnly = true;
    bool m_allFloors = true;
    bool m_protectContent = true;
    ProposalState m_proposalState = ProposalState::None;
    QString m_proposalSummary;
    int m_skippedOutside = 0;
    int m_skippedProtected = 0;
    QVariantList m_activity;
};

#endif
