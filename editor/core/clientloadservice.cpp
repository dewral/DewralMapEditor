#include "clientloadservice.h"
#include "appearancesreader.h"
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include "backend.h"
#include "dmedatadir.h"
#include "mapview.h"
#include <QDir>
#include <QUuid>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>
#include <exception>
#include <stdexcept>
#include <utility>

struct ClientPreparedState {
    QString key, datPath, sprPath, otbPath, fingerprint, error;
    QString metadataName, spritesName;
    bool otfiFound = false;
    int version = 0;
    bool extended = false, alpha = false, durations = false, groups = false;
    bool cached = false;
    QVariantMap report, configuration;

    struct DatReaderState {
        decltype(std::declval<DatReader>().m_items) m_items;
        decltype(std::declval<DatReader>().m_effects) m_effects;
        decltype(std::declval<DatReader>().m_missiles) m_missiles;
        decltype(std::declval<DatReader>().m_outfits) m_outfits;
        decltype(std::declval<DatReader>().m_clientVersion) m_clientVersion;
        decltype(std::declval<DatReader>().m_otfiActive) m_otfiActive;
        decltype(std::declval<DatReader>().m_otfiExtended) m_otfiExtended;
        decltype(std::declval<DatReader>().m_otfiFrameDurations) m_otfiFrameDurations;
        decltype(std::declval<DatReader>().m_otfiFrameGroups) m_otfiFrameGroups;
        decltype(std::declval<DatReader>().m_sourceFilePath) m_sourceFilePath;
        decltype(std::declval<DatReader>().m_signature) m_signature;
        decltype(std::declval<DatReader>().m_maxItemId) m_maxItemId;
        bool m_appearanceClient = false;
        decltype(std::declval<DatReader>().m_loaded) m_loaded;
        decltype(std::declval<DatReader>().m_errorString) m_errorString;
    } dat;

    struct OtbReaderState {
        decltype(std::declval<OtbReader>().m_items) m_items;
        decltype(std::declval<OtbReader>().m_serverIdToRow) m_serverIdToRow;
        decltype(std::declval<OtbReader>().m_clientIdToRow) m_clientIdToRow;
        decltype(std::declval<OtbReader>().m_majorVersion) m_majorVersion;
        decltype(std::declval<OtbReader>().m_minorVersion) m_minorVersion;
        decltype(std::declval<OtbReader>().m_buildNumber) m_buildNumber;
        bool m_appearanceItems = false;
        decltype(std::declval<OtbReader>().m_loaded) m_loaded;
        decltype(std::declval<OtbReader>().m_errorString) m_errorString;
    } otb;

    struct SprReaderState {
        decltype(std::declval<SprReader>().m_offsets) m_offsets;
        decltype(std::declval<SprReader>().m_appearance) m_appearance;
        decltype(std::declval<SprReader>().m_signature) m_signature;
        decltype(std::declval<SprReader>().m_spriteCount) m_spriteCount;
        decltype(std::declval<SprReader>().m_extended) m_extended;
        decltype(std::declval<SprReader>().m_useAlpha) m_useAlpha;
        decltype(std::declval<SprReader>().m_fileSize) m_fileSize;
        decltype(std::declval<SprReader>().m_itemImageState) m_itemImageState;
        decltype(std::declval<SprReader>().m_visibleItemImages) m_visibleItemImages;
        decltype(std::declval<SprReader>().m_loaded) m_loaded;
        decltype(std::declval<SprReader>().m_errorString) m_errorString;
    } spr;

    struct TilesetStoreState {
        decltype(std::declval<TilesetStore>().m_path) m_path;
        decltype(std::declval<TilesetStore>().m_unreadableFileError) m_unreadableFileError;
        decltype(std::declval<TilesetStore>().m_names) m_names;
        decltype(std::declval<TilesetStore>().m_items) m_items;
        decltype(std::declval<TilesetStore>().m_collectionMonsters) m_collectionMonsters;
        decltype(std::declval<TilesetStore>().m_rawOthers) m_rawOthers;
        decltype(std::declval<TilesetStore>().m_rawOtherIds) m_rawOtherIds;
        decltype(std::declval<TilesetStore>().m_errorString) m_errorString;
    } tiles;

    struct BrushStoreState {
        decltype(std::declval<BrushStore>().m_groundByServerId) m_groundByServerId;
        decltype(std::declval<BrushStore>().m_doodadByServerId) m_doodadByServerId;
        decltype(std::declval<BrushStore>().m_borders) m_borders;
        decltype(std::declval<BrushStore>().m_grounds) m_grounds;
        decltype(std::declval<BrushStore>().m_borderItemIds) m_borderItemIds;
        decltype(std::declval<BrushStore>().m_optionalBorderItemIds) m_optionalBorderItemIds;
        decltype(std::declval<BrushStore>().m_borderBrushAliases) m_borderBrushAliases;
        decltype(std::declval<BrushStore>().m_walls) m_walls;
        decltype(std::declval<BrushStore>().m_wallByServerId) m_wallByServerId;
        decltype(std::declval<BrushStore>().m_wallAlignByServerId) m_wallAlignByServerId;
        decltype(std::declval<BrushStore>().m_doors) m_doors;
        decltype(std::declval<BrushStore>().m_doodads) m_doodads;
        decltype(std::declval<BrushStore>().m_doodadMembersByServerId) m_doodadMembersByServerId;
        decltype(std::declval<BrushStore>().m_prefabs) m_prefabs;
        decltype(std::declval<BrushStore>().m_prefabPalettes) m_prefabPalettes;
        decltype(std::declval<BrushStore>().m_carpets) m_carpets;
        decltype(std::declval<BrushStore>().m_carpetByServerId) m_carpetByServerId;
        decltype(std::declval<BrushStore>().m_tables) m_tables;
        decltype(std::declval<BrushStore>().m_tableByServerId) m_tableByServerId;
        decltype(std::declval<BrushStore>().m_rawRoot) m_rawRoot;
        decltype(std::declval<BrushStore>().m_path) m_path;
        decltype(std::declval<BrushStore>().m_unreadableFileError) m_unreadableFileError;
    } brushes;

    struct CreatureStoreState {
        decltype(std::declval<CreatureStore>().m_creatures) m_creatures;
        decltype(std::declval<CreatureStore>().m_path) m_path;
        decltype(std::declval<CreatureStore>().m_unreadableFileError) m_unreadableFileError;
        decltype(std::declval<CreatureStore>().m_errorString) m_errorString;
    } creatures;

    struct ItemsXmlReaderState {
        decltype(std::declval<ItemsXmlReader>().m_items) m_items;
    } xml;
};

ClientLoadService::ClientLoadService(Backend *backend) : QObject(backend), m_backend(backend)
{
    m_progressTimer.setInterval(16);
    connect(&m_progressTimer, &QTimer::timeout, this, &ClientLoadService::progressChanged);
}

ClientLoadService::~ClientLoadService()
{
    if (m_job) m_job->cancelled.store(true);
}

void ClientLoadService::setMapView(MapView *view)
{
    m_view = view;
}

void ClientLoadService::attachViewport(QObject *view)
{
    m_view = qobject_cast<MapView *>(view);
}

int ClientLoadService::progress() const
{
    return m_job ? m_job->progress.load() : 0;
}

QString ClientLoadService::stage() const
{
    static const QStringList stages{QStringLiteral("Resolving client files..."),
        QStringLiteral("Loading item definitions..."), QStringLiteral("Loading sprite index..."),
        QStringLiteral("Loading server items..."), QStringLiteral("Preparing palette sprites..."),
        QStringLiteral("Loading editor definitions..."), QStringLiteral("Publishing client data...")};
    return stages.value(m_job ? m_job->stage.load() : 0);
}

QString ClientLoadService::fingerprint(const QString &dat, const QString &spr, const QString &otb,
    int version, bool extended, bool alpha, bool durations, bool groups)
{
    QString key
        = QStringLiteral("%1/%2/%3/%4/%5").arg(version).arg(extended).arg(alpha).arg(durations).arg(groups);
    for (const auto &path : {dat, spr, otb}) {
        QFileInfo info(path);
        key += QStringLiteral("|%1:%2:%3")
                   .arg(info.canonicalFilePath())
                   .arg(info.size())
                   .arg(info.lastModified().toMSecsSinceEpoch());
    }
    return key;
}

void ClientLoadService::cancel()
{
    if (!m_busy) return;
    const auto id = m_generation;
    if (m_job) m_job->cancelled.store(true);
    m_busy = false;
    ++m_generation;
    m_progressTimer.stop();
    emit progressChanged();
    emit finished(id, QString(), QString(), false, QStringLiteral("Client loading cancelled."));
}

namespace {
QString fileStamp(const QString &path)
{
    if (path.isEmpty()) return {};
    const QFileInfo info(path);
    return info.absoluteFilePath() + ":" + QString::number(info.size()) + ":"
        + QString::number(info.lastModified().toMSecsSinceEpoch());
}

QVariantMap resolveClient(const QVariantMap &profile)
{
    const QString folder = profile.value("folder").toString();
    const int version = profile.value("version").toInt();
    const QDir directory(folder);
    const QVariantMap overrides = profile.value("files").toMap();
    QVariantMap paths, errors;
    const auto find = [&](const QString &key, const QString &preferred, bool required) {
        const QString choice = overrides.value(key).toString();
        if (choice == "-") {
            if (required) errors[key] = "Required file disabled";
            return QString();
        }
        if (!choice.isEmpty()) return QFileInfo(choice).absoluteFilePath();
        if (folder.isEmpty()) {
            if (required) errors[key] = "Choose a file or client folder";
            return QString();
        }
        if (directory.exists(preferred)) return directory.absoluteFilePath(preferred);
        const auto matches = directory.entryList({"*." + key}, QDir::Files, QDir::Name);
        if (matches.size() == 1) return directory.absoluteFilePath(matches.first());
        if (matches.size() > 1)
            errors[key] = "Several files found; choose one explicitly";
        else if (required)
            errors[key] = "File not found";
        return QString();
    };
    // Tibia 13+/15.x: catalog-content.json + appearances + LZMA sprite sheets,
    // either in the chosen folder or in its "assets" subfolder. There is no
    // Tibia.dat/Tibia.spr/items.otb; Canary maps store client ids directly.
    const bool canary = profile.value("canary", version == 1511).toBool();
    QString catalog = canary ? overrides.value("catalog").toString() : QString();
    if (canary && catalog.isEmpty() && !folder.isEmpty()) {
        for (const QString &candidate :
            {directory.filePath("catalog-content.json"), directory.filePath("assets/catalog-content.json")})
            if (QFileInfo(candidate).isFile()) {
                catalog = QFileInfo(candidate).absoluteFilePath();
                break;
            }
    }
    if (canary && catalog.isEmpty())
        return {{"success", false}, {"appearance", true},
            {"paths", QVariantMap{{"catalog", QString()}, {"xml", QString()}}}, {"flags", QVariantMap{}},
            {"fingerprint", QString()}, {"validated", false},
            {"errors",
                QVariantMap{{"catalog", "Choose a Canary assets folder containing catalog-content.json"}}}};
    if (!catalog.isEmpty()) {
        paths["catalog"] = catalog;
        paths["dat"] = catalog;
        paths["spr"] = catalog;
        paths["otb"] = QString();
        paths["xml"] = find("xml", "items.xml", false);
        if (paths.value("xml").toString().isEmpty()) {
            const QString assetsXml = QDir(QFileInfo(catalog).absolutePath()).filePath("items.xml");
            const auto resource = profile.value("resourceKey").toString();
            const QString customXml = QDir(dmeDataDir()).filePath(resource + "/items.xml");
            const QString baseXml = QDir(dmeDataDir()).filePath(QString::number(version) + "/items.xml");
            if (QFileInfo::exists(assetsXml))
                paths["xml"] = assetsXml;
            else if (!resource.isEmpty() && QFileInfo::exists(customXml))
                paths["xml"] = customXml;
            else if (QFileInfo::exists(baseXml))
                paths["xml"] = baseXml;
        }
        for (auto it = paths.cbegin(); it != paths.cend(); ++it) {
            const QString path = it.value().toString();
            if (!path.isEmpty() && (!QFileInfo(path).isFile() || !QFileInfo(path).isReadable()))
                errors[it.key()] = "File missing or unreadable";
        }
        if (version <= 0) errors["version"] = "Choose a client version";
        const QVariantMap flags{{"extended", true}, {"alpha", true}, {"durations", true}, {"groups", true}};
        QString fingerprint
            = QString::number(version) + ":appearances:" + profile.value("resourceKey").toString();
        QFile catalogFile(catalog);
        if (catalogFile.open(QIODevice::ReadOnly)) {
            const QDir assets(QFileInfo(catalog).absolutePath());
            const auto entries = QJsonDocument::fromJson(catalogFile.readAll()).array();
            for (const auto &entry : entries) {
                const auto object = entry.toObject();
                const auto type = object.value("type").toString();
                if (type == "appearances" || type == "sprite")
                    fingerprint += "|" + fileStamp(assets.filePath(object.value("file").toString()));
            }
        }
        for (auto it = paths.cbegin(); it != paths.cend(); ++it)
            fingerprint += "|" + fileStamp(it.value().toString());
        return {{"success", errors.isEmpty()}, {"paths", paths}, {"errors", errors}, {"flags", flags},
            {"hasOtfi", false}, {"appearance", true}, {"fingerprint", fingerprint}, {"validated", false}};
    }
    paths["otfi"] = find("otfi", "Tibia.otfi", false);
    OtfiReader otfi;
    bool hasOtfi = false;
    if (!paths.value("otfi").toString().isEmpty()) {
        hasOtfi = otfi.loadFile(paths.value("otfi").toString());
        if (!hasOtfi) errors["otfi"] = "Cannot read OTFI";
    }
    const QDir otfiDir(QFileInfo(paths.value("otfi").toString()).absolutePath());
    for (const QString &key : {QString("dat"), QString("spr")}) {
        if (overrides.value(key).toString().isEmpty() && hasOtfi)
            paths[key] = otfiDir.filePath(key == "dat" ? otfi.metadataFile() : otfi.spritesFile());
        else
            paths[key] = find(key, key == "dat" ? "Tibia.dat" : "Tibia.spr", true);
    }
    paths["otb"] = find("otb", "items.otb", true);
    paths["xml"] = find("xml", "items.xml", false);
    if (paths.value("xml").toString().isEmpty() && overrides.value("xml").toString().isEmpty()
        && !errors.contains("xml")) {
        const auto resource = profile.value("resourceKey").toString();
        const QString customXml = QDir(dmeDataDir()).filePath(resource + "/items.xml");
        const QString baseXml = QDir(dmeDataDir()).filePath(QString::number(version) + "/items.xml");
        if (!resource.isEmpty() && QFileInfo::exists(customXml))
            paths["xml"] = customXml;
        else if (QFileInfo::exists(baseXml))
            paths["xml"] = baseXml;
    }
    for (auto it = paths.cbegin(); it != paths.cend(); ++it) {
        const QString path = it.value().toString();
        if (!path.isEmpty() && (!QFileInfo(path).isFile() || !QFileInfo(path).isReadable()))
            errors[it.key()] = "File missing or unreadable";
    }
    if (version <= 0) errors["version"] = "Choose a client version";
    QVariantMap flags{{"extended", hasOtfi ? otfi.extended() : version >= 960},
        {"alpha", hasOtfi && otfi.transparency()}, {"durations", hasOtfi && otfi.frameDurations()},
        {"groups", hasOtfi && otfi.frameGroups()}};
    const auto manualFlags = profile.value("flags").toMap();
    for (auto it = manualFlags.cbegin(); it != manualFlags.cend(); ++it)
        if (!it.value().isNull()) flags[it.key()] = it.value().toBool();
    QString fingerprint = QString::number(version) + ":" + profile.value("resourceKey").toString();
    for (auto it = paths.cbegin(); it != paths.cend(); ++it)
        fingerprint += "|" + fileStamp(it.value().toString());
    for (auto it = flags.cbegin(); it != flags.cend(); ++it)
        fingerprint += "|" + it.key() + ":" + it.value().toString();
    return {{"success", errors.isEmpty()}, {"paths", paths}, {"errors", errors}, {"flags", flags},
        {"hasOtfi", hasOtfi}, {"fingerprint", fingerprint}, {"validated", false}};
}
}

QString ClientLoadService::newProfileId() const
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QVariantMap ClientLoadService::resolveProfile(const QVariantMap &profile) const
{
    return resolveClient(profile);
}

quint64 ClientLoadService::validateProfile(const QVariantMap &profile)
{
    const quint64 id = ++m_validationGeneration;
    auto *watcher = new QFutureWatcher<std::shared_ptr<ClientPreparedState>>(this);
    connect(
        watcher, &QFutureWatcher<std::shared_ptr<ClientPreparedState>>::finished, this, [this, watcher, id] {
            const auto state = watcher->result();
            watcher->deleteLater();
            auto report = state->report;
            report["success"] = state->error.isEmpty();
            report["validated"] = true;
            report["error"] = state->error;
            emit validationFinished(id, report);
        });
    QVariantMap config = profile;
    config["validateOnly"] = true;
    watcher->setFuture(QtConcurrent::run([config] {
        return prepare(config.value("id").toString(), config.value("version").toInt(),
            config.value("folder").toString(), !config.value("resourceKey").toString().isEmpty(), {}, {},
            std::make_shared<Job>(), config);
    }));
    return id;
}

quint64 ClientLoadService::request(const QString &key, int version, const QString &folder, bool custom)
{
    return requestProfile(
        {{"id", key}, {"version", version}, {"folder", folder}, {"resourceKey", custom ? key : QString()}});
}

quint64 ClientLoadService::requestProfile(const QVariantMap &profile)
{
    const QString key = profile.value("id").toString(), folder = profile.value("folder").toString();
    const int version = profile.value("version").toInt();
    const bool custom = !profile.value("resourceKey").toString().isEmpty();
    cancel();
    const quint64 id = ++m_generation;
    m_job = std::make_shared<Job>();
    m_busy = true;
    m_progressTimer.start();
    emit progressChanged();
    const auto job = m_job;
    const auto cachedKey = m_key, cachedFingerprint = m_fingerprint;
    auto *watcher = new QFutureWatcher<std::shared_ptr<ClientPreparedState>>(this);
    connect(
        watcher, &QFutureWatcher<std::shared_ptr<ClientPreparedState>>::finished, this, [this, watcher, id] {
            const auto state = watcher->result();
            watcher->deleteLater();
            if (id != m_generation) return;
            if (!state->error.isEmpty())
                complete(id, state, state->error);
            else
                publish(id, state);
        });
    watcher->setFuture(
        QtConcurrent::run([key, version, folder, custom, cachedKey, cachedFingerprint, job, profile] {
            return prepare(key, version, folder, custom, cachedKey, cachedFingerprint, job, profile);
        }));
    return id;
}

std::shared_ptr<ClientPreparedState> ClientLoadService::prepare(const QString &key, int version,
    const QString &folder, bool custom, const QString &cachedKey, const QString &cachedFingerprint,
    const std::shared_ptr<Job> &job, const QVariantMap &profile)
{
    auto state = std::make_shared<ClientPreparedState>();
    state->key = key;
    state->version = version;
    state->configuration = profile;
    try {
        state->report = resolveClient(profile);
        if (!state->report.value("success").toBool()) {
            const auto errors = state->report.value("errors").toMap();
            QStringList messages;
            for (auto it = errors.cbegin(); it != errors.cend(); ++it)
                messages << it.key() + ": " + it.value().toString();
            throw std::runtime_error(messages.join("\n").toStdString());
        }
        const auto paths = state->report.value("paths").toMap(), flags = state->report.value("flags").toMap();
        state->datPath = paths.value("dat").toString();
        state->sprPath = paths.value("spr").toString();
        state->otbPath = paths.value("otb").toString();
        state->otfiFound
            = state->report.value("hasOtfi").toBool() || !profile.value("flags").toMap().isEmpty();
        state->metadataName = QFileInfo(state->datPath).fileName();
        state->spritesName = QFileInfo(state->sprPath).fileName();
        state->extended = flags.value("extended").toBool();
        state->alpha = flags.value("alpha").toBool();
        state->durations = flags.value("durations").toBool();
        state->groups = flags.value("groups").toBool();
        state->fingerprint = state->report.value("fingerprint").toString();
        const auto check = [&] {
            if (job->cancelled.load()) throw std::runtime_error("Client loading cancelled.");
        };
        check();
        if (cachedKey == key && cachedFingerprint == state->fingerprint) {
            state->cached = true;
            return state;
        }
        DatReader dat;
        SprReader spr;
        OtbReader otb;
        ItemsXmlReader xml;
        TilesetStore tiles;
        BrushStore brushes;
        CreatureStore creatures;
        otb.setDatReader(&dat);
        otb.setItemsXml(&xml);
        tiles.setItemSource(&otb);
        dat.setClientVersion(version);
        dat.setOtfiOverrides(state->otfiFound, state->extended, state->durations, state->groups);
        job->stage.store(1);
        job->progress.store(10);
        if (state->report.value("appearance").toBool()) {
            AppearancesReader appearances;
            if (!dat.loadAppearances(appearances, state->datPath))
                throw std::runtime_error(dat.errorString().toStdString());
            QString sheetError;
            if (!appearances.source()->validateSheets(&sheetError, [&] { return job->cancelled.load(); }))
                throw std::runtime_error(sheetError.toStdString());
            AppearanceSpriteSource::registerSource(appearances.source());
            check();
            job->stage.store(2);
            job->progress.store(25);
            if (!spr.loadAppearanceSource(appearances.source()))
                throw std::runtime_error("Cannot prepare Tibia 15 sprite sheets");
            check();
            job->stage.store(3);
            job->progress.store(35);
            if (!paths.value("xml").toString().isEmpty() && !xml.loadFile(paths.value("xml").toString()))
                throw std::runtime_error("Cannot parse items.xml");
            otb.buildFromAppearances(dat, appearances.takeItemInfo());
        } else {
            if (!dat.loadFile(state->datPath, 0)) throw std::runtime_error(dat.errorString().toStdString());
            check();
            job->stage.store(2);
            job->progress.store(25);
            if (!spr.loadFile(state->sprPath, 0, state->extended, state->alpha))
                throw std::runtime_error(spr.errorString().toStdString());
            check();
            job->stage.store(3);
            job->progress.store(35);
            if (!otb.loadFile(state->otbPath)) throw std::runtime_error(otb.errorString().toStdString());
        }
        const auto checkSprites = [&](const auto &definitions) {
            for (const auto &item : definitions)
                for (const auto sprite : item.sprite_ids)
                    if (sprite > static_cast<uint32_t>(spr.spriteCount()))
                        throw std::runtime_error(
                            "DAT references sprites outside this SPR. Choose matching DAT and SPR files.");
        };
        checkSprites(dat.items());
        checkSprites(dat.m_effects);
        checkSprites(dat.m_missiles);
        checkSprites(dat.m_outfits);
        if (!paths.value("xml").toString().isEmpty() && !xml.loadFile(paths.value("xml").toString()))
            throw std::runtime_error("Cannot parse items.xml");
        if (profile.value("validateOnly").toBool()) {
            state->report["itemCount"] = dat.itemCount();
            state->report["spriteCount"] = spr.spriteCount();
            return state;
        }
        check();
        job->stage.store(4);
        job->progress.store(45);
        spr.preloadItemImageSources(&dat, [&] { return job->cancelled.load(); });
        check();
        job->stage.store(5);
        job->progress.store(80);
        if (!custom) {
            tiles.loadForVersion(version);
            brushes.loadForVersion(version);
            creatures.loadForVersion(version);
        } else {
            tiles.loadForDir(profile.value("resourceKey").toString());
            if (!brushes.loadForDir(profile.value("resourceKey").toString())) brushes.loadForVersion(version);
            if (!creatures.loadForDir(profile.value("resourceKey").toString()))
                creatures.loadForVersion(version);
        }
        check();
        if (!paths.value("xml").toString().isEmpty() && !xml.loadFile(paths.value("xml").toString()))
            throw std::runtime_error("Cannot parse items.xml");
        if (state->fingerprint != resolveClient(profile).value("fingerprint").toString())
            throw std::runtime_error("Client files changed while loading. Retry the operation.");
        state->dat.m_items = std::move(dat.m_items);
        state->dat.m_effects = std::move(dat.m_effects);
        state->dat.m_missiles = std::move(dat.m_missiles);
        state->dat.m_outfits = std::move(dat.m_outfits);
        state->dat.m_clientVersion = std::move(dat.m_clientVersion);
        state->dat.m_otfiActive = std::move(dat.m_otfiActive);
        state->dat.m_otfiExtended = std::move(dat.m_otfiExtended);
        state->dat.m_otfiFrameDurations = std::move(dat.m_otfiFrameDurations);
        state->dat.m_otfiFrameGroups = std::move(dat.m_otfiFrameGroups);
        state->dat.m_sourceFilePath = std::move(dat.m_sourceFilePath);
        state->dat.m_signature = std::move(dat.m_signature);
        state->dat.m_maxItemId = std::move(dat.m_maxItemId);
        state->dat.m_appearanceClient = dat.m_appearanceClient;
        state->otb.m_appearanceItems = otb.m_appearanceItems;
        state->spr.m_appearance = std::move(spr.m_appearance);
        state->dat.m_loaded = std::move(dat.m_loaded);
        state->dat.m_errorString = std::move(dat.m_errorString);
        state->otb.m_items = std::move(otb.m_items);
        state->otb.m_serverIdToRow = std::move(otb.m_serverIdToRow);
        state->otb.m_clientIdToRow = std::move(otb.m_clientIdToRow);
        state->otb.m_majorVersion = std::move(otb.m_majorVersion);
        state->otb.m_minorVersion = std::move(otb.m_minorVersion);
        state->otb.m_buildNumber = std::move(otb.m_buildNumber);
        state->otb.m_loaded = std::move(otb.m_loaded);
        state->otb.m_errorString = std::move(otb.m_errorString);
        state->spr.m_offsets = std::move(spr.m_offsets);
        state->spr.m_signature = std::move(spr.m_signature);
        state->spr.m_spriteCount = std::move(spr.m_spriteCount);
        state->spr.m_extended = std::move(spr.m_extended);
        state->spr.m_useAlpha = std::move(spr.m_useAlpha);
        state->spr.m_fileSize = std::move(spr.m_fileSize);
        state->spr.m_itemImageState = std::move(spr.m_itemImageState);
        state->spr.m_visibleItemImages = std::move(spr.m_visibleItemImages);
        state->spr.m_loaded = std::move(spr.m_loaded);
        state->spr.m_errorString = std::move(spr.m_errorString);
        state->tiles.m_path = std::move(tiles.m_path);
        state->tiles.m_unreadableFileError = std::move(tiles.m_unreadableFileError);
        state->tiles.m_names = std::move(tiles.m_names);
        state->tiles.m_items = std::move(tiles.m_items);
        state->tiles.m_collectionMonsters = std::move(tiles.m_collectionMonsters);
        state->tiles.m_rawOthers = std::move(tiles.m_rawOthers);
        state->tiles.m_rawOtherIds = std::move(tiles.m_rawOtherIds);
        state->tiles.m_errorString = std::move(tiles.m_errorString);
        state->brushes.m_groundByServerId = std::move(brushes.m_groundByServerId);
        state->brushes.m_doodadByServerId = std::move(brushes.m_doodadByServerId);
        state->brushes.m_borders = std::move(brushes.m_borders);
        state->brushes.m_grounds = std::move(brushes.m_grounds);
        state->brushes.m_borderItemIds = std::move(brushes.m_borderItemIds);
        state->brushes.m_optionalBorderItemIds = std::move(brushes.m_optionalBorderItemIds);
        state->brushes.m_borderBrushAliases = std::move(brushes.m_borderBrushAliases);
        state->brushes.m_walls = std::move(brushes.m_walls);
        state->brushes.m_wallByServerId = std::move(brushes.m_wallByServerId);
        state->brushes.m_wallAlignByServerId = std::move(brushes.m_wallAlignByServerId);
        state->brushes.m_doors = std::move(brushes.m_doors);
        state->brushes.m_doodads = std::move(brushes.m_doodads);
        state->brushes.m_doodadMembersByServerId = std::move(brushes.m_doodadMembersByServerId);
        state->brushes.m_prefabs = std::move(brushes.m_prefabs);
        state->brushes.m_prefabPalettes = std::move(brushes.m_prefabPalettes);
        state->brushes.m_carpets = std::move(brushes.m_carpets);
        state->brushes.m_carpetByServerId = std::move(brushes.m_carpetByServerId);
        state->brushes.m_tables = std::move(brushes.m_tables);
        state->brushes.m_tableByServerId = std::move(brushes.m_tableByServerId);
        state->brushes.m_rawRoot = std::move(brushes.m_rawRoot);
        state->brushes.m_path = std::move(brushes.m_path);
        state->brushes.m_unreadableFileError = std::move(brushes.m_unreadableFileError);
        state->creatures.m_creatures = std::move(creatures.m_creatures);
        state->creatures.m_path = std::move(creatures.m_path);
        state->creatures.m_unreadableFileError = std::move(creatures.m_unreadableFileError);
        state->creatures.m_errorString = std::move(creatures.m_errorString);
        state->xml.m_items = std::move(xml.m_items);
    } catch (const std::exception &error) {
        state->error = QString::fromUtf8(error.what());
    }
    return state;
}

void ClientLoadService::complete(
    quint64 id, const std::shared_ptr<ClientPreparedState> &state, const QString &error)
{
    if (id != m_generation) return;
    m_busy = false;
    m_progressTimer.stop();
    if (error.isEmpty()) {
        m_key = state->key;
        m_fingerprint = state->fingerprint;
        m_job->progress.store(100);
    }
    emit progressChanged();
    emit finished(id, state->key, state->fingerprint, error.isEmpty(), error);
}

bool ClientLoadService::releaseSpriteFile()
{
    if (m_busy) return false;
    std::unique_lock<std::recursive_mutex> lock;
    if (m_view) {
        lock = std::unique_lock<std::recursive_mutex>(m_view->m_dataMutex);
        m_view->m_atlasBuildGeneration.fetch_add(1);
    }
    auto &spr = m_backend->m_sprReader;
    if (spr.m_mappedData) spr.m_file->unmap(spr.m_mappedData);
    spr.m_mappedData = nullptr;
    spr.m_bulkAccessDepth = 0;
    spr.m_fileSize = 0;
    spr.m_file->close();
    m_fingerprint.clear();
    return true;
}

void ClientLoadService::publish(quint64 id, const std::shared_ptr<ClientPreparedState> &state)
{
    if (id != m_generation || !m_busy) return;
    const auto publishOtfi = [&] {
        auto &otfi = m_backend->m_otfiReader;
        otfi.m_found = state->otfiFound;
        otfi.m_extended = state->extended;
        otfi.m_transparency = state->alpha;
        otfi.m_frameDurations = state->durations;
        otfi.m_frameGroups = state->groups;
        otfi.m_metadataFile = state->metadataName;
        otfi.m_spritesFile = state->spritesName;
        emit otfi.foundChanged();
        m_activeClient = {{"paths", state->report.value("paths")}, {"version", state->version},
            {"alpha", state->alpha}, {"appearance", state->report.value("appearance").toBool()}};
    };
    if (state->cached) {
        publishOtfi();
        complete(id, state);
        return;
    }
    m_job->stage.store(6);
    m_job->progress.store(95);
    std::unique_lock<std::recursive_mutex> lock;
    if (m_view) {
        lock = std::unique_lock<std::recursive_mutex>(m_view->m_dataMutex, std::try_to_lock);
        if (!lock.owns_lock()) {
            QTimer::singleShot(5, this, [this, id, state] { publish(id, state); });
            return;
        }
    }
    if (state->fingerprint != resolveClient(state->configuration).value("fingerprint").toString()) {
        complete(id, state, QStringLiteral("Client files changed before publication."));
        return;
    }
    // Staging preserves the old file and model state if opening the new source fails.
    auto source = std::make_unique<QFile>(state->sprPath);
    if (!source->open(QIODevice::ReadOnly)) {
        complete(id, state, source->errorString());
        return;
    }
    if (m_view) {
        m_view->m_atlasBuildGeneration.fetch_add(1);
        m_view->invalidateMapQuery();
        m_view->invalidateGeneration();
        m_view->clearChunkQuadCache();
    }
    auto &dat = m_backend->m_datReader;
    auto &spr = m_backend->m_sprReader;
    auto &otb = m_backend->m_otbReader;
    auto &tiles = m_backend->m_tilesetStore;
    auto &brushes = m_backend->m_brushStore;
    auto &creatures = m_backend->m_creatureStore;
    auto &xml = m_backend->m_itemsXml;
    tiles.m_preparedPublication = true;
    dat.beginResetModel();
    spr.beginResetModel();
    otb.beginResetModel();
    creatures.beginResetModel();
    if (spr.m_mappedData) spr.m_file->unmap(spr.m_mappedData);
    spr.m_mappedData = nullptr;
    spr.m_bulkAccessDepth = 0;
    spr.m_file = std::move(source);
    spr.m_cache.clear();
    spr.m_cacheLru.clear();
    spr.m_cacheBytes = 0;
    spr.m_dataUrlCache.clear();
    spr.m_dataUrlCacheLru.clear();
    spr.m_dataUrlCacheBytes = 0;
    dat.m_items = std::move(state->dat.m_items);
    dat.m_effects = std::move(state->dat.m_effects);
    dat.m_missiles = std::move(state->dat.m_missiles);
    dat.m_outfits = std::move(state->dat.m_outfits);
    dat.m_clientVersion = std::move(state->dat.m_clientVersion);
    dat.m_otfiActive = std::move(state->dat.m_otfiActive);
    dat.m_otfiExtended = std::move(state->dat.m_otfiExtended);
    dat.m_otfiFrameDurations = std::move(state->dat.m_otfiFrameDurations);
    dat.m_otfiFrameGroups = std::move(state->dat.m_otfiFrameGroups);
    dat.m_sourceFilePath = std::move(state->dat.m_sourceFilePath);
    dat.m_signature = std::move(state->dat.m_signature);
    dat.m_maxItemId = std::move(state->dat.m_maxItemId);
    dat.m_appearanceClient = state->dat.m_appearanceClient;
    otb.m_appearanceItems = state->otb.m_appearanceItems;
    spr.m_appearance = std::move(state->spr.m_appearance);
    dat.m_loaded = std::move(state->dat.m_loaded);
    dat.m_errorString = std::move(state->dat.m_errorString);
    otb.m_items = std::move(state->otb.m_items);
    otb.m_serverIdToRow = std::move(state->otb.m_serverIdToRow);
    otb.m_clientIdToRow = std::move(state->otb.m_clientIdToRow);
    otb.m_majorVersion = std::move(state->otb.m_majorVersion);
    otb.m_minorVersion = std::move(state->otb.m_minorVersion);
    otb.m_buildNumber = std::move(state->otb.m_buildNumber);
    otb.m_loaded = std::move(state->otb.m_loaded);
    otb.m_errorString = std::move(state->otb.m_errorString);
    spr.m_offsets = std::move(state->spr.m_offsets);
    spr.m_signature = std::move(state->spr.m_signature);
    spr.m_spriteCount = std::move(state->spr.m_spriteCount);
    spr.m_extended = std::move(state->spr.m_extended);
    spr.m_useAlpha = std::move(state->spr.m_useAlpha);
    spr.m_fileSize = std::move(state->spr.m_fileSize);
    spr.m_loaded = std::move(state->spr.m_loaded);
    spr.m_errorString = std::move(state->spr.m_errorString);
    tiles.m_path = std::move(state->tiles.m_path);
    tiles.m_unreadableFileError = std::move(state->tiles.m_unreadableFileError);
    tiles.m_names = std::move(state->tiles.m_names);
    tiles.m_items = std::move(state->tiles.m_items);
    tiles.m_collectionMonsters = std::move(state->tiles.m_collectionMonsters);
    tiles.m_rawOthers = std::move(state->tiles.m_rawOthers);
    tiles.m_rawOtherIds = std::move(state->tiles.m_rawOtherIds);
    tiles.m_errorString = std::move(state->tiles.m_errorString);
    brushes.m_groundByServerId = std::move(state->brushes.m_groundByServerId);
    brushes.m_doodadByServerId = std::move(state->brushes.m_doodadByServerId);
    brushes.m_borders = std::move(state->brushes.m_borders);
    brushes.m_grounds = std::move(state->brushes.m_grounds);
    brushes.m_borderItemIds = std::move(state->brushes.m_borderItemIds);
    brushes.m_optionalBorderItemIds = std::move(state->brushes.m_optionalBorderItemIds);
    brushes.m_borderBrushAliases = std::move(state->brushes.m_borderBrushAliases);
    brushes.m_walls = std::move(state->brushes.m_walls);
    brushes.m_wallByServerId = std::move(state->brushes.m_wallByServerId);
    brushes.m_wallAlignByServerId = std::move(state->brushes.m_wallAlignByServerId);
    brushes.m_doors = std::move(state->brushes.m_doors);
    brushes.m_doodads = std::move(state->brushes.m_doodads);
    brushes.m_doodadMembersByServerId = std::move(state->brushes.m_doodadMembersByServerId);
    brushes.m_prefabs = std::move(state->brushes.m_prefabs);
    brushes.m_prefabPalettes = std::move(state->brushes.m_prefabPalettes);
    brushes.m_carpets = std::move(state->brushes.m_carpets);
    brushes.m_carpetByServerId = std::move(state->brushes.m_carpetByServerId);
    brushes.m_tables = std::move(state->brushes.m_tables);
    brushes.m_tableByServerId = std::move(state->brushes.m_tableByServerId);
    brushes.m_rawRoot = std::move(state->brushes.m_rawRoot);
    brushes.m_path = std::move(state->brushes.m_path);
    brushes.m_unreadableFileError = std::move(state->brushes.m_unreadableFileError);
    creatures.m_creatures = std::move(state->creatures.m_creatures);
    creatures.m_path = std::move(state->creatures.m_path);
    creatures.m_unreadableFileError = std::move(state->creatures.m_unreadableFileError);
    creatures.m_errorString = std::move(state->creatures.m_errorString);
    xml.m_items = std::move(state->xml.m_items);
    spr.publishItemImages(std::move(state->spr.m_itemImageState), std::move(state->spr.m_visibleItemImages));
    creatures.endResetModel();
    otb.endResetModel();
    spr.endResetModel();
    dat.endResetModel();
    emit dat.clientVersionChanged();
    emit dat.itemCountChanged();
    emit dat.loadedChanged();
    emit spr.spriteCountChanged();
    emit spr.itemImagesChanged();
    emit spr.loadedChanged();
    emit xml.loadedChanged();
    emit otb.itemCountChanged();
    emit otb.loadedChanged();
    ++brushes.m_revision;
    emit brushes.brushesChanged();
    emit creatures.countChanged();
    emit creatures.errorStringChanged();
    tiles.m_preparedPublication = false;
    ++tiles.m_revision;
    emit tiles.tilesetsChanged();
    emit tiles.errorStringChanged();
    publishOtfi();
    complete(id, state);
}
