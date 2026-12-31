#include "aispritestudio.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <algorithm>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincred.h>
#endif

namespace {

const QString kApiBase = QStringLiteral("https://aispritestudio.com/api/v1");
const QString kSettingsKey = QStringLiteral("aiSpriteStudio/apiKey");
const QString kGeminiSettingsKey = QStringLiteral("aiSpriteStudio/geminiApiKey");
const QString kHistoryFile = QStringLiteral("history.jsonl");
constexpr int kMaxFailedRequests = 20;
constexpr int kSubmissionsPerMinute = 10;
constexpr int kMaxSubmitAttempts = 3;
constexpr int kMaxOptions = 4;
constexpr int kMaxPromptLength = 2000;

#ifdef Q_OS_WIN
const wchar_t *kCredentialTarget = L"DewralMapEditor:AISpriteStudio";
const wchar_t *kGeminiCredentialTarget = L"DewralMapEditor:Gemini";
#endif

/** Tells whether a failed submission may still have reached the server and started a paid job. */
bool mayHaveBeenAccepted(const QNetworkReply *reply)
{
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status > 0) return status >= 500;
    switch (reply->error()) {
    case QNetworkReply::ConnectionRefusedError:
    case QNetworkReply::HostNotFoundError:
    case QNetworkReply::SslHandshakeFailedError: return false;
    default: return true;
    }
}

QString readStoredSecret(
#ifdef Q_OS_WIN
    const wchar_t *target,
#endif
    const QString &settingsKey)
{
#ifdef Q_OS_WIN
    Q_UNUSED(settingsKey);
    PCREDENTIALW credential = nullptr;
    if (!CredReadW(target, CRED_TYPE_GENERIC, 0, &credential)) return {};
    const QString key = QString::fromUtf8(
        reinterpret_cast<const char *>(credential->CredentialBlob), int(credential->CredentialBlobSize));
    CredFree(credential);
    return key.trimmed();
#else
    return QSettings().value(settingsKey).toString().trimmed();
#endif
}

bool writeStoredSecret(
#ifdef Q_OS_WIN
    const wchar_t *target,
#endif
    const QString &settingsKey, const QByteArray &secret, QString *errorOut)
{
#ifdef Q_OS_WIN
    Q_UNUSED(settingsKey);
    CREDENTIALW credential{};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = const_cast<LPWSTR>(target);
    credential.CredentialBlobSize = DWORD(secret.size());
    credential.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char *>(secret.constData()));
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    credential.UserName = const_cast<LPWSTR>(L"api-key");
    if (!CredWriteW(&credential, 0)) {
        if (errorOut) {
            *errorOut = QStringLiteral("Windows Credential Manager refused the key (error %1).")
                            .arg(GetLastError());
        }
        return false;
    }
#else
    Q_UNUSED(errorOut);
    QSettings().setValue(settingsKey, QString::fromUtf8(secret));
#endif
    return true;
}

void deleteStoredSecret(
#ifdef Q_OS_WIN
    const wchar_t *target,
#endif
    const QString &settingsKey)
{
#ifdef Q_OS_WIN
    Q_UNUSED(settingsKey);
    CredDeleteW(target, CRED_TYPE_GENERIC, 0);
#else
    QSettings().remove(settingsKey);
#endif
}

QString stateName(AiSpriteStudio::JobState state)
{
    switch (state) {
    case AiSpriteStudio::JobState::Waiting: return QStringLiteral("waiting");
    case AiSpriteStudio::JobState::Submitting: return QStringLiteral("submitting");
    case AiSpriteStudio::JobState::Queued: return QStringLiteral("queued");
    case AiSpriteStudio::JobState::Running: return QStringLiteral("running");
    case AiSpriteStudio::JobState::Downloading: return QStringLiteral("downloading");
    case AiSpriteStudio::JobState::Completed: return QStringLiteral("completed");
    case AiSpriteStudio::JobState::Failed: return QStringLiteral("failed");
    case AiSpriteStudio::JobState::Cancelled: return QStringLiteral("cancelled");
    }
    return {};
}

bool isFinished(AiSpriteStudio::JobState state)
{
    return state == AiSpriteStudio::JobState::Completed || state == AiSpriteStudio::JobState::Failed
        || state == AiSpriteStudio::JobState::Cancelled;
}

QString colorName(const QColor &color)
{
    const float lightness = color.lightnessF();
    const float saturation = color.hslSaturationF();
    if (saturation < 0.15f) {
        if (lightness < 0.2f) return QStringLiteral("black");
        if (lightness < 0.45f) return QStringLiteral("dark grey");
        if (lightness < 0.75f) return QStringLiteral("grey");
        if (lightness < 0.9f) return QStringLiteral("light grey");
        return QStringLiteral("white");
    }
    const int hue = color.hslHue();
    QString name;
    if (hue < 15 || hue >= 335)
        name = QStringLiteral("red");
    else if (hue < 40)
        name = lightness < 0.45f ? QStringLiteral("brown") : QStringLiteral("orange");
    else if (hue < 65)
        name = lightness < 0.4f || saturation < 0.45f ? QStringLiteral("olive") : QStringLiteral("yellow");
    else if (hue < 160)
        name = QStringLiteral("green");
    else if (hue < 200)
        name = QStringLiteral("teal");
    else if (hue < 255)
        name = QStringLiteral("blue");
    else if (hue < 290)
        name = QStringLiteral("purple");
    else
        name = QStringLiteral("pink");
    if (name == QLatin1String("brown") || name == QLatin1String("olive")) return name;
    if (lightness < 0.3f) return QStringLiteral("dark ") + name;
    if (lightness > 0.72f) return QStringLiteral("light ") + name;
    return name;
}

} // namespace

AiSpriteStudio::AiSpriteStudio(QObject *parent)
    : QObject(parent), m_network(new QNetworkAccessManager(this)), m_pump(new QTimer(this))
{
    m_pump->setInterval(1000);
    connect(m_pump, &QTimer::timeout, this, &AiSpriteStudio::pump);
}

const QList<AiSpriteStudio::Model> &AiSpriteStudio::modelList()
{
    // The REST API has no model list endpoint; sizes and prices are from the API documentation.
    static const QList<Model> models{
        {QStringLiteral("flat-2d-item"), QStringLiteral("Flat 2D item"), 32, 32, 12},
        {QStringLiteral("oblique-objects"), QStringLiteral("Oblique object"), 64, 64, 20},
        {QStringLiteral("walls"), QStringLiteral("Walls sheet"), 128, 128, 20},
        {QStringLiteral("grounds"), QStringLiteral("Grounds sheet"), 256, 256, 60},
        {QStringLiteral("creature-sheet"), QStringLiteral("Creature sheet"), 256, 192, 50},
    };
    return models;
}

const AiSpriteStudio::Model *AiSpriteStudio::findModel(const QString &id)
{
    for (const Model &model : modelList())
        if (model.id == id) return &model;
    return nullptr;
}

QString AiSpriteStudio::suggestModelFor(const QVariantMap &details)
{
    if (details.value(QStringLiteral("isGround")).toBool()) return QStringLiteral("grounds");
    if (details.value(QStringLiteral("isHorizontal")).toBool()
        || details.value(QStringLiteral("isVertical")).toBool())
        return QStringLiteral("walls");
    const int width = details.value(QStringLiteral("itemWidth"), 1).toInt();
    const int height = details.value(QStringLiteral("itemHeight"), 1).toInt();
    return width > 1 || height > 1 ? QStringLiteral("oblique-objects") : QStringLiteral("flat-2d-item");
}

QString AiSpriteStudio::describeColors(const QImage &image)
{
    if (image.isNull()) return {};
    const QImage pixels = image.convertToFormat(QImage::Format_ARGB32);
    QHash<QString, int> counts;
    int opaque = 0;
    for (int y = 0; y < pixels.height(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(pixels.constScanLine(y));
        for (int x = 0; x < pixels.width(); ++x) {
            if (qAlpha(line[x]) < 128) continue;
            ++counts[colorName(QColor::fromRgb(line[x]))];
            ++opaque;
        }
    }
    if (opaque == 0) return {};
    // Sprite outlines are mostly black; naming them would crowd out the colours that matter.
    if (counts.value(QStringLiteral("black")) * 2 < opaque) {
        opaque -= counts.value(QStringLiteral("black"));
        counts.remove(QStringLiteral("black"));
    }
    QList<QPair<int, QString>> ranked;
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) ranked.append({it.value(), it.key()});
    std::sort(ranked.begin(), ranked.end(), [](const auto &a, const auto &b) {
        return a.first != b.first ? a.first > b.first : a.second < b.second;
    });
    QStringList names;
    for (const auto &entry : ranked) {
        if (names.size() == 3 || entry.first * 100 < opaque * 12) break;
        names.append(entry.second);
    }
    return names.join(QStringLiteral(", "));
}

QImage AiSpriteStudio::fitImage(
    const QImage &source, int widthPx, int heightPx, const QString &mode, bool cleanAlpha)
{
    if (source.isNull() || widthPx < 1 || heightPx < 1) return {};
    QImage fitted = source.convertToFormat(QImage::Format_ARGB32);
    if (mode == QLatin1String("scale") && fitted.size() != QSize(widthPx, heightPx)) {
        fitted = fitted.scaled(widthPx, heightPx, Qt::IgnoreAspectRatio, Qt::FastTransformation);
    } else if (mode == QLatin1String("crop") && fitted.size() != QSize(widthPx, heightPx)) {
        QImage canvas(widthPx, heightPx, QImage::Format_ARGB32);
        canvas.fill(Qt::transparent);
        const int sourceX = qMax(0, (fitted.width() - widthPx) / 2);
        const int sourceY = qMax(0, (fitted.height() - heightPx) / 2);
        const int targetX = qMax(0, (widthPx - fitted.width()) / 2);
        const int targetY = qMax(0, (heightPx - fitted.height()) / 2);
        const int copyWidth = qMin(widthPx, fitted.width());
        const int copyHeight = qMin(heightPx, fitted.height());
        for (int y = 0; y < copyHeight; ++y) {
            const auto *from = reinterpret_cast<const QRgb *>(fitted.constScanLine(sourceY + y)) + sourceX;
            auto *to = reinterpret_cast<QRgb *>(canvas.scanLine(targetY + y)) + targetX;
            std::copy(from, from + copyWidth, to);
        }
        fitted = canvas;
    }
    if (cleanAlpha) {
        for (int y = 0; y < fitted.height(); ++y) {
            auto *line = reinterpret_cast<QRgb *>(fitted.scanLine(y));
            for (int x = 0; x < fitted.width(); ++x)
                line[x] = qAlpha(line[x]) < 128 ? qRgba(0, 0, 0, 0) : (line[x] | 0xff000000u);
        }
    }
    return fitted;
}

QString AiSpriteStudio::apiKey() const
{
    const QString fromEnvironment = qEnvironmentVariable("AISPRITESTUDIO_API_KEY").trimmed();
    return fromEnvironment.isEmpty() ? savedKey() : fromEnvironment;
}

QString AiSpriteStudio::keySource() const
{
    if (!qEnvironmentVariable("AISPRITESTUDIO_API_KEY").trimmed().isEmpty())
        return QStringLiteral("environment");
    return savedKey().isEmpty() ? QString() : QStringLiteral("saved");
}

QString AiSpriteStudio::keyStorage() const
{
#ifdef Q_OS_WIN
    return QStringLiteral("Windows Credential Manager");
#else
    return QStringLiteral("application settings");
#endif
}

QString AiSpriteStudio::savedKey() const
{
#ifdef Q_OS_WIN
    return readStoredSecret(kCredentialTarget, kSettingsKey);
#else
    return readStoredSecret(kSettingsKey);
#endif
}

bool AiSpriteStudio::saveApiKey(const QString &key)
{
    const QByteArray secret = key.trimmed().toUtf8();
    if (secret.isEmpty()) return false;
    QString error;
#ifdef Q_OS_WIN
    const bool ok = writeStoredSecret(kCredentialTarget, kSettingsKey, secret, &error);
#else
    const bool ok = writeStoredSecret(kSettingsKey, secret, &error);
#endif
    if (!ok) {
        m_accountError = error;
        emit accountChanged();
        return false;
    }
    emit keyChanged();
    refreshCredits();
    return true;
}

void AiSpriteStudio::forgetApiKey()
{
#ifdef Q_OS_WIN
    deleteStoredSecret(kCredentialTarget, kSettingsKey);
#else
    deleteStoredSecret(kSettingsKey);
#endif
    m_credits = -1;
    m_accountError.clear();
    emit keyChanged();
    emit accountChanged();
}

QString AiSpriteStudio::geminiApiKey() const
{
    const QString fromEnvironment = qEnvironmentVariable("GEMINI_API_KEY").trimmed();
    return fromEnvironment.isEmpty() ? savedGeminiKey() : fromEnvironment;
}

QString AiSpriteStudio::geminiKeySource() const
{
    if (!qEnvironmentVariable("GEMINI_API_KEY").trimmed().isEmpty())
        return QStringLiteral("environment");
    return savedGeminiKey().isEmpty() ? QString() : QStringLiteral("saved");
}

QString AiSpriteStudio::savedGeminiKey() const
{
#ifdef Q_OS_WIN
    return readStoredSecret(kGeminiCredentialTarget, kGeminiSettingsKey);
#else
    return readStoredSecret(kGeminiSettingsKey);
#endif
}

bool AiSpriteStudio::saveGeminiApiKey(const QString &key)
{
    const QByteArray secret = key.trimmed().toUtf8();
    if (secret.isEmpty()) return false;
    QString error;
#ifdef Q_OS_WIN
    const bool ok = writeStoredSecret(kGeminiCredentialTarget, kGeminiSettingsKey, secret, &error);
#else
    const bool ok = writeStoredSecret(kGeminiSettingsKey, secret, &error);
#endif
    if (!ok) {
        m_accountError = error;
        emit accountChanged();
        return false;
    }
    emit geminiKeyChanged();
    return true;
}

void AiSpriteStudio::forgetGeminiApiKey()
{
#ifdef Q_OS_WIN
    deleteStoredSecret(kGeminiCredentialTarget, kGeminiSettingsKey);
#else
    deleteStoredSecret(kGeminiSettingsKey);
#endif
    emit geminiKeyChanged();
}

QNetworkReply *AiSpriteStudio::send(
    const QString &method, const QString &path, const QByteArray &body, const QByteArray &idempotencyKey)
{
    const QString base = qEnvironmentVariable("AISPRITESTUDIO_API_URL", kApiBase);
    QNetworkRequest request(QUrl(base + path));
    request.setRawHeader("Authorization", "Bearer " + apiKey().toUtf8());
    request.setTransferTimeout(60000);
    if (!idempotencyKey.isEmpty()) request.setRawHeader("Idempotency-Key", idempotencyKey);
    if (method == QLatin1String("POST")) {
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        return m_network->post(request, body);
    }
    return m_network->get(request);
}

QString AiSpriteStudio::errorMessage(QNetworkReply *reply, const QByteArray &payload)
{
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QJsonObject error = QJsonDocument::fromJson(payload).object();
    const QString apiMessage = error.value(QStringLiteral("message")).toString();
    switch (status) {
    case 401: return QStringLiteral("The API key is missing, invalid or revoked.");
    case 402: return QStringLiteral("Not enough credits. Buy credits on aispritestudio.com.");
    case 429: return QStringLiteral("Too many requests; waiting before retrying.");
    default: break;
    }
    if (!apiMessage.isEmpty()) return apiMessage;
    return status > 0 ? QStringLiteral("HTTP %1: %2").arg(status).arg(reply->errorString())
                      : reply->errorString();
}

void AiSpriteStudio::refreshCredits()
{
    if (m_creditsReply) return;
    if (!configured()) {
        m_accountError = QStringLiteral("Add an API key first.");
        emit accountChanged();
        return;
    }
    m_accountError.clear();
    m_creditsReply = send(QStringLiteral("GET"), QStringLiteral("/credits"));
    emit accountChanged();
    connect(m_creditsReply, &QNetworkReply::finished, this, [this] {
        QNetworkReply *reply = m_creditsReply;
        m_creditsReply = nullptr;
        const QByteArray payload = reply->readAll();
        if (reply->error() == QNetworkReply::NoError) {
            m_credits = QJsonDocument::fromJson(payload)
                            .object()
                            .value(QStringLiteral("creditsRemaining"))
                            .toInt(-1);
            m_accountError = m_credits < 0 ? QStringLiteral("Unexpected credits response.") : QString();
        } else {
            m_credits = -1;
            m_accountError = errorMessage(reply, payload);
        }
        reply->deleteLater();
        emit accountChanged();
    });
}

QString AiSpriteStudio::colorWords(const QString &imageSource) const
{
    if (!m_imageResolver) return {};
    static const QString prefix = QStringLiteral("image://itempreview/");
    if (!imageSource.startsWith(prefix)) return {};
    return describeColors(m_imageResolver(imageSource.mid(prefix.size())));
}

QVariantList AiSpriteStudio::models() const
{
    QVariantList list;
    for (const Model &model : modelList()) {
        list.append(QVariantMap{{QStringLiteral("id"), model.id}, {QStringLiteral("label"), model.label},
            {QStringLiteral("width"), model.width}, {QStringLiteral("height"), model.height},
            {QStringLiteral("credits"), model.credits}});
    }
    return list;
}

QVariantList AiSpriteStudio::jobs() const
{
    QVariantList list;
    for (const Job &job : m_jobs) {
        list.append(
            QVariantMap{{QStringLiteral("id"), job.localId}, {QStringLiteral("remoteId"), job.remoteId},
                {QStringLiteral("modelId"), job.modelId}, {QStringLiteral("state"), stateName(job.state)},
                {QStringLiteral("progress"), job.progress}, {QStringLiteral("message"), job.message},
                {QStringLiteral("image"),
                    job.imagePath.isEmpty() ? QString() : QUrl::fromLocalFile(job.imagePath).toString()},
                {QStringLiteral("width"), job.imageSize.width()},
                {QStringLiteral("height"), job.imageSize.height()},
                {QStringLiteral("cancellable"),
                    job.state == JobState::Waiting || job.state == JobState::Queued}});
    }
    return list;
}

bool AiSpriteStudio::busy() const
{
    return std::any_of(m_jobs.cbegin(), m_jobs.cend(), [](const Job &job) { return !isFinished(job.state); });
}

QString AiSpriteStudio::historyFolder() const
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/ai-sprites");
}

QString AiSpriteStudio::generate(const QString &prompt, const QString &modelId, int count)
{
    const QString text = prompt.trimmed();
    if (!configured()) return QStringLiteral("Add an AI Sprite Studio API key first.");
    if (text.isEmpty()) return QStringLiteral("Describe what to draw.");
    if (text.size() > kMaxPromptLength)
        return QStringLiteral("The description is longer than 2000 characters.");
    const Model *model = findModel(modelId);
    if (!model) return QStringLiteral("Choose a model.");
    if (count < 1 || count > kMaxOptions) return QStringLiteral("Choose between 1 and 4 options.");
    if (busy()) return QStringLiteral("Wait until the current options finish.");

    m_jobs.clear();
    m_submittedBalance = -1;
    for (int index = 0; index < count; ++index) {
        Job job;
        job.localId = QString::number(m_nextJob++);
        job.idempotencyKey = QUuid::createUuid().toString(QUuid::WithoutBraces);
        job.modelId = model->id;
        job.prompt = text;
        job.credits = model->credits;
        job.created = QDateTime::currentDateTimeUtc();
        m_jobs.append(job);
    }
    emit jobsChanged();
    m_pump->start();
    pump();
    return {};
}

bool AiSpriteStudio::rateLimited() const
{
    const QDateTime now = QDateTime::currentDateTimeUtc();
    if (m_pausedUntil.isValid() && now < m_pausedUntil) return true;
    const int recent = int(std::count_if(m_submissions.cbegin(), m_submissions.cend(),
        [&now](const QDateTime &time) { return time.secsTo(now) < 60; }));
    return recent >= kSubmissionsPerMinute;
}

void AiSpriteStudio::handleRetryAfter(QNetworkReply *reply)
{
    const int seconds = qMax(1, reply->rawHeader("Retry-After").toInt());
    m_pausedUntil = QDateTime::currentDateTimeUtc().addSecs(seconds);
}

void AiSpriteStudio::pump()
{
    const QDateTime now = QDateTime::currentDateTimeUtc();
    while (!m_submissions.isEmpty() && m_submissions.first().secsTo(now) >= 60) m_submissions.removeFirst();
    for (Job &job : m_jobs) {
        if (m_inFlight.contains(job.localId)) continue;
        if (job.state == JobState::Waiting && !rateLimited())
            submit(job);
        else if ((job.state == JobState::Queued || job.state == JobState::Running)
            && (!job.nextPoll.isValid() || now >= job.nextPoll))
            poll(job);
    }
    if (!busy()) m_pump->stop();
}

AiSpriteStudio::Job *AiSpriteStudio::jobById(const QString &localId)
{
    for (Job &job : m_jobs)
        if (job.localId == localId) return &job;
    return nullptr;
}

void AiSpriteStudio::submit(Job &job)
{
    const QJsonObject body{{QStringLiteral("prompt"), job.prompt}, {QStringLiteral("modelId"), job.modelId}};
    job.state = JobState::Submitting;
    ++job.attempts;
    m_submissions.append(QDateTime::currentDateTimeUtc());
    m_inFlight.insert(job.localId);
    emit jobsChanged();
    QNetworkReply *reply = send(QStringLiteral("POST"), QStringLiteral("/generations"),
        QJsonDocument(body).toJson(QJsonDocument::Compact), job.idempotencyKey.toUtf8());
    const QString localId = job.localId;
    connect(reply, &QNetworkReply::finished, this, [this, reply, localId] {
        reply->deleteLater();
        m_inFlight.remove(localId);
        Job *job = jobById(localId);
        if (!job) return;
        const QByteArray payload = reply->readAll();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() == QNetworkReply::NoError) {
            const QJsonObject response = QJsonDocument::fromJson(payload).object();
            job->remoteId = response.value(QStringLiteral("jobId")).toString();
            job->state = JobState::Queued;
            job->nextPoll = QDateTime::currentDateTimeUtc().addMSecs(m_pollInterval);
            const int balance = response.value(QStringLiteral("creditsRemaining")).toInt(-1);
            if (balance >= 0) {
                m_submittedBalance = m_submittedBalance < 0 ? balance : qMin(m_submittedBalance, balance);
                m_credits = m_submittedBalance;
                emit accountChanged();
            }
            if (job->remoteId.isEmpty())
                finishJob(*job, JobState::Failed, QStringLiteral("No job id returned."));
            emit jobsChanged();
            return;
        }
        if (status == 429) handleRetryAfter(reply);
        job->maybeAccepted |= mayHaveBeenAccepted(reply);
        const bool retry = status == 429 || status >= 500 || status == 0;
        if (retry && job->attempts < kMaxSubmitAttempts) {
            job->state = JobState::Waiting;
            job->message = errorMessage(reply, payload);
            emit jobsChanged();
            return;
        }
        if (status == 401 || status == 402) {
            m_accountError = errorMessage(reply, payload);
            emit accountChanged();
        }
        finishJob(*job, JobState::Failed, errorMessage(reply, payload));
    });
}

void AiSpriteStudio::poll(Job &job)
{
    m_inFlight.insert(job.localId);
    QNetworkReply *reply = send(QStringLiteral("GET"), QStringLiteral("/generations/") + job.remoteId);
    const QString localId = job.localId;
    connect(reply, &QNetworkReply::finished, this, [this, reply, localId] {
        reply->deleteLater();
        m_inFlight.remove(localId);
        Job *job = jobById(localId);
        if (!job || isFinished(job->state)) return;
        const QByteArray payload = reply->readAll();
        job->nextPoll = QDateTime::currentDateTimeUtc().addMSecs(m_pollInterval);
        if (reply->error() != QNetworkReply::NoError) {
            retryOrFail(*job, reply, payload);
            return;
        }
        const QJsonObject response = QJsonDocument::fromJson(payload).object();
        const QString status = response.value(QStringLiteral("status")).toString();
        const double progress = response.value(QStringLiteral("progress")).toDouble(-1);
        if (progress >= 0) job->progress = qBound(0, int(progress <= 1.0 ? progress * 100 : progress), 100);
        if (status == QLatin1String("completed")) {
            download(*job);
        } else if (status == QLatin1String("failed")) {
            const QString message = response.value(QStringLiteral("message")).toString();
            finishJob(*job, JobState::Failed,
                message.isEmpty() ? QStringLiteral("Generation failed; the credits are refunded.") : message);
        } else if (status == QLatin1String("cancelled")) {
            finishJob(*job, JobState::Cancelled, QStringLiteral("Cancelled; the credits are refunded."));
        } else {
            if (job->failedRequests > 0) {
                job->failedRequests = 0;
                job->message.clear();
            }
            job->state = status == QLatin1String("processing") || status == QLatin1String("running")
                ? JobState::Running
                : JobState::Queued;
            emit jobsChanged();
        }
    });
}

void AiSpriteStudio::download(Job &job)
{
    job.state = JobState::Downloading;
    m_inFlight.insert(job.localId);
    emit jobsChanged();
    QNetworkReply *reply
        = send(QStringLiteral("GET"), QStringLiteral("/generations/%1/image").arg(job.remoteId));
    const QString localId = job.localId;
    connect(reply, &QNetworkReply::finished, this, [this, reply, localId] {
        reply->deleteLater();
        m_inFlight.remove(localId);
        Job *job = jobById(localId);
        if (!job || isFinished(job->state)) return;
        const QByteArray payload = reply->readAll();
        QImage image;
        if (reply->error() != QNetworkReply::NoError || !image.loadFromData(payload, "PNG")) {
            job->state = JobState::Running;
            retryOrFail(*job, reply, payload);
            return;
        }
        QDir().mkpath(historyFolder());
        const QString path = historyFolder() + QLatin1Char('/') + job->remoteId + QStringLiteral(".png");
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(payload) != payload.size()) {
            finishJob(
                *job, JobState::Failed, QStringLiteral("Cannot save %1").arg(QDir::toNativeSeparators(path)));
            return;
        }
        file.close();
        job->imagePath = path;
        job->imageSize = image.size();
        job->progress = 100;
        finishJob(
            *job, JobState::Completed, QStringLiteral("%1×%2 PNG").arg(image.width()).arg(image.height()));
    });
}

void AiSpriteStudio::retryOrFail(Job &job, QNetworkReply *reply, const QByteArray &payload)
{
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString message = reply->error() == QNetworkReply::NoError
        ? QStringLiteral("The server did not return a PNG image.")
        : errorMessage(reply, payload);
    if (status == 429) handleRetryAfter(reply);
    if (status == 401) {
        m_accountError = message;
        emit accountChanged();
    }
    const bool permanent = status >= 400 && status < 500 && status != 408 && status != 429;
    if (permanent || ++job.failedRequests >= kMaxFailedRequests) {
        finishJob(job, JobState::Failed, message);
        return;
    }
    job.nextPoll = QDateTime::currentDateTimeUtc().addMSecs(m_pollInterval);
    if (status == 429) job.nextPoll = qMax(job.nextPoll, m_pausedUntil);
    job.message = message;
    emit jobsChanged();
}

void AiSpriteStudio::setPollInterval(int milliseconds)
{
    m_pollInterval = qMax(1, milliseconds);
    m_pump->setInterval(qMin(1000, m_pollInterval));
}

void AiSpriteStudio::finishJob(Job &job, JobState state, const QString &message)
{
    job.state = state;
    job.message = message;
    appendHistory(job);
    emit jobsChanged();
    emit jobFinished(job.localId, state == JobState::Completed);
}

void AiSpriteStudio::cancel(const QString &localId)
{
    Job *job = jobById(localId);
    if (!job) return;
    if (job->state == JobState::Waiting) {
        job->state = JobState::Cancelled;
        job->message = job->maybeAccepted ? QStringLiteral("May still be charged.")
                                          : QStringLiteral("Cancelled before sending.");
        emit jobsChanged();
        return;
    }
    if (job->state != JobState::Queued || job->remoteId.isEmpty()) return;
    QNetworkReply *reply
        = send(QStringLiteral("POST"), QStringLiteral("/generations/%1/cancel").arg(job->remoteId));
    connect(reply, &QNetworkReply::finished, this, [this, reply, localId] {
        reply->deleteLater();
        Job *job = jobById(localId);
        if (!job || isFinished(job->state)) return;
        const QByteArray payload = reply->readAll();
        if (reply->error() == QNetworkReply::NoError)
            finishJob(*job, JobState::Cancelled, QStringLiteral("Cancelled; the credits are refunded."));
        else
            job->message = QStringLiteral("Already running; it can no longer be cancelled.");
        emit jobsChanged();
    });
}

void AiSpriteStudio::clearFinished()
{
    const auto removed = m_jobs.removeIf([](const Job &job) { return isFinished(job.state); });
    if (removed) emit jobsChanged();
}

QString AiSpriteStudio::prepareImport(
    const QString &localId, int widthPx, int heightPx, const QString &mode, bool cleanAlpha)
{
    const Job *job = jobById(localId);
    if (!job || job->imagePath.isEmpty()) return {};
    const QImage fitted = fitImage(QImage(job->imagePath), widthPx, heightPx, mode, cleanAlpha);
    if (fitted.isNull()) return {};
    const QString path = historyFolder()
        + QStringLiteral("/%1-%2-%3x%4.png")
              .arg(job->remoteId, mode)
              .arg(fitted.width())
              .arg(fitted.height());
    return fitted.save(path, "PNG") ? QUrl::fromLocalFile(path).toString() : QString();
}

void AiSpriteStudio::appendHistory(const Job &job) const
{
    if (job.remoteId.isEmpty()) return;
    QDir().mkpath(historyFolder());
    QFile file(historyFolder() + QLatin1Char('/') + kHistoryFile);
    if (!file.open(QIODevice::Append | QIODevice::Text)) return;
    const QJsonObject entry{{QStringLiteral("time"), job.created.toString(Qt::ISODate)},
        {QStringLiteral("jobId"), job.remoteId}, {QStringLiteral("modelId"), job.modelId},
        {QStringLiteral("prompt"), job.prompt}, {QStringLiteral("credits"), job.credits},
        {QStringLiteral("state"), stateName(job.state)}, {QStringLiteral("file"), job.imagePath}};
    file.write(QJsonDocument(entry).toJson(QJsonDocument::Compact) + '\n');
}

QVariantList AiSpriteStudio::recentHistory(int limit) const
{
    QFile file(historyFolder() + QLatin1Char('/') + kHistoryFile);
    if (limit < 1 || !file.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    const QList<QByteArray> lines = file.readAll().split('\n');
    QVariantList entries;
    for (auto it = lines.crbegin(); it != lines.crend() && entries.size() < limit; ++it) {
        const QJsonObject entry = QJsonDocument::fromJson(*it).object();
        const QString path = entry.value(QStringLiteral("file")).toString();
        if (entry.value(QStringLiteral("state")).toString() != QLatin1String("completed")
            || !QFile::exists(path))
            continue;
        QVariantMap map = entry.toVariantMap();
        map.insert(QStringLiteral("image"), QUrl::fromLocalFile(path).toString());
        entries.append(map);
    }
    return entries;
}

QString AiSpriteStudio::exportResult(const QString &localId, const QString &fileUrl)
{
    const Job *job = jobById(localId);
    if (!job || job->imagePath.isEmpty()) return QStringLiteral("Choose a finished option first.");
    const QUrl url(fileUrl);
    const QString target = url.isLocalFile() ? url.toLocalFile() : fileUrl;
    QFile source(job->imagePath);
    if (!source.open(QIODevice::ReadOnly))
        return QStringLiteral("Cannot read %1").arg(QDir::toNativeSeparators(job->imagePath));
    const QByteArray png = source.readAll();
    source.close();
    // Written atomically, so a failed export or one over the history file itself keeps the existing image.
    QSaveFile output(target);
    const bool ok = !png.isEmpty() && output.open(QIODevice::WriteOnly) && output.write(png) == png.size()
        && output.commit();
    return ok ? QString() : QStringLiteral("Cannot write %1").arg(QDir::toNativeSeparators(target));
}
