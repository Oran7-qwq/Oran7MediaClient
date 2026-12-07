#include "Oran7LegacyServerClient.h"
#include "Oran7TrackMetadataService.h"
#include "Oran7ConfigBinding.h"
#include "Oran7MediaClient.h"
#include "Oran7RenderBridge.h"
#include "Oran7LyricsService.h"
#include "../Oran7Utils/Oran7GuiOperationTimer.h"
#include "Oran7LocalLibraryService.h"
#include "Oran7MediaInfoReader.h"
#include "Oran7NetworkSongResolver.h"
#include "Oran7PlaybackController.h"
#include "Oran7ScreenCaptureBridge.h"
#include "Oran7AudioEffects.h"
#include "Oran7AudioVisualizer.h"
#include "Oran7ShaderPrecompiler.h"

#include "Oran7GlobalHelper.h"
#include "Oran7AppConfigManager.h"
#include "NcmSession.h"
#include "NcmPlaylistApi.h"
#include "NcmAsyncHandlers.h"
#include <QTimer>

#include <functional>
#include <utility>

#include <QList>

#include <QQuickItem>
#include <QQmlEngine>

namespace {
bool sameMusicIdentity(const Oran7Track& first, const Oran7Track& second)
{
    return first.playbackIdentity() == second.playbackIdentity();
}

} // namespace

Oran7MediaClient::Oran7MediaClient(const QString &host,quint16 port,QObject *parent)
    : QObject{parent}
{
    m_configBinding = std::make_unique<Oran7ConfigBinding>(Oran7AppConfigManager::ins());
    m_tracks = std::make_unique<Oran7TrackLibrary>();
    m_qqMusic = std::make_unique<Oran7QQMusicSession>(Oran7AppConfigManager::ins());
    QQmlEngine::setObjectOwnership(m_qqMusic.get(), QQmlEngine::CppOwnership);
    m_qqMusicService = std::make_unique<Oran7QQMusicService>(*m_tracks, *m_qqMusic);
    QQmlEngine::setObjectOwnership(m_qqMusicService.get(), QQmlEngine::CppOwnership);
    QTimer::singleShot(0, m_qqMusic.get(), &Oran7QQMusicSession::restore);
    m_videoHistory = std::make_unique<Oran7VideoHistory>(Oran7AppConfigManager::ins());
    QQmlEngine::setObjectOwnership(m_videoHistory.get(), QQmlEngine::CppOwnership);
    QQmlEngine::setObjectOwnership(m_tracks.get(), QQmlEngine::CppOwnership);
    m_metadataService = std::make_unique<Oran7TrackMetadataService>();
    m_legacyClient = std::make_unique<Oran7LegacyServerClient>(host, port);
    m_shaderPrecompiler = std::make_unique<Oran7ShaderPrecompiler>();
    // Client 保留 QML 状态入口，播放生命周期交由 Controller。
    m_playback = std::make_unique<Oran7PlaybackState>();
    m_visualizer = std::make_unique<Oran7AudioVisualizer>(Oran7AppConfigManager::ins().defaultVisualizerConfig());
    m_visualizer->load(m_configBinding->visualizer());
    QQmlEngine::setObjectOwnership(m_visualizer.get(), QQmlEngine::CppOwnership);
    m_visualizerSaveTimer = std::make_unique<QTimer>();
    m_visualizerSaveTimer->setInterval(300);
    m_visualizerSaveTimer->setSingleShot(true);
    connect(m_visualizer.get(), &Oran7AudioVisualizer::edited, this, [this] { m_visualizerSaveTimer->start(); });
    connect(m_visualizerSaveTimer.get(), &QTimer::timeout, this, [this] {
        if (!m_configBinding->saveVisualizer(m_visualizer->config()))
            WARNING_LOG << "音频可视化设置保存失败";
    });
    connect(m_playback.get(), &Oran7PlaybackState::stateChanged, m_visualizer.get(), [this] {
        const auto state = m_playback->state();
        m_visualizer->setPlaying(state == Oran7PlaybackState::Playing,
                                 state == Oran7PlaybackState::Seeking || state == Oran7PlaybackState::Opening);
    });
    m_videoHistory->bindPlayback(*m_playback);
    connect(m_videoHistory.get(),&Oran7VideoHistory::resumeRequested,this,[this](int seconds) {
        m_playbackController->seekTo(seconds);
    });
    m_renderBridge = std::make_unique<Oran7RenderBridge>();
    // QML 仅借用 playback 指针，生命周期始终由 Client 的 unique_ptr 管理。
    QQmlEngine::setObjectOwnership(m_playback.get(), QQmlEngine::CppOwnership);
    m_libraryService = std::make_unique<Oran7LocalLibraryService>();
    m_lyricsService = std::make_unique<Oran7LyricsService>(&Oran7MediaInfoReader::analyzeMediaFileInfo);
    m_networkResolver = std::make_unique<Oran7NetworkSongResolver>(NcmSession::instance().songApi());
    // 渲染钩子只在 GUI 线程调用；播放器线程拿到的是渲染桥的共享帧邮箱。
    auto* renderBridge = m_renderBridge.get();
    m_playbackController = std::make_unique<Oran7PlaybackController>(*m_playback,
        Oran7PlaybackController::Oran7RenderHooks{
            [renderBridge] { return renderBridge->beginPlayback(); },
            [renderBridge] { renderBridge->stopPlayback(); },
            [renderBridge] { return renderBridge->device(); }});
    m_playbackController->setSpectrumSink([visualizer = m_visualizer.get()](auto tap) {
        visualizer->setTap(std::move(tap));
    });
    // 桥先创建并连接控制器信号，之后 Client 只连接桥，不再管理采集对象。
    m_captureBridge = std::make_unique<Oran7ScreenCaptureBridge>(
        Oran7ScreenCaptureBridge::Oran7RenderHooks{
            [renderBridge](QQuickItem* host) {
                return renderBridge->attachVideoItem(Oran7RenderBridge::RenderObject::ScreenCaptureRender, host);
            },
            [renderBridge]() -> QObject* {
                return renderBridge->getVideoItem(Oran7RenderBridge::RenderObject::ScreenCaptureRender);
            }});
    m_cloudMusic = std::make_unique<Oran7CloudMusicService>(*m_tracks,
        Oran7CloudMusicService::Oran7Hooks{
            [] { auto& session = NcmSession::instance();
                return QVariantMap{{"isLoggedIn", session.isLoggedIn()},
                    {"cookie", session.cookieString()}, {"csrf", session.csrfToken()}}; },
            [](const QString& operation, const QVariantMap& args) {
                return operation == "fetchLikedSongs" ? ncm::fetchLikedSongsHandler(args) : ncm::roamSongsHandler(args); },
            [](qint64 id) { NcmSession::instance().playlistApi()->setLikedPlaylistId(id); },
            [](qint64 id, bool liked) { NcmSession::instance().playlistApi()->setLike(id, liked); }});
    m_musicQueue = std::make_unique<Oran7PlaybackViewModel>(*m_tracks, *m_playback, *m_cloudMusic);
    connect(m_qqMusicService.get(), &Oran7QQMusicService::urlReady, this, [this](const QString& path, const QString& url) {
        const auto track = m_playback->currentTrack();
        if (!m_playbackController->isShuttingDown() && track.path == path)
            startMusicPlayback(url, track);
    });
    connect(m_qqMusicService.get(), &Oran7QQMusicService::resolveFailed, this, [this](const QString& path, const QString& error) {
        if (m_playbackController->isShuttingDown() || m_playback->currentTrack().path != path) return;
        m_playback->setError(error);
        if (m_playback->currentTrack().path == path) m_musicQueue->resolveFailed(0);
    });
    connect(m_qqMusicService.get(), &Oran7QQMusicService::lyricsReady, this, &Oran7MediaClient::lyricsAvailable);
    connect(m_qqMusicService.get(), &Oran7QQMusicService::lyricsUnavailable, this, [this] {
        if (m_playback->currentTrack().provider == "qqmusic") emit lyricsUnavailable();
    });
    connect(m_qqMusic.get(), &Oran7QQMusicSession::sessionChanged, this, [this] {
        if (!m_qqMusic->loggedIn() && m_playback->currentTrack().provider == "qqmusic") stopPlayback();
    });
    QQmlEngine::setObjectOwnership(m_cloudMusic.get(), QQmlEngine::CppOwnership);
    QQmlEngine::setObjectOwnership(m_musicQueue.get(), QQmlEngine::CppOwnership);
    m_audioEffects = std::make_unique<Oran7AudioEffects>();
    m_audioSaveTimer = std::make_unique<QTimer>();
    m_audioSaveTimer->setSingleShot(true);
    m_audioSaveTimer->setInterval(400);
    connect(m_audioSaveTimer.get(), &QTimer::timeout, this, &Oran7MediaClient::saveAudioEffects);
    const auto scheduleAudioSave = [this] { if (m_audioSaveReady) m_audioSaveTimer->start(); };
    connect(m_audioEffects->equalizer(), &Oran7EqualizerModel::gainChanged, this, scheduleAudioSave);
    connect(m_audioEffects.get(), &Oran7AudioEffects::enabledChanged, this, scheduleAudioSave);
    connect(m_audioEffects.get(), &Oran7AudioEffects::presetIdChanged, this, scheduleAudioSave);
    connect(m_audioEffects.get(), &Oran7AudioEffects::preampDbChanged, this, scheduleAudioSave);
    connect(m_audioEffects.get(), &Oran7AudioEffects::outputGainDbChanged, this, scheduleAudioSave);
    connect(m_audioEffects.get(), &Oran7AudioEffects::limiterCeilingDbChanged, this, scheduleAudioSave);
    connect(m_audioEffects.get(), &Oran7AudioEffects::highPassHzChanged, this, scheduleAudioSave);
    connect(m_audioEffects.get(), &Oran7AudioEffects::lowPassHzChanged, this, scheduleAudioSave);
    connect(m_audioEffects.get(), &Oran7AudioEffects::bassBoostDbChanged, this, scheduleAudioSave);
    connect(m_audioEffects.get(), &Oran7AudioEffects::stereoWidthChanged, this, scheduleAudioSave);
    connect(m_audioEffects.get(), &Oran7AudioEffects::crossfeedChanged, this, scheduleAudioSave);
    connect(m_audioEffects.get(), &Oran7AudioEffects::compressorEnabledChanged, this, scheduleAudioSave);
    connect(m_audioEffects.get(), &Oran7AudioEffects::compressorThresholdDbChanged, this, scheduleAudioSave);
    connect(m_audioEffects.get(), &Oran7AudioEffects::compressorRatioChanged, this, scheduleAudioSave);
    connect(m_audioEffects.get(), &Oran7AudioEffects::compressorMakeupDbChanged, this, scheduleAudioSave);
    QQmlEngine::setObjectOwnership(m_audioEffects.get(), QQmlEngine::CppOwnership);
    m_audioEffects->setPublisher([this](const Oran7AudioParameters& parameters) {
        return m_playbackController && m_playbackController->publishAudioParameters(parameters);
    });
    m_playbackController->setAudioParameterProvider([this] {
        return m_audioEffects->parameters();
    });
    connect(m_audioEffects.get(), &Oran7AudioEffects::presetsChanged, this, [this] {
        m_configBinding->saveAudio(m_audioEffects->toConfig());
    });
    connect(m_musicQueue.get(), &Oran7PlaybackViewModel::roamFilterLikedChanged, this, [this] {
        if (!m_configBinding->saveRoamFilterLiked(m_musicQueue->roamFilterLiked()))
            WARNING_LOG << "漫游过滤设置保存失败";
    });
    connect(m_musicQueue.get(), &Oran7PlaybackViewModel::trackRequested, this,
        [this](const QVariantMap& track, bool restart) {
            if (m_playbackController->isShuttingDown()) return;
            const auto command = m_musicQueue->commandRevision();
            if (restart) { resetNetworkPlayRequest(); m_playbackController->stop(); }// 队列推进/重播必须重新打开；直接点击当前曲目仍保持原来的暂停/继续行为。
            if (command != m_musicQueue->commandRevision()) return;
            selectMusicTrack(track);
            if (command != m_musicQueue->commandRevision()) return;
            const auto selected = m_playback->currentTrack();
            playNetworkSong(selected.songId, selected.path, selected.isVip);
        });
    connect(m_musicQueue.get(), &Oran7PlaybackViewModel::stopRequested, this, &Oran7MediaClient::stopPlayback);
    connect(this, &Oran7MediaClient::playNextTriggered, m_musicQueue.get(), [this] { m_musicQueue->advance(1); });
    connect(this, &Oran7MediaClient::playPreviousTriggered, m_musicQueue.get(), [this] { m_musicQueue->advance(-1); });
    connect(this, &Oran7MediaClient::networkPlayResolveFailed, m_musicQueue.get(), &Oran7PlaybackViewModel::resolveFailed);
    connect(&NcmSession::instance(), &NcmSession::loginStatusChanged,
        m_cloudMusic.get(), &Oran7CloudMusicService::syncSession, Qt::QueuedConnection);
    connect(NcmSession::instance().playlistApi(), &NcmPlaylistApi::likeResult, m_cloudMusic.get(),
        [this](quint64, qint64, bool, bool ok, const QString&) {
            if (!ok) { m_cloudMusic->markLikedDirty(); m_cloudMusic->fetchLiked(true); }
        });
    connect(NcmSession::instance().playlistApi(), &NcmPlaylistApi::reorderResult, m_cloudMusic.get(),
        [this](quint64, bool ok, const QString&) {
            if (!ok) { m_cloudMusic->markLikedDirty(); m_cloudMusic->fetchLiked(true); }
        });
    QTimer::singleShot(0, m_cloudMusic.get(), &Oran7CloudMusicService::syncSession);
    // 连接各服务的命令与通知。
    initializeConnections();
}

Oran7MediaClient::~Oran7MediaClient()
{
    shutdown();
    m_musicQueue.reset();
    m_cloudMusic.reset();
    m_audioEffects.reset();
    // 先失效消息邮箱并释放播放器，再销毁渲染桥/状态和其他服务。
    m_playbackController.reset();
    m_networkResolver.reset();
    m_lyricsService->stop();
    m_captureBridge.reset();
    m_legacyClient.reset();
    m_shaderPrecompiler.reset();
    for (auto& connection : m_connections) QObject::disconnect(connection);
}

void Oran7MediaClient::shutdown()
{
    if (m_visualizerSaveTimer->isActive()) {
        m_visualizerSaveTimer->stop();
        if (!m_configBinding->saveVisualizer(m_visualizer->config()))
            WARNING_LOG << "音频可视化设置保存失败";
    }
    if (m_videoHistory) { m_videoHistory->captureProgress(); m_videoHistory->flush(); }
    if (m_videoHistory) m_videoHistory->shutdown();
    if (m_audioSaveTimer && m_audioSaveTimer->isActive()) saveAudioEffects();
    m_audioSaveReady = false;
    if (m_audioEffects) m_audioEffects->setPublisher({});
    m_musicQueue->shutdown();
    m_cloudMusic->shutdown();
    m_qqMusicService->shutdown();
    m_qqMusic->shutdown();
    m_metadataService->cancel();
    m_libraryService->shutdown();
    resetNetworkPlayRequest();
    m_captureBridge->shutdown();
    m_playbackController->shutdown();
    m_visualizer->shutdown();
    if (m_shaderPrecompiler) m_shaderPrecompiler->shutdown();
}

QUrl Oran7MediaClient::prepareShader(const QUrl& sourceUrl)
{
    return m_shaderPrecompiler ? m_shaderPrecompiler->prepareShader(sourceUrl) : sourceUrl;
}

QString Oran7MediaClient::mediaSource() const
{
    return m_playbackController->source();
}

void Oran7MediaClient::initializeConnections()
{
    m_connections << connect(m_legacyClient.get(), &Oran7LegacyServerClient::loginSuccess, this, &Oran7MediaClient::loginSuccess);
    m_connections << connect(m_shaderPrecompiler.get(), &Oran7ShaderPrecompiler::shaderPrepared, this, &Oran7MediaClient::shaderPrepared);
    m_connections << connect(m_legacyClient.get(), &Oran7LegacyServerClient::loginInputFormatValid, this, &Oran7MediaClient::loginInputFormatValid);
    m_connections << connect(m_legacyClient.get(), &Oran7LegacyServerClient::integratedMusicElementReady, this, [this](const QString& cover, const QString& title, const QString& artist,
            const QString& album, const QString& timesize, const QString& musicId) {
            // 陈旧服务端的 ID 原来作为列表播放入口使用，不能解释成网易云 songId。
            m_tracks->addIntegratedTrack({{"url",musicId},{"title",title},{"artist",artist},
                {"album",album},{"cover",cover},{"timesize",timesize}});
        });
    m_connections << connect(m_metadataService.get(), &Oran7TrackMetadataService::detailsReady, this,
        [this](qint64 id, quint64 revision, const QString& album, const QString& timesize) {
            if (m_playbackController->isShuttingDown() || currentSongId() != id) return;
            if (!m_playback->completeTrackDetails(revision, album, timesize)) return;
            if (currentSongId() != id || m_playback->trackRevision() > revision + 1) return;
            const auto track = m_playback->currentTrack();
            m_configBinding->completePersistedDetails(track);
            emit focusedMusicRestored(track);
        });

    // Resolver 只输出值结果，播放状态和播放器命令仍由 Client 负责。
    m_connections << connect(m_networkResolver.get(), &Oran7NetworkSongResolver::identityResolved,
        this, [this](quint64 generation, qint64 songId, bool isVip) {
            if (m_playbackController->isShuttingDown() || !m_networkResolver->isCurrent(generation)) return;
            auto track = m_playback->currentTrack();
            track.songId = songId;
            track.isVip = isVip;
            m_playback->setCurrentTrack(track);
        });
    m_connections << connect(m_networkResolver.get(), &Oran7NetworkSongResolver::urlReady,
        this, [this](quint64 generation, const QString& url) {
            if (!m_playbackController->isShuttingDown() && m_networkResolver->isCurrent(generation))
                startMusicPlayback(url, m_playback->currentTrack());
        });
    m_connections << connect(m_networkResolver.get(), &Oran7NetworkSongResolver::failed,
        this, [this](quint64 generation, qint64 songId, const QString& error) {
            if (m_playbackController->isShuttingDown() || !m_networkResolver->isCurrent(generation)) return;
            if (!error.isEmpty()) m_playback->setError(error);
            // 状态通知可能同步触发下一首；不能再把旧请求的失败转发给新歌。
            if (!m_playbackController->isShuttingDown() && m_networkResolver->isCurrent(generation))
                emit networkPlayResolveFailed(songId);
        });

    m_connections << connect(m_lyricsService.get(), &Oran7LyricsService::lyricsAvailable,
        this, &Oran7MediaClient::lyricsAvailable);
    m_connections << connect(m_lyricsService.get(), &Oran7LyricsService::lyricsUnavailable,
        this, &Oran7MediaClient::lyricsUnavailable);
    m_connections << connect(m_lyricsService.get(), &Oran7LyricsService::onlineLyricsSearching,
        this, &Oran7MediaClient::onlineLyricsSearching);
    m_connections << connect(m_lyricsService.get(), &Oran7LyricsService::onlineLyricsNotFound,
        this, &Oran7MediaClient::onlineLyricsNotFound);

    // Controller 内部请求直接接回控制器；Client 信号仅向外通知。
    m_connections << connect(m_playbackController.get(), &Oran7PlaybackController::playOrPauseRequested,
        m_playbackController.get(), &Oran7PlaybackController::toggle);
    m_connections << connect(m_playbackController.get(), &Oran7PlaybackController::stopRequested,
        m_playbackController.get(), &Oran7PlaybackController::stopCurrent);
    m_connections << connect(m_playbackController.get(), &Oran7PlaybackController::stopRequested,
        this, &Oran7MediaClient::playbackStopRequested);
    m_connections << connect(m_playbackController.get(), &Oran7PlaybackController::mediaAccepted,
        this, [this](const QString& source, bool musicPlayback) {
            if (!musicPlayback) m_videoHistory->beginLocalPlayback(source);
            const auto track = m_playback->currentTrack();
            if (musicPlayback && track.provider == "qqmusic") {
                m_lyricsService->stop(); m_qqMusicService->loadLyrics(track);
            } else {
                m_qqMusicService->cancelLyrics();
                if (musicPlayback) m_lyricsService->load(source, m_configBinding->lyricsDirectory(), track);
                else m_lyricsService->stop();
            }
        });
    m_connections << connect(m_playbackController.get(), &Oran7PlaybackController::stopped,
        this, [this](bool switching) { if (!switching) { m_lyricsService->stop(); m_qqMusicService->cancelLyrics(); } });
    m_connections << connect(m_playbackController.get(), &Oran7PlaybackController::stopIconUpdated,
        this, &Oran7MediaClient::stopIconUpdated);
    m_connections << connect(m_playbackController.get(), &Oran7PlaybackController::playNextTriggered,
        this, &Oran7MediaClient::playNextTriggered);
    m_connections << connect(m_playbackController.get(), &Oran7PlaybackController::openFailed,
        this, &Oran7MediaClient::onPlaybackOpenFailed);
    m_connections << connect(m_playbackController.get(), &Oran7PlaybackController::playProgressUpdated,
        this, &Oran7MediaClient::playProgressUpdated);
    m_connections << connect(m_playbackController.get(), &Oran7PlaybackController::totalDurationUpdated,
        this, &Oran7MediaClient::totalDurationUpdated);

    m_connections << connect(m_libraryService.get(), &Oran7LocalLibraryService::tracksReady,
        m_tracks.get(), &Oran7TrackLibrary::replaceLocalTracks);
    m_connections << connect(m_tracks.get(), &Oran7TrackLibrary::integratedMusicChanged, this,
        [this](const QVariantList& tracks) { m_configBinding->saveIntegratedMusic(tracks); });
    m_connections << connect(m_tracks->local(), &Oran7TrackListModel::contentsChanged, this,
        [this] { m_libraryService->setPlayOrder(m_tracks->local()->paths()); });
    m_connections << connect(m_libraryService.get(), &Oran7LocalLibraryService::operationFailed,
        this, [](const QString& error) { WARNING_LOG << error; });

    m_connections << connect(m_renderBridge.get(), &Oran7RenderBridge::deviceChanged,
        this, [this] { setD3D11Device(m_renderBridge->device()); });
    m_connections << connect(m_renderBridge.get(), &Oran7RenderBridge::videoRenderInfoUpdated,
        this, &Oran7MediaClient::videoRenderInfoUpdated);
    m_connections << connect(m_captureBridge.get(), &Oran7ScreenCaptureBridge::errorOccurred,
        this, [](const QString& error) { ERROR_LOG << error; });
    m_connections << connect(m_captureBridge.get(), &Oran7ScreenCaptureBridge::captureApplyFinished,
        this, &Oran7MediaClient::screenCaptureApplyFinished);
}

//=========================<录屏桥 QML 兼容门面>=========================//
QObject* Oran7MediaClient::screenCapture() const
{
    return m_captureBridge->controller();
}

QJsonArray Oran7MediaClient::screenCaptureMonitors() const
{
    // Qt 6.7.3 的 QVariantList 会在 QML 访问元素时转换，工作台首次创建时曾在该路径崩溃。
    // QJsonArray 在调用边界转换为原生 JS 数组，显示器字段都是 JSON 值。
    return QJsonArray::fromVariantList(m_captureBridge->monitors());
}

QVariantMap Oran7MediaClient::screenCaptureSettings() const
{
    return m_captureBridge->settings();
}

QVariantMap Oran7MediaClient::applyScreenCaptureSettings(int outputIndex, int fps,
                                                       bool drawMouse, bool debugLog)
{
    return m_captureBridge->applySettings(outputIndex, fps, drawMouse, debugLog);
}

bool Oran7MediaClient::screenCaptureRecording() const
{
    return m_captureBridge->recordingBusy();
}

void Oran7MediaClient::loadScreenCaptureSettings()
{
    m_captureBridge->loadSettings();
}

QString Oran7MediaClient::createAppDirectories()
{
    return m_configBinding->createDirectories();
}

void Oran7MediaClient::saveFocusedMusic()
{
    m_configBinding->saveLastFocused(currentIsVip());
}

void Oran7MediaClient::restoreFocusedMusic()
{
    const auto restored = m_configBinding->restoredTrack();
    if (!restored) return;
    const auto& track = *restored;
    publishFocusedMusic(track);
    if ((track.songId > 0 || isNetworkUrl(track.path)) && (track.album.isEmpty() || track.timesize.isEmpty()))
        refetchLastMediaDetail();
}

// 持久化网络歌元数据缺专辑/时长时,按 songId 重新拉取并补发 focusedMusicRestored
void Oran7MediaClient::refetchLastMediaDetail()
{
    m_metadataService->fetch(currentSongId(), m_playback->trackRevision());
}

void Oran7MediaClient::playMusic(QString source)
{
    if (source.isEmpty()) return;
    resetNetworkPlayRequest();
    auto track = m_playback->currentTrack();
    if (track.path != source) {
        track = {};
        track.path = source;
    }
    startMusicPlayback(std::move(source), track);
}

void Oran7MediaClient::startMusicPlayback(QString source, const Oran7Track& track)
{
    if (source.isEmpty()) return;
    m_configBinding->rememberMusicSource(track.provider == "qqmusic" ? track.path : source, track.isVip);
    m_playbackController->prepare(std::move(source), true, track.playbackIdentity());
}

void Oran7MediaClient::playVideo(QString source)
{
    if (source.isEmpty()) return;
    m_musicQueue->cancel(true);
    resetNetworkPlayRequest();
    m_playbackController->prepare(std::move(source), false);
}

void Oran7MediaClient::validateLogin(QString username, QString password)
{
    m_legacyClient->validateLogin(std::move(username), std::move(password));
}

void Oran7MediaClient::stopPlayback()
{
    m_musicQueue->cancel();
    resetNetworkPlayRequest();
    m_playbackController->stop();
}

void Oran7MediaClient::togglePlayback()
{
    if (m_playbackController->hasPlayer())
        m_playbackController->toggle();
}

bool Oran7MediaClient::isNetworkUrl(const QString &path)
{
    return Oran7NetworkSongResolver::isNetworkUrl(path);
}

int Oran7MediaClient::seekTo(int seconds)
{
    m_videoHistory->cancelResume();
    return m_playbackController->seekTo(seconds);
}

void Oran7MediaClient::setPlayMode(int mode)
{
    m_playback->setMode(mode);
    INFO_LOG << "Oran7MediaClient::setPlayMode:" << mode;
}

bool Oran7MediaClient::saveAudioEffects()
{
    if (!m_audioSaveReady) return false;
    m_audioSaveTimer->stop();
    m_configBinding->saveAudio(m_audioEffects->toConfig());
    const bool ok = Oran7AppConfigManager::ins().saveConfig();
    if (!ok) WARNING_LOG << "音效配置保存失败";
    return ok;
}

void Oran7MediaClient::setVolume(int volume)
{
    m_playbackController->setVolume(volume);
}

bool Oran7MediaClient::attachVideoItem(RenderObject key, QQuickItem* host)
{
    if (key == RenderObject::ScreenCaptureRender) return m_captureBridge->attachVideoItem(host);
    return m_renderBridge->attachVideoItem(static_cast<Oran7RenderBridge::RenderObject>(key), host);
}

void Oran7MediaClient::setScaleMode(RenderObject key, ScaleMode mode)
{
    m_renderBridge->setScaleMode(static_cast<Oran7RenderBridge::RenderObject>(key), static_cast<Oran7RenderBridge::ScaleMode>(mode));
}

bool Oran7MediaClient::renderBlackFrame(RenderObject key)
{
    return m_renderBridge->renderBlackFrame(static_cast<Oran7RenderBridge::RenderObject>(key));
}

QQuickItem* Oran7MediaClient::videoItem(RenderObject key) const
{
    return m_renderBridge->getVideoItem(static_cast<Oran7RenderBridge::RenderObject>(key));
}

void Oran7MediaClient::setD3D11Device(ID3D11Device* device)
{
    m_playbackController->setDevice(device);
}

void Oran7MediaClient::importLocalMusic(const QVariantList& files)
{
    m_libraryService->importFiles(m_configBinding->audioDirectory(), files);
}

void Oran7MediaClient::removeLocalMusic(const QVariantList& files)
{
    if (files.isEmpty()) return;
    const QString playingPath = m_playbackController->playingSource();
    const auto key = [](const QString& path) {
        return Oran7LocalLibraryService::normalizedPath(path).toCaseFolded();
    };
    bool needStop = false;
    for (const auto& file : files) {
        const auto path = key(file.toString());
        if (!path.isEmpty() && (path == key(playingPath) || path == key(m_playback->source()))) {
            needStop = true;
            break;
        }
    }
    if (needStop) {
        stopPlayback();
    }
    // 等所有退役播放器释放文件句柄后再提交删除，避免 Windows 文件仍被占用。
    auto remove = [this, directory = m_configBinding->audioDirectory(), files] {
        m_libraryService->removeFiles(directory, files);
    };
    m_playbackController->whenPlayersReleased(std::move(remove));
}

void Oran7MediaClient::scanLocalMusic(const QString& directory)
{
    m_libraryService->scan(directory);
}

void Oran7MediaClient::focusLocalMusic(QString filepath)
{
    m_playbackController->setFocusedSource(filepath);
    m_configBinding->setFocusedMusicSource(filepath);
    if (isNetworkUrl(filepath)) return;
    const auto selected = m_configBinding->localTrack(filepath);
    if (!selected) return;
    const auto& track = *selected;
    publishFocusedMusic(track);
}

void Oran7MediaClient::restoreLocalMusicOrder()
{
    m_libraryService->setPlayOrder(m_configBinding->localOrder());
}

void Oran7MediaClient::restoreWindowSize(QQmlApplicationEngine &engine)
{
    m_configBinding->loadWindowSize(engine);
}

void Oran7MediaClient::restoreWindowPosition(QQmlApplicationEngine &engine)
{
    m_configBinding->loadWindowPosition(engine);
}

void Oran7MediaClient::restoreVolume()
{
    int value = m_configBinding->volume();
    setVolume(value);
    if (value < 0 || value > 100) return;
    emit playerVolumeConfigLoaded(value);
}

void Oran7MediaClient::saveLocalMusicOrder()
{
    m_configBinding->saveLocalOrder(m_libraryService->playOrder());
}

void Oran7MediaClient::selectMusicTrack(const QVariantMap& fields)
{
    Oran7GuiOperationTimer timer("track_select_and_save");
    const auto selection = Oran7Track::fromVariantMap(fields);
    if (!selection || (selection->path.isEmpty() && selection->songId == 0)) {
        WARNING_LOG << "无效的曲目选择：需要有效 path 或 songId";
        return;
    }
    // VIP 地址解析可能尚未完成；选择新歌时就停止旧歌词。
    if (!sameMusicIdentity(m_playback->currentTrack(), *selection)) { m_lyricsService->stop(); m_qqMusicService->cancelLyrics(); }
    m_playback->selectTrack(*selection);
    persistCurrentMusic();
}

void Oran7MediaClient::persistCurrentMusic()
{
    const auto track = m_playback->currentTrack();
    if (track.songId > 0 || isNetworkUrl(track.path) || track.provider == "qqmusic") m_configBinding->rememberTrack(track);
}

void Oran7MediaClient::publishFocusedMusic(const Oran7Track& track)
{
    if (!sameMusicIdentity(m_playback->currentTrack(), track)) m_lyricsService->stop();
    m_playback->setCurrentTrack(track);
    emit focusedMusicRestored(track);
}

void Oran7MediaClient::resetNetworkPlayRequest()
{
    m_networkResolver->cancel();
    m_qqMusicService->cancelResolve();
}

void Oran7MediaClient::playNetworkSong(qint64 songId, const QString& fallbackUrl, bool isVip)
{
    if (m_playbackController->isShuttingDown()) return;
    auto track = m_playback->currentTrack();
    const bool qqMusic = track.provider == "qqmusic";
    const bool networkUrl = isNetworkUrl(fallbackUrl);
    const qint64 legacySongId = !qqMusic && songId <= 0 && networkUrl
        ? Oran7NetworkSongResolver::extractSongId(fallbackUrl) : 0;
    if (!qqMusic) {
        track.path = fallbackUrl;
        track.songId = songId > 0 ? songId : qMax<qint64>(0, legacySongId);
    }
    // CDN 地址可能没有曲目 ID。使用播放器实例创建时绑定的曲目身份判断暂停。
    const auto beforeToggle = m_networkResolver->generation();
    if (m_playbackController->toggleMusicTrack(track.playbackIdentity())) {
        if (!qqMusic && m_networkResolver->isCurrent(beforeToggle))
            m_networkResolver->retainCurrentSong(track.songId);
        return;
    }
    resetNetworkPlayRequest();
    const quint64 networkGeneration = m_networkResolver->generation();
    const quint64 trackRevision = m_playback->trackRevision();
    const auto currentRequest = [this, networkGeneration, trackRevision] {
        return !m_playbackController->isShuttingDown() && m_networkResolver->isCurrent(networkGeneration)
            && m_playback->trackRevision() == trackRevision;
    };
    const bool waitsForNetwork = qqMusic
        || (songId > 0 && isVip && (fallbackUrl.isEmpty() || networkUrl)) || legacySongId > 0;
    if (waitsForNetwork) {
        // 等待新地址时让旧实例失效，防止旧曲目的结束或错误通知推进新队列。
        m_playbackController->stop();
        if (!currentRequest()) return;
    }
    if (!m_playbackController->hasPlayer()) m_playback->beginOpening(fallbackUrl);
    if (!currentRequest()) return;
    if (qqMusic) m_qqMusicService->resolve(track);
    else m_networkResolver->resolve(songId, fallbackUrl, isVip);
}

void Oran7MediaClient::onPlaybackOpenFailed()
{
    if (!m_playbackController->isMusicPlayback()) return;
    if (m_playback->currentTrack().provider == "qqmusic")
        m_qqMusicService->playbackOpenFailed(m_playback->currentTrack(), m_playbackController->source());
    else m_networkResolver->playbackOpenFailed(m_playbackController->source(), currentSongId());
}

void Oran7MediaClient::saveWindowSize(QQmlApplicationEngine &engine)
{
    m_configBinding->saveWindowSize(engine);
}

void Oran7MediaClient::saveWindowPosition(QQmlApplicationEngine &engine)
{
    m_configBinding->saveWindowPosition(engine);
}

void Oran7MediaClient::saveVolume()
{
    m_configBinding->saveVolume(m_playback->volume());
}

bool Oran7MediaClient::restoreConfiguration(QQmlApplicationEngine& engine)
{
    restoreWindowPosition(engine);
    restoreWindowSize(engine);
    const auto directory = createAppDirectories();
    if (directory.isEmpty()) return false;
    m_tracks->restoreIntegratedTracks(m_configBinding->integratedMusic());
    restoreLocalMusicOrder();
    scanLocalMusic(directory);
    restoreFocusedMusic();
    restoreVolume();
    m_audioEffects->loadFromConfig(m_configBinding->audio());
    m_audioSaveReady = true;
    m_musicQueue->setRoamFilterLiked(m_configBinding->roamFilterLiked());
    loadScreenCaptureSettings();
    return true;
}

void Oran7MediaClient::saveConfiguration(QQmlApplicationEngine& engine)
{
    m_videoHistory->captureProgress();
    m_videoHistory->flush();
    saveFocusedMusic();
    saveLocalMusicOrder();
    saveVolume();
    m_configBinding->saveAudio(m_audioEffects->toConfig());
    saveWindowSize(engine);
    saveWindowPosition(engine);
}

void Oran7MediaClient::toggleTrackLike(const QVariantMap& fields)
{
    const auto track = Oran7Track::fromVariantMap(fields);
    if (!track) return;
    if (track->provider == "qqmusic") m_qqMusicService->toggleLike(track->toVariantMap());
    else m_cloudMusic->toggleLike(fields);
}
void Oran7MediaClient::toggleTrackIntegration(const QVariantMap& fields)
{
    const auto track = Oran7Track::fromVariantMap(fields);
    if (!track) return;
    if (m_tracks->isIntegrated(track->songId, {}, track->path))
        m_tracks->removeIntegratedTrack(track->songId, {}, track->path);
    else m_tracks->addIntegratedTrack(fields);
}
