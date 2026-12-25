#ifndef MCPPROTOCOL_H
#define MCPPROTOCOL_H

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <functional>

/**
 * Model Context Protocol side of the AI connection, without any I/O.
 *
 * dme-mcp serves two protocol eras over the same stdio stream: clients that open with an
 * "initialize" handshake (2024-11-05 to 2025-11-25) and the stateless 2026-07-28 revision, where
 * every request names its version in _meta. A request is treated as stateless exactly when it
 * carries that _meta key.
 */
namespace Mcp {

/** Tools offered to the AI, as MCP tool objects with JSON Schema inputs. */
QJsonArray toolDefinitions();

/** Name of the per-user local socket between dme-mcp and DME. DME_MCP_SERVER replaces it in tests. */
QString socketName();

/** An MCP tool result holding one text block. */
QJsonObject textResult(const QString &text, bool isError = false);

class Session {
public:
    using ToolCall = std::function<QJsonObject(const QString &tool, const QJsonObject &arguments)>;
    using ClientNamed = std::function<void(const QString &client)>;

    Session(QString version, ToolCall callTool, ClientNamed clientNamed = {});

    /** Handles one JSON-RPC message and returns the reply line, or an empty array for no reply. */
    QByteArray handleLine(const QByteArray &line);

    QString clientName() const { return m_clientName; }

private:
    QJsonObject initialize(const QJsonObject &params) const;
    QJsonObject discover() const;
    QJsonObject serverInfo() const;
    void rememberClient(const QJsonObject &clientInfo);

    QString m_version;
    ToolCall m_callTool;
    ClientNamed m_clientNamed;
    QString m_clientName;
};

}

#endif
