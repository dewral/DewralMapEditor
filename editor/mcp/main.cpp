#include "mcpprotocol.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QLocalSocket>
#include <iostream>
#include <string>

#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#endif

namespace {
constexpr int ConnectTimeoutMs = 2000;
constexpr int ReplyTimeoutMs = 30000;

/** Carries tool calls to the open editor. One JSON object per line goes each way, one call at a time. */
class EditorLink {
public:
    void setClient(const QString &client)
    {
        m_client = client;
        send({});
    }

    QJsonObject callTool(const QString &tool, const QJsonObject &arguments)
    {
        const QJsonObject result
            = send({{QStringLiteral("tool"), tool}, {QStringLiteral("arguments"), arguments}});
        if (!result.isEmpty()) return result;
        return Mcp::textResult(
            QStringLiteral(
                "DME is not answering. Ask the user to open Dewral Map Editor, load a map and turn on "
                "Tools > AI Connection, then try again."),
            true);
    }

private:
    bool connected()
    {
        // Reads the pending end of a connection that DME closed since the last call.
        if (m_socket.state() == QLocalSocket::ConnectedState) m_socket.waitForReadyRead(0);
        if (m_socket.state() == QLocalSocket::ConnectedState) return true;
        m_socket.abort();
        m_socket.connectToServer(Mcp::socketName());
        return m_socket.waitForConnected(ConnectTimeoutMs);
    }

    /** Sends a request with the client name and returns the reply, empty when DME cannot be reached. */
    QJsonObject send(QJsonObject request)
    {
        if (!connected()) return {};
        request.insert(QStringLiteral("client"), m_client);
        m_socket.write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');

        QElapsedTimer timer;
        timer.start();
        while (!m_socket.canReadLine()) {
            const int remaining = ReplyTimeoutMs - static_cast<int>(timer.elapsed());
            if (remaining <= 0 || !m_socket.waitForReadyRead(remaining)) {
                // A late reply must not be taken for the answer to the next call.
                m_socket.abort();
                return {};
            }
        }
        return QJsonDocument::fromJson(m_socket.readLine()).object();
    }

    QLocalSocket m_socket;
    QString m_client;
};
}

/**
 * MCP server started by the AI app (Claude Code, Claude Desktop and others) over stdio.
 *
 * It holds no map data and opens no network port. It answers the protocol itself and passes tool
 * calls to the running DME over a local socket of the current user, so it also starts and lists its
 * tools while DME is closed.
 */
int main(int argc, char *argv[])
{
#ifdef Q_OS_WIN
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    QCoreApplication app(argc, argv);

    EditorLink editor;
    Mcp::Session session(
        QStringLiteral(DME_VERSION),
        [&](const QString &tool, const QJsonObject &arguments) { return editor.callTool(tool, arguments); },
        [&](const QString &client) { editor.setClient(client); });

    std::string line;
    while (std::getline(std::cin, line)) {
        const QByteArray reply = session.handleLine(QByteArray::fromStdString(line));
        if (!reply.isEmpty()) std::cout.write(reply.constData(), reply.size()).flush();
    }
    return 0;
}
