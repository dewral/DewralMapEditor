#ifndef AISPRITESTUDIO_H
#define AISPRITESTUDIO_H

#include <QDateTime>
#include <QImage>
#include <QList>
#include <QObject>
#include <QSet>
#include <QSize>
#include <QString>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

/**
 * Client for the AI Sprite Studio REST API (https://aispritestudio.com/docs/).
 *
 * The service accepts a text prompt only and returns one PNG per generation, so
 * "options" in the dialog are separate generations. Jobs keep running when the
 * dialog closes; finished images and a JSON line per job are kept in
 * historyFolder() so paid results are never lost.
 *
 * The AI Sprite Studio API key comes from AISPRITESTUDIO_API_KEY when set, otherwise from the key
 * saved with saveApiKey() (Windows Credential Manager; QSettings elsewhere).
 * The optional Gemini API key comes from GEMINI_API_KEY when set, otherwise from saveGeminiApiKey().
 * AISPRITESTUDIO_API_URL replaces the API base URL, for tests against a local server.
 */
class AiSpriteStudio : public QObject {
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(bool configured READ configured NOTIFY keyChanged)
    Q_PROPERTY(QString keySource READ keySource NOTIFY keyChanged)
    Q_PROPERTY(bool geminiConfigured READ geminiConfigured NOTIFY geminiKeyChanged)
    Q_PROPERTY(QString geminiKeySource READ geminiKeySource NOTIFY geminiKeyChanged)
    Q_PROPERTY(QString keyStorage READ keyStorage CONSTANT)
    Q_PROPERTY(int credits READ credits NOTIFY accountChanged)
    Q_PROPERTY(bool checkingAccount READ checkingAccount NOTIFY accountChanged)
    Q_PROPERTY(QString accountError READ accountError NOTIFY accountChanged)
    Q_PROPERTY(QVariantList models READ models CONSTANT)
    Q_PROPERTY(QVariantList jobs READ jobs NOTIFY jobsChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY jobsChanged)
    Q_PROPERTY(QString historyFolder READ historyFolder CONSTANT)

public:
    struct Model {
        QString id;
        QString label;
        int width;
        int height;
        int credits;
    };

    enum class JobState { Waiting, Submitting, Queued, Running, Downloading, Completed, Failed, Cancelled };

    struct Job {
        QString localId;
        QString remoteId;
        QString idempotencyKey;
        QString modelId;
        QString prompt;
        JobState state = JobState::Waiting;
        int progress = 0;
        int attempts = 0;
        int credits = 0;
        /** Consecutive failed status or image requests; the job fails after kMaxFailedRequests. */
        int failedRequests = 0;
        /** A submission failed in a way that leaves open whether the server started a paid job. */
        bool maybeAccepted = false;
        QString message;
        QString imagePath;
        QSize imageSize;
        QDateTime created;
        QDateTime nextPoll;
    };

    using ImageResolver = std::function<QImage(const QString &id)>;

    explicit AiSpriteStudio(QObject *parent = nullptr);

    static const QList<Model> &modelList();
    static const Model *findModel(const QString &id);
    /** Model id for an object: ground → grounds, wall → walls, larger than 1×1 → oblique, else flat item. */
    static QString suggestModelFor(const QVariantMap &details);
    /** Two or three plain colour words for the dominant opaque colours of an image. */
    static QString describeColors(const QImage &image);
    /**
     * Fits a generated image into widthPx×heightPx: "keep" leaves it, "scale" resizes with
     * nearest-neighbour, "crop" takes the centre. cleanAlpha makes every pixel fully opaque or
     * fully transparent, as classic sprites expect.
     */
    static QImage fitImage(
        const QImage &source, int widthPx, int heightPx, const QString &mode, bool cleanAlpha);

    bool configured() const { return !apiKey().isEmpty(); }

    QString keySource() const;

    bool geminiConfigured() const { return !geminiApiKey().isEmpty(); }

    QString geminiKeySource() const;
    QString keyStorage() const;

    int credits() const { return m_credits; }

    bool checkingAccount() const { return m_creditsReply != nullptr; }

    QString accountError() const { return m_accountError; }

    QVariantList models() const;
    QVariantList jobs() const;
    bool busy() const;
    QString historyFolder() const;

    /** Time between status requests of one job, 3 s by default; the tests shorten it. */
    void setPollInterval(int milliseconds);

    void setImageResolver(ImageResolver resolver) { m_imageResolver = std::move(resolver); }

    Q_INVOKABLE bool saveApiKey(const QString &key);
    Q_INVOKABLE void forgetApiKey();
    Q_INVOKABLE bool saveGeminiApiKey(const QString &key);
    Q_INVOKABLE void forgetGeminiApiKey();
    Q_INVOKABLE void refreshCredits();

    Q_INVOKABLE QString suggestModel(const QVariantMap &details) const { return suggestModelFor(details); }

    /** Colour words for an image://itempreview source of the object editor. */
    Q_INVOKABLE QString colorWords(const QString &imageSource) const;
    /** Queues count generations; returns an empty string or a user-visible error. */
    Q_INVOKABLE QString generate(const QString &prompt, const QString &modelId, int count);
    Q_INVOKABLE void cancel(const QString &localId);
    Q_INVOKABLE void clearFinished();
    /** Writes the fitted image of a completed job and returns its file URL, or an empty string. */
    Q_INVOKABLE QString prepareImport(
        const QString &localId, int widthPx, int heightPx, const QString &mode, bool cleanAlpha);
    Q_INVOKABLE QVariantList recentHistory(int limit) const;
    /** Copies the original PNG of a completed job to fileUrl; returns an empty string or an error. */
    Q_INVOKABLE QString exportResult(const QString &localId, const QString &fileUrl);

signals:
    void keyChanged();
    void geminiKeyChanged();
    void accountChanged();
    void jobsChanged();
    void jobFinished(const QString &localId, bool success);

private:
    QString apiKey() const;
    QString savedKey() const;
    QString geminiApiKey() const;
    QString savedGeminiKey() const;
    QNetworkReply *send(const QString &method, const QString &path, const QByteArray &body = {},
        const QByteArray &idempotencyKey = {});
    void pump();
    void submit(Job &job);
    void poll(Job &job);
    void download(Job &job);
    /**
     * Schedules another try after a failed status or image request, or fails the job when the error
     * is permanent or has repeated kMaxFailedRequests times, so it cannot block new generations.
     */
    void retryOrFail(Job &job, QNetworkReply *reply, const QByteArray &payload);
    void finishJob(Job &job, JobState state, const QString &message);
    Job *jobById(const QString &localId);
    bool rateLimited() const;
    void handleRetryAfter(QNetworkReply *reply);
    void appendHistory(const Job &job) const;
    static QString errorMessage(QNetworkReply *reply, const QByteArray &payload);

    QNetworkAccessManager *m_network = nullptr;
    QTimer *m_pump = nullptr;
    QNetworkReply *m_creditsReply = nullptr;
    QList<Job> m_jobs;
    QList<QDateTime> m_submissions;
    QSet<QString> m_inFlight;
    QDateTime m_pausedUntil;
    QString m_accountError;
    int m_credits = -1;
    /** Lowest balance reported by the current submissions, as their replies can arrive out of order; -1 before any. */
    int m_submittedBalance = -1;
    int m_pollInterval = 3000;
    int m_nextJob = 1;
    ImageResolver m_imageResolver;
};

#endif
