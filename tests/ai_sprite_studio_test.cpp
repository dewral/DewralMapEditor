#include <QtTest>
#include <QBuffer>
#include <QImage>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include "aispritestudio.h"

/** Minimal stand-in for the AI Sprite Studio REST API: one job that is running once, then completed. */
class FakeApi : public QObject {
    Q_OBJECT
public:
    QTcpServer server;
    QStringList requests;
    QList<QByteArray> idempotencyKeys;
    int submissions = 0;
    QHash<QString, int> polls;
    /** Response of image requests: "200 OK" sends a PNG, anything else an error body. */
    QByteArray imageStatus = "200 OK";
    /** Response of status requests when it is not "200 OK". */
    QByteArray pollStatus = "200 OK";
    /** Response of submissions: "202 Accepted" starts a job, empty drops the connection after the request. */
    QByteArray submitStatus = "202 Accepted";
    /** Holds back the first submission until the second was answered, so the replies arrive swapped. */
    bool swapSubmissionReplies = false;
    int imageRequests = 0;

    FakeApi()
    {
        server.listen(QHostAddress::LocalHost);
        connect(&server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = server.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] { handle(socket); });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }

    QString url() const { return QStringLiteral("http://127.0.0.1:%1/api/v1").arg(server.serverPort()); }

private:
    void handle(QTcpSocket *socket)
    {
        QByteArray &buffer = pending[socket];
        buffer += socket->readAll();
        const int headerEnd = buffer.indexOf("\r\n\r\n");
        if (headerEnd < 0) return;
        const QList<QByteArray> lines = buffer.left(headerEnd).split('\n');
        int contentLength = 0;
        QByteArray idempotency;
        for (const QByteArray &line : lines) {
            const QByteArray lower = line.trimmed().toLower();
            if (lower.startsWith("content-length:")) contentLength = lower.mid(15).trimmed().toInt();
            if (lower.startsWith("idempotency-key:")) idempotency = line.trimmed().mid(16).trimmed();
        }
        if (buffer.size() < headerEnd + 4 + contentLength) return;
        const QList<QByteArray> requestLine = lines.first().trimmed().split(' ');
        const QString method = QString::fromLatin1(requestLine.value(0));
        const QString path = QString::fromLatin1(requestLine.value(1));
        pending.remove(socket);
        requests.append(method + QLatin1Char(' ') + path);

        QByteArray status = "200 OK";
        QByteArray type = "application/json";
        QByteArray body;
        if (path.endsWith(QLatin1String("/credits"))) {
            body = R"({"creditsRemaining":100})";
        } else if (method == QLatin1String("POST") && path.endsWith(QLatin1String("/generations"))) {
            idempotencyKeys.append(idempotency);
            if (submitStatus.isEmpty()) {
                socket->abort();
                return;
            }
            status = submitStatus;
            body = QStringLiteral(
                R"({"jobId":"job-%1","status":"queued","creditsDeducted":20,"creditsRemaining":%2})")
                       .arg(++submissions)
                       .arg(100 - 20 * submissions)
                       .toUtf8();
        } else if (path.endsWith(QLatin1String("/image")) && ++imageRequests > 0 && imageStatus != "200 OK") {
            status = imageStatus;
            body = R"({"message":"image unavailable"})";
        } else if (path.contains(QLatin1String("/generations/job-"))
            && !path.endsWith(QLatin1String("/image")) && pollStatus != "200 OK") {
            ++polls[path];
            status = pollStatus;
            body = R"({"message":"status unavailable"})";
        } else if (path.endsWith(QLatin1String("/image"))) {
            QImage image(64, 64, QImage::Format_ARGB32);
            image.fill(Qt::transparent);
            image.setPixelColor(32, 32, Qt::red);
            QBuffer png(&body);
            png.open(QIODevice::WriteOnly);
            image.save(&png, "PNG");
            type = "image/png";
        } else if (path.contains(QLatin1String("/generations/job-"))) {
            const int seen = polls[path]++;
            body = seen == 0 ? R"({"status":"processing","progress":0.5})"
                             : R"({"status":"completed","progress":1})";
        } else {
            status = "404 Not Found";
            body = R"({"error":"NOT_FOUND","message":"missing"})";
        }
        const QByteArray response = "HTTP/1.1 " + status + "\r\nContent-Type: " + type
            + "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n"
            + body;
        const int delay
            = swapSubmissionReplies && method == QLatin1String("POST") && submissions == 1 ? 300 : 0;
        QTimer::singleShot(delay, socket, [socket, response] {
            socket->write(response);
            socket->disconnectFromHost();
        });
    }

    QHash<QTcpSocket *, QByteArray> pending;
};

class AiSpriteStudioTests : public QObject {
    Q_OBJECT
private slots:

    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("DewralTest"));
        QCoreApplication::setApplicationName(QStringLiteral("AiSpriteStudioTest"));
    }

    void suggestsModelFromObjectShape()
    {
        QCOMPARE(AiSpriteStudio::suggestModelFor({{"itemWidth", 1}, {"itemHeight", 1}}),
            QStringLiteral("flat-2d-item"));
        QCOMPARE(AiSpriteStudio::suggestModelFor({{"itemWidth", 2}, {"itemHeight", 2}}),
            QStringLiteral("oblique-objects"));
        QCOMPARE(AiSpriteStudio::suggestModelFor({{"isGround", true}}), QStringLiteral("grounds"));
        QCOMPARE(AiSpriteStudio::suggestModelFor({{"isVertical", true}}), QStringLiteral("walls"));
        QVERIFY(AiSpriteStudio::findModel(QStringLiteral("grounds")));
        QCOMPARE(AiSpriteStudio::findModel(QStringLiteral("grounds"))->credits, 60);
        QVERIFY(!AiSpriteStudio::findModel(QStringLiteral("unknown")));
    }

    void describesDominantColoursIgnoringOutline()
    {
        QImage image(10, 10, QImage::Format_ARGB32);
        image.fill(Qt::transparent);
        for (int y = 0; y < 10; ++y)
            for (int x = 0; x < 10; ++x) {
                if (x == 0 || y == 0)
                    image.setPixelColor(x, y, Qt::black);
                else if (x < 6)
                    image.setPixelColor(x, y, QColor(60, 160, 40));
                else if (y < 8)
                    image.setPixelColor(x, y, QColor(20, 70, 20));
            }
        QCOMPARE(AiSpriteStudio::describeColors(image), QStringLiteral("green, dark green"));
        QImage empty(4, 4, QImage::Format_ARGB32);
        empty.fill(Qt::transparent);
        QVERIFY(AiSpriteStudio::describeColors(empty).isEmpty());
    }

    void fitsImagesWithoutBlending()
    {
        QImage source(64, 64, QImage::Format_ARGB32);
        source.fill(Qt::transparent);
        source.setPixelColor(32, 32, QColor(255, 0, 0, 100));
        source.setPixelColor(0, 0, QColor(0, 0, 255, 200));

        const QImage kept = AiSpriteStudio::fitImage(source, 32, 32, QStringLiteral("keep"), false);
        QCOMPARE(kept.size(), QSize(64, 64));

        const QImage scaled = AiSpriteStudio::fitImage(source, 32, 32, QStringLiteral("scale"), true);
        QCOMPARE(scaled.size(), QSize(32, 32));
        QCOMPARE(scaled.pixelColor(0, 0), QColor(0, 0, 255, 255));

        const QImage cropped = AiSpriteStudio::fitImage(source, 32, 32, QStringLiteral("crop"), false);
        QCOMPARE(cropped.size(), QSize(32, 32));
        QCOMPARE(cropped.pixelColor(16, 16).alpha(), 100);

        const QImage cleaned = AiSpriteStudio::fitImage(source, 32, 32, QStringLiteral("crop"), true);
        QCOMPARE(cleaned.pixelColor(16, 16).alpha(), 0);

        const QImage padded = AiSpriteStudio::fitImage(cropped, 64, 64, QStringLiteral("crop"), false);
        QCOMPARE(padded.size(), QSize(64, 64));
        QCOMPARE(padded.pixelColor(32, 32).alpha(), 100);
    }

    void rejectsInvalidRequests()
    {
        qunsetenv("AISPRITESTUDIO_API_KEY");
        AiSpriteStudio studio;
        studio.forgetApiKey();
        QVERIFY(!studio.configured());
        QVERIFY(!studio.generate(QStringLiteral("sword"), QStringLiteral("flat-2d-item"), 1).isEmpty());
        qputenv("AISPRITESTUDIO_API_KEY", "test-key");
        QCOMPARE(studio.keySource(), QStringLiteral("environment"));
        QVERIFY(!studio.generate(QStringLiteral("  "), QStringLiteral("flat-2d-item"), 1).isEmpty());
        QVERIFY(!studio.generate(QStringLiteral("sword"), QStringLiteral("nope"), 1).isEmpty());
        QVERIFY(!studio.generate(QStringLiteral("sword"), QStringLiteral("flat-2d-item"), 5).isEmpty());
        QVERIFY(
            !studio.generate(QString(2001, QLatin1Char('a')), QStringLiteral("flat-2d-item"), 1).isEmpty());
        QVERIFY(studio.jobs().isEmpty());
    }

    void tracksGeminiApiKey()
    {
        AiSpriteStudio studio;
        QVERIFY(!studio.saveGeminiApiKey(QStringLiteral("   ")));
        qputenv("GEMINI_API_KEY", "test-gemini-key");
        QVERIFY(studio.geminiConfigured());
        QCOMPARE(studio.geminiKeySource(), QStringLiteral("environment"));
        qunsetenv("GEMINI_API_KEY");
    }

    void generatesPollsAndDownloadsEachOption()
    {
        FakeApi api;
        QVERIFY(api.server.isListening());
        qputenv("AISPRITESTUDIO_API_URL", api.url().toUtf8());
        qputenv("AISPRITESTUDIO_API_KEY", "test-key");
        AiSpriteStudio studio;

        studio.refreshCredits();
        QTRY_COMPARE_WITH_TIMEOUT(studio.credits(), 100, 5000);

        QSignalSpy finished(&studio, &AiSpriteStudio::jobFinished);
        QCOMPARE(studio.generate(QStringLiteral("green seaweed"), QStringLiteral("oblique-objects"), 2),
            QString());
        QVERIFY(studio.busy());
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 2, 20000);
        QVERIFY(!studio.busy());
        QCOMPARE(api.submissions, 2);
        QCOMPARE(studio.credits(), 60);
        QCOMPARE(api.idempotencyKeys.size(), 2);
        QVERIFY(!api.idempotencyKeys.first().isEmpty());
        QVERIFY(api.idempotencyKeys.first() != api.idempotencyKeys.last());

        const QVariantMap job = studio.jobs().first().toMap();
        QCOMPARE(job.value("state").toString(), QStringLiteral("completed"));
        QCOMPARE(job.value("width").toInt(), 64);
        const QString fitted
            = studio.prepareImport(job.value("id").toString(), 32, 32, QStringLiteral("scale"), true);
        QVERIFY(!fitted.isEmpty());
        QCOMPARE(QImage(QUrl(fitted).toLocalFile()).size(), QSize(32, 32));
        QVERIFY(studio.recentHistory(10).size() >= 2);

        const QString exported = QDir::temp().filePath(QStringLiteral("dme-ai-sprite-export.png"));
        QCOMPARE(studio.exportResult(job.value("id").toString(), QUrl::fromLocalFile(exported).toString()),
            QString());
        QCOMPARE(QImage(exported).size(), QSize(64, 64));
        QFile::remove(exported);
        qunsetenv("AISPRITESTUDIO_API_URL");
    }

    void failedImageDownloadEndsTheJob_data()
    {
        QTest::addColumn<QByteArray>("imageStatus");
        QTest::addColumn<QByteArray>("pollStatus");
        QTest::addColumn<int>("expectedRequests");
        QTest::newRow("image gone") << QByteArray("410 Gone") << QByteArray("200 OK") << 1;
        QTest::newRow("image server error")
            << QByteArray("500 Internal Server Error") << QByteArray("200 OK") << 20;
        QTest::newRow("key revoked while polling")
            << QByteArray("200 OK") << QByteArray("401 Unauthorized") << 1;
        QTest::newRow("status server error")
            << QByteArray("200 OK") << QByteArray("503 Service Unavailable") << 20;
    }

    void failedImageDownloadEndsTheJob()
    {
        QFETCH(QByteArray, imageStatus);
        QFETCH(QByteArray, pollStatus);
        QFETCH(int, expectedRequests);
        FakeApi api;
        api.imageStatus = imageStatus;
        api.pollStatus = pollStatus;
        qputenv("AISPRITESTUDIO_API_URL", api.url().toUtf8());
        qputenv("AISPRITESTUDIO_API_KEY", "test-key");
        AiSpriteStudio studio;
        studio.setPollInterval(20);
        QCOMPARE(studio.generate(QStringLiteral("seaweed"), QStringLiteral("oblique-objects"), 1), QString());
        QTRY_VERIFY_WITH_TIMEOUT(!studio.busy(), 15000);
        const QVariantMap job = studio.jobs().first().toMap();
        QCOMPARE(job.value("state").toString(), QStringLiteral("failed"));
        QVERIFY(!job.value("message").toString().isEmpty());
        QCOMPARE(imageStatus == "200 OK" ? api.polls.value(QStringLiteral("/api/v1/generations/job-1"))
                                         : api.imageRequests,
            expectedRequests);
        QCOMPARE(studio.generate(QStringLiteral("seaweed"), QStringLiteral("oblique-objects"), 1), QString());
        qunsetenv("AISPRITESTUDIO_API_URL");
    }

    void cancelTellsWhetherTheJobMayBeCharged_data()
    {
        QTest::addColumn<QByteArray>("submitStatus");
        QTest::addColumn<bool>("listening");
        QTest::addColumn<QString>("expectedMessage");
        const QString mayBeCharged = QStringLiteral("May still be charged.");
        const QString neverSent = QStringLiteral("Cancelled before sending.");
        QTest::newRow("connection lost") << QByteArray() << true << mayBeCharged;
        QTest::newRow("server error") << QByteArray("503 Service Unavailable") << true << mayBeCharged;
        QTest::newRow("too many requests") << QByteArray("429 Too Many Requests") << true << neverSent;
        QTest::newRow("server not reachable") << QByteArray() << false << neverSent;
    }

    void cancelTellsWhetherTheJobMayBeCharged()
    {
        QFETCH(QByteArray, submitStatus);
        QFETCH(bool, listening);
        QFETCH(QString, expectedMessage);
        FakeApi api;
        api.submitStatus = submitStatus;
        qputenv("AISPRITESTUDIO_API_URL", api.url().toUtf8());
        qputenv("AISPRITESTUDIO_API_KEY", "test-key");
        if (!listening) api.server.close();
        AiSpriteStudio studio;
        const auto job = [&studio] { return studio.jobs().first().toMap(); };
        connect(&studio, &AiSpriteStudio::jobsChanged, &studio, [&studio, job] {
            const QVariantMap current = job();
            if (current.value("state") == QStringLiteral("waiting")
                && !current.value("message").toString().isEmpty())
                studio.cancel(current.value("id").toString());
        });
        QCOMPARE(studio.generate(QStringLiteral("seaweed"), QStringLiteral("oblique-objects"), 1), QString());
        QTRY_COMPARE_WITH_TIMEOUT(job().value("state").toString(), QStringLiteral("cancelled"), 15000);
        QCOMPARE(job().value("message").toString(), expectedMessage);
        qunsetenv("AISPRITESTUDIO_API_URL");
    }

    void balanceIgnoresTheOrderOfSubmissionReplies()
    {
        FakeApi api;
        api.swapSubmissionReplies = true;
        qputenv("AISPRITESTUDIO_API_URL", api.url().toUtf8());
        qputenv("AISPRITESTUDIO_API_KEY", "test-key");
        AiSpriteStudio studio;
        studio.setPollInterval(20);
        QSignalSpy finished(&studio, &AiSpriteStudio::jobFinished);
        QCOMPARE(studio.generate(QStringLiteral("seaweed"), QStringLiteral("oblique-objects"), 2), QString());
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 2, 15000);
        QCOMPARE(studio.credits(), 60);
        qunsetenv("AISPRITESTUDIO_API_URL");
    }

    void exportOverTheHistoryFileKeepsTheImage()
    {
        FakeApi api;
        qputenv("AISPRITESTUDIO_API_URL", api.url().toUtf8());
        qputenv("AISPRITESTUDIO_API_KEY", "test-key");
        AiSpriteStudio studio;
        studio.setPollInterval(20);
        QCOMPARE(studio.generate(QStringLiteral("seaweed"), QStringLiteral("oblique-objects"), 1), QString());
        QTRY_VERIFY_WITH_TIMEOUT(!studio.busy(), 15000);
        const QVariantMap job = studio.jobs().first().toMap();
        const QString original = QUrl(job.value("image").toString()).toLocalFile();
        QVERIFY(QFile::exists(original));
        QCOMPARE(studio.exportResult(job.value("id").toString(), QUrl::fromLocalFile(original).toString()),
            QString());
        QCOMPARE(QImage(original).size(), QSize(64, 64));
        QVERIFY(!studio
                .exportResult(job.value("id").toString(),
                    QUrl::fromLocalFile(studio.historyFolder() + "/missing/out.png").toString())
                .isEmpty());
        QVERIFY(QFile::exists(original));
        qunsetenv("AISPRITESTUDIO_API_URL");
    }

    void cleanupTestCase() { QDir(AiSpriteStudio().historyFolder()).removeRecursively(); }
};

QTEST_MAIN(AiSpriteStudioTests)
#include "ai_sprite_studio_test.moc"
