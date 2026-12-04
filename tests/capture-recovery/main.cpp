#include "Oran7ScreenCapture.h"
#include "Oran7DesktopCaptureWorker.h"
#include "Oran7RecordingBackend.h"
#include "Oran7AudioCaptureBackend.h"
#include <QScopeGuard>
#include "Live/Oran7LiveBackend.h"
#include "Oran7AppConfigManager.h"
#include "Oran7CaptureSceneStore.h"
#include "Oran7CaptureSceneSources.h"
#include "Oran7WindowCaptureWorker.h"
#include <QGuiApplication>
#include <QSignalSpy>
#include <QTest>
#include <QElapsedTimer>
#include <cstdio>
#include <cstdlib>
#include <QTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QImage>
#include <algorithm>

static std::mutex liveAudioProbeMutex;
static std::shared_ptr<Oran7LiveAudioControl> liveAudioProbe;
static std::atomic_bool forceLiveFailure{false};
static std::atomic_int outputFinishDelay{0};
// 退出审计：后台不依赖 GUI 消息，输出尾段结束前采集源必须存活。
static std::atomic_bool shutdownAudit{false}, shutdownPreparing{false};
static std::atomic_bool shutdownRecordEntered{false}, shutdownLiveEntered{false};
static std::atomic_bool shutdownRecordCancelled{false}, shutdownRecordDone{false}, shutdownLiveDone{false};
static std::atomic_bool shutdownOrderOk{true};
QString Oran7LiveBackend::run(const Oran7LiveConfig&,std::shared_ptr<Oran7RecordingFeed>,
                            const std::atomic_bool& cancelled,const Oran7RecordingCallbacks& cb, std::shared_ptr<Oran7LiveAudioControl> control, std::shared_ptr<Oran7AudioCaptureFeed> audioFeed) {
    if(audioFeed){const auto error=Oran7AudioCaptureBackend::waitReady(audioFeed,cancelled);if(!error.isEmpty() || cancelled.load())return error;}
    {std::lock_guard<std::mutex> lock(liveAudioProbeMutex);liveAudioProbe=std::move(control);}
    shutdownLiveEntered=true;
    if (!shutdownPreparing.load()) cb.started({});
    while(!cancelled.load()){if(forceLiveFailure.load())return QStringLiteral("RTMP 发送失败、超时或已取消");QThread::msleep(1);}
    if (outputFinishDelay.load()) { cb.stopping(); QThread::msleep(outputFinishDelay.load()); }
    if (shutdownAudit.load()) {
        for(int i=0;i<300 && !shutdownRecordCancelled.load();++i) QThread::msleep(1);
        if(!shutdownRecordCancelled.load()) shutdownOrderOk=false;
        shutdownLiveDone=true;
        cb.started({});cb.statistics({{"late",true}}); // 退出后的迟到消息不能复活会话。
    }
    return {};
}
static std::atomic_int audioCaptureStarts{0}, audioCaptureActive{0}, audioCaptureMax{0};
static std::atomic_int audioCaptureFailure{0};
static std::mutex audioSourceProbeMutex;
static std::shared_ptr<Oran7AudioCaptureFeed> audioSourceProbe;
void Oran7AudioEncoder::pushFrame(AVFrame* frame) { av_frame_free(&frame); }
QString Oran7AudioCaptureBackend::run(std::shared_ptr<Oran7AudioCaptureFeed> feed,
    std::shared_ptr<Oran7LiveAudioControl> control,const std::atomic_bool& cancel,const Oran7RecordingCallbacks& cb)
{
    ++audioCaptureStarts;const int count=++audioCaptureActive;audioCaptureMax.store(std::max(count,audioCaptureMax.load()));
    int error=0;
    const auto guard=qScopeGuard([&]{
        if(shutdownAudit.load() && (!shutdownRecordDone.load() || !shutdownLiveDone.load())) shutdownOrderOk=false;
        QThread::msleep(30);feed->close(error);--audioCaptureActive;
    });
    {std::lock_guard<std::mutex> lock(audioSourceProbeMutex);audioSourceProbe=feed;}
    if(cancel.load())return {};
    if(audioCaptureFailure.load()) {error=audioCaptureFailure.load();return errorMessage(error);}
    feed->setOrigin(Oran7WasapiAudioWorker::clockNow100ns());
    auto* f=av_frame_alloc();f->format=AV_SAMPLE_FMT_S16;f->sample_rate=48000;f->nb_samples=480;f->pts=0;
    av_channel_layout_default(&f->ch_layout,2);av_frame_get_buffer(f,0);memset(f->data[0],0,1920);feed->submit(f);
    cb.started({});
    while(!cancel.load())QThread::msleep(2);
    return {};
}
static std::atomic_int starts{0}, mode{0}, destructorDelay{0}, liveWorkers{0}, maxWorkers{0};
static std::atomic<Oran7DesktopCaptureWorker*> latest{nullptr};
// worker 在 GUI 线程构造，记录真实传入的输出与帧率；不创建设备。
static std::vector<std::pair<int, int>> captureRates;
static std::map<int, std::pair<int, std::weak_ptr<Oran7CaptureControl>>> desktopControls;
static int desktopRate(int outputIndex)
{
    const auto it = desktopControls.find(outputIndex);
    if (it == desktopControls.end())
        return 0;
    if (const auto control = it->second.second.lock())
    {
        const int requested = control->desktopFps.load();
        return requested > 0 ? requested : it->second.first;
    }
    return 0;
}
static QVariantList outputs{QVariantMap{{"outputIndex", 0}, {"attached", true}, {"deviceName", "DISPLAY-A"}}};
QVariantList oran7FixtureMonitors()
{
    return outputs;
}
Oran7DesktopCaptureWorker::Oran7DesktopCaptureWorker(std::function<void(AVFrame*)> submitFrame, int outputIndex,
                                                     bool drawMouse, int fps)
    : m_submitFrame(std::move(submitFrame)), m_outputIndex(outputIndex), m_drawMouse(drawMouse), m_fps(fps)
{
    const int live = ++liveWorkers;
    captureRates.emplace_back(outputIndex, fps);
    desktopControls[outputIndex] = {fps, m_control};
    maxWorkers.store(qMax(maxWorkers.load(), live));
}
Oran7DesktopCaptureWorker::~Oran7DesktopCaptureWorker()
{
    Q_ASSERT(thread() == QThread::currentThread());
    QThread::msleep(destructorDelay.load());
    stop();
    cleanup();
    --liveWorkers;
}
void Oran7DesktopCaptureWorker::stop()
{
    m_control->stopRequested.store(true);
}
void Oran7DesktopCaptureWorker::cleanup()
{
    if(shutdownAudit.load() && (!shutdownRecordDone.load() || !shutdownLiveDone.load())) shutdownOrderOk=false;
    m_recordingFeed->close();
}
void Oran7DesktopCaptureWorker::start()
{
    latest.store(this);
    const int number = ++starts;
    const int behavior = mode.load();
    if (m_control->stopRequested.load())
        return;
    if (behavior == 4)
    {
        // 模拟不可即时取消的驱动调用，并故意发送已退役的通知。
        QThread::msleep(180);
        emit firstFrameReady();
        emit errorOccurred("stale driver error");
        return;
    }
    if (behavior == 2 || behavior == 7 || (behavior == 6 && m_fps == 120) || (behavior == 1 && number == 2))
    {
        emit errorOccurred("temporary DDA initialization failure");
        return;
    }
    emit started();
    if (behavior == 3 || (behavior == 1 && number == 1))
    {
        emit captureInvalidated("output changed");
        emit stopped();
    }
    else if (behavior != 5)
        emit firstFrameReady();
}
static std::mutex recordingAudioProbeMutex;
static std::shared_ptr<Oran7LiveAudioControl> recordingAudioProbe;
QString Oran7RecordingBackend::run(const Oran7RecordingConfig&, std::shared_ptr<Oran7RecordingFeed> feed,
                                   const std::atomic_bool& cancelled, const Oran7RecordingCallbacks& cb, std::shared_ptr<Oran7LiveAudioControl> control, std::shared_ptr<Oran7AudioCaptureFeed> audioFeed)
{
    if(audioFeed){const auto error=Oran7AudioCaptureBackend::waitReady(audioFeed,cancelled);if(!error.isEmpty() || cancelled.load())return error;}
    { std::lock_guard<std::mutex> lock(recordingAudioProbeMutex); recordingAudioProbe=std::move(control); }
    shutdownRecordEntered=true;
    if (!shutdownPreparing.load()) cb.started({});
    while (!cancelled.load())
        QThread::msleep(1);
    if (outputFinishDelay.load()) { cb.stopping(); QThread::msleep(outputFinishDelay.load()); }
    if(shutdownAudit.load()) {
        shutdownRecordCancelled=true;
        QThread::msleep(60); // 模拟无需 GUI 的混音尾段/文件收尾。
        if(!feed->snapshot().alive || !audioFeed || !audioFeed->snapshot().alive) shutdownOrderOk=false;
        shutdownRecordDone=true;
        cb.started({});cb.stopping();
    }
    return {};
}
QVariantMap Oran7RecordingBackend::settings(const Oran7RecordingConfig&)
{
    return {};
}
QString Oran7RecordingBackend::apply(const QVariantMap& values, Oran7RecordingConfig* config)
{
    if (values.contains("fps"))
        config->fps = values.value("fps").toInt();
    return {};
}

static int checks = 0;
static void check(bool good, const char* label)
{
    if (!good)
    {
        std::fprintf(stderr, "FAIL: %s\n", label);
        std::exit(1);
    }
    ++checks;
}
template <class F> void until(F ready)
{
    QElapsedTimer elapsed;
    elapsed.start();
    while (!ready() && elapsed.elapsed() < 5000)
        QTest::qWait(2);
    check(ready(), "expected event completed");
}
static void invalidate(Oran7DesktopCaptureWorker* worker, const QString& reason)
{
    QMetaObject::invokeMethod(
        worker,
        [worker, reason]
        {
            emit worker->captureInvalidated(reason);
            emit worker->stopped();
        },
        Qt::QueuedConnection);
}
#include "async-cases.h"

static void sceneStoreChecks()
{
    QTemporaryDir directory;
    check(directory.isValid(), "scene storage test uses a temporary directory");
    const auto path = directory.filePath("capture-scenes.json");
    Oran7CaptureSceneStore first(path);
    check(first.load().value("ok").toBool() && !QFile::exists(path), "missing scene file starts empty");
    const QVariantMap transform{{"fit", true}, {"geometry", QVariantList{0.32, 0.4, 0.5, 0.6}},
        {"crop", QVariantList{0.1, 0.25, 0.75, 0.5}}, {"scale", 0.75}, {"quarterTurns", 1}, {"mirrored", true}};
    const QVariantMap window{{"kind", "window"}, {"name", "Document"}, {"executable", "C:/Apps/Editor.exe"},
        {"windowClass", "EditorWindow"}, {"width", 840}, {"height", 640}, {"transform", transform}};
    const QVariantMap display{{"kind", "display"}, {"name", "Monitor"}, {"monitorPath", "PERSISTENT-DISPLAY-KEY"},
        {"width", 1920}, {"height", 1080}, {"transform", transform}};
    const QVariantMap image{{"kind", "image"}, {"name", "test.png"}, {"file", directory.filePath("test.png")},
        {"width", 128}, {"height", 96}, {"hidden", true}, {"locked", true}, {"transform", transform}};
    const QVariantMap blank{{"id", "first"}, {"name", "First"}, {"sources", QVariantList{}}};
    const QVariantMap mixed{{"id", "second"}, {"name", "Second"}, {"sources", QVariantList{display, window, image}}};
    QVariantMap library{{"active", "second"}, {"scenes", QVariantList{blank, mixed}}};
    check(first.save(library).value("ok").toBool(), "save a mixed scene and active scene ID");
    Oran7CaptureSceneStore reopened(path);
    auto restored = reopened.load().value("library").toMap();
    const auto sources = restored.value("scenes").toList().last().toMap().value("sources").toList();
    check(restored.value("active") == "second" && sources.size() == 3 && sources[0].toMap().value("kind") == "display" &&
          sources[1].toMap().value("kind") == "window" && sources[1].toMap().value("transform").toMap() == transform &&
          sources[2].toMap() == image,
          "restart restores all source kinds, stacking, transforms and source flags");
    QVariantMap limitedDisplay(display), limitedWindow(window);
    limitedDisplay["captureFps"] = 30;
    limitedWindow["captureFps"] = 120;
    auto ratedScene = mixed;
    ratedScene["sources"] = QVariantList{limitedDisplay, limitedWindow, image};
    auto ratedLibrary = library;
    ratedLibrary["scenes"] = QVariantList{blank, ratedScene};
    check(first.save(ratedLibrary).value("ok").toBool(), "save independent display and window FPS");
    Oran7CaptureSceneStore ratedReopened(path);
    const auto ratedSources = ratedReopened.load().value("library").toMap().value("scenes").toList().last().toMap()
                                  .value("sources").toList();
    check(ratedSources[0].toMap().value("captureFps").toInt() == 30 &&
              ratedSources[1].toMap().value("captureFps").toInt() == 120,
          "restart restores independent source frame rates");
    for (const QVariant& invalid : {QVariant(-1), QVariant(241), QVariant(59.5), QVariant("60"), QVariant(true)})
    {
        auto badSource = limitedDisplay;
        badSource["captureFps"] = invalid;
        auto badScene = mixed;
        badScene["sources"] = QVariantList{badSource};
        auto badLibrary = library;
        badLibrary["scenes"] = QVariantList{blank, badScene};
        check(!first.save(badLibrary).value("ok").toBool(), "invalid source FPS cannot overwrite scene configuration");
    }
    library["active"] = "first";
    check(first.save(library).value("ok").toBool(), "switching scenes updates the active ID");
    restored["active"] = "second";
    restored["extra"] = true;
    check(!reopened.save(restored).value("ok").toBool(), "a stale instance cannot overwrite a more recent scene file");
    {
        QFile corrupt(path);
        check(corrupt.open(QIODevice::WriteOnly | QIODevice::Truncate) && corrupt.write("broken-scene-data") == 17,
              "write the isolated damaged scene fixture");
    }
    Oran7CaptureSceneStore damaged(path);
    check(!damaged.load().value("ok").toBool() && !damaged.save(library).value("ok").toBool(),
          "damaged data is protected from automatic overwrite");
    QFile verify(path);
    check(verify.open(QIODevice::ReadOnly) && verify.readAll() == "broken-scene-data", "damaged file remains intact");
    QVariantMap candidate(window);
    candidate["token"] = "new-runtime-handle";
    candidate["executable"] = "c:/apps/editor.exe";
    QVariantMap unrelated(candidate);
    unrelated["name"] = "Another document";
    check(oran7MatchCaptureWindow(window, {unrelated}).isEmpty() &&
          oran7MatchCaptureWindow(window, {unrelated, candidate}) == "new-runtime-handle",
          "a missing window waits and a matching reopened window resolves a new handle");
    QVariantMap duplicate(candidate);
    duplicate["token"] = "ambiguous-handle";
    check(oran7MatchCaptureWindow(window, {candidate, duplicate}).isEmpty(), "ambiguous same-title windows remain pending");
}

int main(int argc, char** argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    sceneStoreChecks();
    D3D11VideoItem item;
    auto& config = Oran7AppConfigManager::ins();
    auto saved = config.snapshot();
    saved.recording.fps = 60;
    saved.capture.fps = 60;
    config.updateConfig(saved);
    {
        Oran7ScreenCaptureController capture;
        check(!capture.applyRecordingSettings({{"fps", 120}}).value("ok").toBool(),
              "backend rejects output FPS above applied capture");
        check(config.snapshot().recording.fps == 60, "rejected FPS does not persist");
        check(capture.applyRecordingSettings({{"fps", 30}}).value("ok").toBool(), "backend accepts lower output FPS");
        check(!capture.applyCaptureSettings(0, 20, true, false).value("ok").toBool(),
              "backend rejects capture FPS below saved output before device enumeration");
        saved = config.snapshot();
        saved.recording.fps = 120;
        config.updateConfig(saved);
        QSignalSpy errors(&capture, &Oran7ScreenCaptureController::errorOccurred);
        check(!capture.startRecording() && errors.size() == 1, "legacy inconsistent FPS cannot start recording");
        saved.recording.fps = 60;
        config.updateConfig(saved);
    }
    {
        mode = 1;
        starts = 0;
        Oran7ScreenCaptureController capture;
        capture.setVideoItem(&item);
        QSignalSpy errors(&capture, &Oran7ScreenCaptureController::errorOccurred);
        QSignalSpy stopped(&capture, &Oran7ScreenCaptureController::stopped);
        check(capture.start(), "preview accepts start");
        until([] { return starts == 3; });
        QTest::qWait(30);
        check(errors.isEmpty(), "recoverable loss and temporary initialization failure do not become fatal");
        check(stopped.isEmpty(), "old queued stopped cannot stop recovery");
        // 首帧后再次切换，预算应重新开始，预览仍可恢复。
        mode = 0;
        invalidate(latest.load(), "second display change");
        until([] { return starts == 4; });
        QTest::qWait(30);
        check(stopped.isEmpty(), "second display change does not latch stopped state");
        check(capture.applyAudioSettings({{"audioEnabled",true},{"microphoneEnabled",true},{"systemVolume",35},{"microphoneVolume",65}}).value("ok").toBool(),"save audio preset before creating recording generation");
        check(capture.startRecording(), "recording accepts start with recovered worker");
        until([&] { return capture.isRecording(); });
        {
            std::lock_guard<std::mutex> lock(recordingAudioProbeMutex);
            check(recordingAudioProbe && recordingAudioProbe->get().microphoneEnabled && recordingAudioProbe->get().microphoneVolume==65 && recordingAudioProbe->get().systemVolume==35,
                  "initial recording control loads saved microphone and gain before worker starts");
        }

        check(capture.previewAudioSettings({{"audioEnabled",false},{"microphoneEnabled",true},{"systemVolume",30},{"microphoneVolume",72}}).value("ok").toBool(),"local recording allows realtime shared audio changes");
        check(capture.applyAudioSettings({{"audioEnabled",false},{"microphoneEnabled",true},{"systemVolume",30},{"microphoneVolume",72}}).value("ok").toBool() && !config.snapshot().recording.audioEnabled && config.snapshot().live.microphoneVolume==72,
              "local audio settings persist together with legacy system switch");
        const auto oldAudio=config.snapshot();config.saveFails=true;
        check(!capture.applyAudioSettings({{"microphoneVolume",10}}).value("ok").toBool() && config.snapshot().live.microphoneVolume==oldAudio.live.microphoneVolume,"failed local audio save restores snapshot");
        config.saveFails=false;
        check(!capture.applyAudioSettings({{"microphoneVolume",101}}).value("ok").toBool() && !capture.applyAudioSettings({{"fps",30}}).value("ok").toBool(),"audio endpoint rejects invalid volume and video fields");
        check(capture.isRecording(),"audio edits preserve recording state");
        std::shared_ptr<Oran7LiveAudioControl> activeAudio;
        {std::lock_guard<std::mutex> lock(recordingAudioProbeMutex);activeAudio=recordingAudioProbe;}
        check(activeAudio && activeAudio->get().microphoneVolume==72 && activeAudio->get().microphoneEnabled,
              "recording backend retains the same control snapshot after started callback and gain edits");
        check(capture.previewAudioSettings({{"audioEnabled",true},{"microphoneEnabled",true},{"systemVolume",40},{"microphoneVolume",60}}).value("ok").toBool(),"both source levels can be previewed in recording");
        check(activeAudio->get().microphoneVolume==60 && activeAudio->get().systemVolume==40,"hot gain reaches actual recording control");
        activeAudio->publishLevels({Oran7AudioSourceLevel{.5f,false},Oran7AudioSourceLevel{.95f,true}});
        until([&]{return capture.audioLevels().value("microphoneFullScale").toBool();});
        check(capture.audioLevels().value("active").toBool() && capture.audioLevels().value("systemPeak").toDouble()>.49,"recording meters read real control snapshot independently of statistics");

        invalidate(latest.load(), "display changed during recording");
        until([&] { return !capture.recordingBusy(); });
        check(!capture.audioLevels().value("active").toBool() && capture.audioLevels().value("systemPeak").toDouble()==0,"recording end clears peak display");
        until([] { return starts == 5; });
        check(errors.size() == 1 && errors.first().first().toString().contains(QString::fromUtf8("已停止录制")),
              "recording is closed with explanation instead of rebinding its feed");
        capture.stop();
        const int count = starts;
        QTest::qWait(350);
        check(starts == count, "explicit stop cancels recovery");
    }
    {
        mode = 3;
        starts = 0;
        Oran7ScreenCaptureController capture;
        capture.setVideoItem(&item);
        QSignalSpy errors(&capture, &Oran7ScreenCaptureController::errorOccurred);
        QSignalSpy stopped(&capture, &Oran7ScreenCaptureController::stopped);
        capture.start();
        until([&] { return !errors.isEmpty(); });
        check(starts == 9, "no-frame invalidation has finite eight-rebuild budget");
        check(stopped.size() == 1, "retry exhaustion stops exactly once");
        const int count = starts;
        QTest::qWait(350);
        check(starts == count, "retry exhaustion leaves no pending restart");
        mode = 0;
        check(capture.start(), "manual start after exhaustion");
        until([&] { return starts == count + 1; });
        capture.stop();
    }
    {
        mode = 2;
        starts = 0;
        Oran7ScreenCaptureController capture;
        capture.setVideoItem(&item);
        QSignalSpy errors(&capture, &Oran7ScreenCaptureController::errorOccurred);
        capture.start();
        until([&] { return errors.size() == 1; });
        QTest::qWait(350);
        check(starts == 1, "ordinary initial failure does not enter display recovery");
    }
    {
        mode = 0;
        starts = 0;
        Oran7ScreenCaptureController capture;
        capture.setVideoItem(&item);
        capture.start();
        until([] { return starts == 1; });
        QTest::qWait(20);
        QPointer<Oran7DesktopCaptureWorker> worker = latest.load();
        invalidate(worker, "cancel pending recovery");
        until([&] { return worker.isNull(); });
        capture.stop();
        QTest::qWait(350);
        check(starts == 1, "stop during delay cannot resurrect preview");
    }
    {
        mode = 0;
        starts = 0;
        outputs = {QVariantMap{{"outputIndex", 1}, {"attached", true}, {"deviceName", "DISPLAY-B"}}};
        saved = config.snapshot();
        saved.capture.outputIndex = 1;
        saved.capture.fps = 60;
        config.updateConfig(saved);
        Oran7ScreenCaptureController capture;
        capture.setVideoItem(&item);
        capture.loadCaptureSettings();
        capture.start();
        until([] { return starts == 1; });
        QTest::qWait(20);
        // 同一物理输出从序号 1 变为 0，重建必须刷新，不能重复使用旧序号。
        outputs = {QVariantMap{{"outputIndex", 0}, {"attached", true}, {"deviceName", "DISPLAY-B"}}};
        invalidate(latest.load(), "output index changed");
        until([] { return starts == 2; });
        QTest::qWait(20);
        check(capture.captureSettings().value("outputIndex").toInt() == 0,
              "topology change remaps surviving display to raw index zero");
        check(config.snapshot().capture.outputIndex == 0, "remapped source persists");
        outputs = {QVariantMap{{"outputIndex", 0}, {"attached", true}, {"deviceName", "DISPLAY-A"}},
                   QVariantMap{{"outputIndex", 4}, {"attached", true}, {"deviceName", "DISPLAY-B"}}};
        invalidate(latest.load(), "source index reused");
        until([] { return starts == 3; });
        QTest::qWait(20);
        check(capture.captureSettings().value("outputIndex").toInt() == 4, "device identity wins over reused index");
        check(!capture.applyCaptureSettings(1, 60, true, false).value("ok").toBool(),
              "missing raw index rejected despite being below list size");
        outputs.push_back(QVariantMap{{"outputIndex", 7}, {"attached", false}, {"deviceName", "DISPLAY-C"}});
        check(!capture.applyCaptureSettings(7, 60, true, false).value("ok").toBool(), "detached source rejected");
        capture.stop();
        QSignalSpy applied(&capture, &Oran7ScreenCaptureController::captureApplyFinished);
        const auto result = capture.applyCaptureSettings(4, 60, true, false);
        check(result.value("ok").toBool() && result.value("pending").toBool(),
              "apply unchanged settings restarts failed preview with sparse raw index");
        until([&] { return applied.size() == 1; });
        check(applied.first().first().toBool(), "restart apply confirms asynchronously");
        const int count = starts;
        check(capture.restartPreview(), "explicit reconnect accepted");
        until([&] { return starts == count + 1; });
        QTest::qWait(20);
        check(capture.startRecording(), "recording starts after reconnect");
        until([&] { return capture.recordingBusy(); });
        check(!capture.restartPreview(), "reconnect cannot interrupt active recording");
        capture.stop();
        until([&] { return !capture.recordingBusy(); });
        outputs.clear();
        check(!capture.applyCaptureSettings(4, 60, true, false).value("ok").toBool(),
              "empty topology rejects stale setting");
        check(capture.restartPreview(), "reconnect waits for temporary empty topology");
        outputs = {QVariantMap{{"outputIndex", 2}, {"attached", true}, {"deviceName", "DISPLAY-D"}}};
        until([&] { return starts == count + 2; });
        QTest::qWait(20);
        check(capture.captureSettings().value("outputIndex").toInt() == 2,
              "missing display falls back to attached raw output after topology returns");
        capture.stop();
    }
    {
        mode=0;
        auto settings=config.snapshot();settings.live={"custom","rtmp://example.test/live","FICTIONAL",1920,1080,60,6000,true};
        settings.recording.fps=30;config.updateConfig(settings);
        Oran7ScreenCaptureController capture;capture.setVideoItem(&item);
        check(capture.start(),"live preview starts");
        until([&]{return capture.previewStateName()=="Running";});
        check(capture.startLive(),"independent live session starts from running preview");
        until([&]{return capture.liveBusy();});
        check(capture.startRecording() && !capture.restartPreview(),"live permits local recording but blocks destructive preview restart");
        until([&]{return capture.isRecording();});
        check(capture.liveBusy(),"starting recording keeps live active");
        capture.stopRecording();until([&]{return !capture.recordingBusy();});
        check(capture.liveBusy(),"stopping recording keeps live active");
        check(!capture.applyLiveSettings({{"fps",30}}).value("ok").toBool(),"live parameters locked while streaming");
        check(!capture.applyCaptureSettings(2,60,true,false).value("ok").toBool(),"capture parameters locked while streaming");
        until([&]{return capture.liveSession()->property("state").toString()=="Streaming";});
        check(capture.previewLiveAudioSettings({{"microphoneEnabled",true},{"microphoneVolume",65},{"systemVolume",25}}).value("ok").toBool(), "audio gains update during live without config writes");
        {
            std::lock_guard<std::mutex> lock(liveAudioProbeMutex);
            check(bool(liveAudioProbe),"live backend holds active audio control");
            liveAudioProbe->publishLevels({Oran7AudioSourceLevel{.2f,false},Oran7AudioSourceLevel{.9f,true}});
        }
        until([&]{return capture.audioLevels().value("microphoneFullScale").toBool();});
        check(capture.audioLevels().value("active").toBool() && capture.audioLevels().value("microphonePeak").toDouble()>.89,"streaming meter reads live session mailbox");
        check(capture.applyLiveSettings({{"microphoneEnabled",true},{"microphoneVolume",65},{"systemVolume",25}}).value("ok").toBool() && config.snapshot().live.microphoneEnabled && config.snapshot().live.microphoneVolume==65,
              "audio-only settings save while streaming");
        check(!capture.previewLiveAudioSettings({{"microphoneVolume",101}}).value("ok").toBool() && !capture.previewLiveAudioSettings({{"microphoneEnabled",1}}).value("ok").toBool(), "invalid live audio level and bool types rejected");
        capture.stopLive();until([&]{return !capture.liveBusy();});
        const auto before=config.snapshot();config.saveFails=true;
        check(!capture.applyLiveSettings({{"bitrateKbps",4000}}).value("ok").toBool() && config.snapshot().live.bitrateKbps==before.live.bitrateKbps,
              "failed live save rolls back settings");config.saveFails=false;
        check(capture.applyLiveSettings({{"fps",30},{"bitrateKbps",4000}}).value("ok").toBool() && config.snapshot().recording.fps==30,
              "live settings save without rewriting recording options");
        check(capture.startLive(),"live can retry after ordinary stop");capture.stop();
        until([&]{return !capture.liveBusy();});
    }
    {
        auto options=config.snapshot();options.recording.mode=0;options.recording.fps=60;options.live.fps=60;
        options.capture.fps=60;config.updateConfig(options);
        mode=0;
        Oran7ScreenCaptureController capture;capture.setVideoItem(&item);
        check(capture.start(),"video preview for persistent audio source fixture");
        until([&]{return capture.previewStateName()=="Running";});
        check(capture.applyAudioSettings({{"audioEnabled",true},{"microphoneEnabled",true},{"systemVolume",40},{"microphoneVolume",60}}).value("ok").toBool(),"set idle monitor source settings");
        capture.setAudioMonitoringEnabled(true);
        until([&]{return capture.audioLevels().value("active").toBool();});
        const int opened=audioCaptureStarts.load();
        std::shared_ptr<Oran7AudioCaptureFeed> original;
        {std::lock_guard<std::mutex> lock(audioSourceProbeMutex);original=audioSourceProbe;}
        check(!capture.recordingBusy() && !capture.liveBusy() && audioCaptureActive.load()==1,"idle monitoring never starts output sessions");
        check(capture.startRecording(),"recording taps persistent audio source");until([&]{return capture.isRecording();});
        check(audioCaptureStarts.load()==opened && original->snapshot().alive,"recording does not reopen the audio source");
        check(capture.startLive(),"RTMP may start while recording is already active");
        until([&]{return capture.liveSession()->property("state").toString()=="Streaming";});
        check(capture.isRecording() && audioCaptureStarts.load()==opened,"two output sessions share one audio source");
        forceLiveFailure=true;until([&]{return !capture.liveBusy();});
        check(capture.isRecording() && audioCaptureStarts.load()==opened,"RTMP failure does not stop recording or shared capture");
        forceLiveFailure=false;
        check(capture.startLive(),"RTMP may retry while recording continues");
        until([&]{return capture.liveSession()->property("state").toString()=="Streaming";});

        capture.stopLive();until([&]{return !capture.liveBusy();});
        check(capture.isRecording(),"stopping RTMP keeps local recording active");
        capture.stopRecording();until([&]{return !capture.recordingBusy();});
        check(capture.audioLevels().value("active").toBool() && original->snapshot().alive,"idle meters continue after recording stops");
        check(capture.startLive(),"streaming taps the same persistent audio source");
        until([&]{return capture.liveSession()->property("state").toString()=="Streaming";});
        check(audioCaptureStarts.load()==opened,"RTMP start reuses capture devices");
        capture.setAudioMonitoringEnabled(false);
        check(original->snapshot().alive,"leaving workspace keeps active output audio source alive");
        capture.stopLive();until([&]{return !capture.liveBusy() && audioCaptureActive.load()==0;});
        check(!capture.audioLevels().value("active").toBool(),"hidden idle workspace releases capture and clears meters");
        capture.setAudioMonitoringEnabled(true);until([&]{return capture.audioLevels().value("active").toBool();});
        capture.setAudioMonitoringEnabled(false);QCoreApplication::processEvents();
        check(capture.startRecording(),"output can start while old idle source is retiring");
        until([&]{return capture.isRecording();});
        check(audioCaptureMax.load()==1,"rapid source transitions never overlap capture generations");
        capture.stopRecording();until([&]{return !capture.recordingBusy() && audioCaptureActive.load()==0;});
        audioCaptureFailure=int(Oran7AudioMixPipeline::Error::Microphone);
        capture.setAudioMonitoringEnabled(true);
        until([&]{return !capture.audioLevels().value("error").toString().isEmpty();});
        const int failedStarts=audioCaptureStarts.load();QTest::qWait(80);
        check(audioCaptureStarts.load()==failedStarts,"failed detection does not retry in a loop");
        capture.setAudioMonitoringEnabled(false);audioCaptureFailure=0;
        capture.setAudioMonitoringEnabled(true);until([&]{return capture.audioLevels().value("active").toBool();});
        capture.shutdown();check(audioCaptureActive.load()==0,"shutdown releases persistent source");
    }
    for(int phase=0;phase<3;++phase) {
        auto options=config.snapshot();options.recording.mode=0;options.recording.fps=60;
        options.live.fps=60;options.live.server="rtmp://example.test/live";options.live.streamKey="FICTIONAL";
        config.updateConfig(options);mode=0;
        shutdownRecordEntered=false;shutdownLiveEntered=false;shutdownRecordCancelled=false;
        shutdownRecordDone=false;shutdownLiveDone=false;shutdownOrderOk=true;shutdownPreparing=phase==1;
        Oran7ScreenCaptureController capture;capture.setVideoItem(&item);capture.start();
        until([&]{return capture.previewStateName()=="Running";});
        check(capture.startRecording() && capture.startLive(),"dual shutdown fixture starts both outputs");
        until([]{return shutdownRecordEntered.load() && shutdownLiveEntered.load();});
        if(phase==0) until([&]{return capture.isRecording() && capture.liveSession()->property("state")=="Streaming";});
        shutdownAudit=true;
        if(phase==2){capture.stopRecording();capture.stopLive();}
        int flushes=0;
        QObject::connect(&capture,&Oran7ScreenCaptureController::settingsFlushRequested,&capture,[&]{
            ++flushes;
            check(capture.applyAudioSettings({{"systemVolume",33}}).value("ok").toBool(),"shutdown flush signal precedes freezing audio settings API");
            capture.shutdown(); // 补交期间重入不能重复发信号或提前关闭源。
        });
        QElapsedTimer elapsed;elapsed.start();capture.shutdown();
        check(flushes==1 && config.snapshot().live.systemVolume==33,"shutdown flush is synchronous and reentrant-safe");
        check(elapsed.elapsed()<1500 && shutdownOrderOk.load(),"shutdown cancels both before waiting and retains sources through file tail");
        check(shutdownRecordDone.load() && shutdownLiveDone.load() && audioCaptureActive.load()==0 && liveWorkers.load()==0,
              "shutdown joins both outputs and releases audio/video workers without GUI event pumping");
        shutdownAudit=false;shutdownPreparing=false;
        QSignalSpy changed(&capture,&Oran7ScreenCaptureController::recordingStateChanged);
        capture.shutdown();QTest::qWait(30);
        check(changed.isEmpty() && !capture.startLive() && !capture.startRecording(),"repeated shutdown and late callbacks cannot restart outputs");
    }
    {
        Oran7ScreenCaptureController capture;capture.setVideoItem(&item);capture.start();
        until([&]{return capture.previewStateName()=="Running";});
        check(capture.startRecording() && capture.startLive(),"immediate quit fixture accepts two output requests");
        // 不处理排队的音频启动：直接在准备请求提交后关闭。
        QElapsedTimer elapsed;elapsed.start();capture.shutdown();
        check(elapsed.elapsed()<1500 && audioCaptureActive.load()==0 && liveWorkers.load()==0,
              "quit before queued audio startup cancels both readiness waits and releases video");
        const auto opened=audioCaptureStarts.load();QTest::qWait(30);
        check(audioCaptureStarts.load()==opened,"queued audio startup cannot run after shutdown");
    }
    asyncChecks(item, config);
    {
        mode = 0;
        auto options = config.snapshot();
        options.capture.outputIndex = 0;
        options.capture.fps = 60;
        options.recording.fps = 30;
        options.recording.mode = 0;
        options.live = {"custom", "rtmp://example.test/live", "FICTIONAL", 1920, 1080, 60, 6000, true};
        config.updateConfig(options);
        outputs = {QVariantMap{{"outputIndex", 0}, {"attached", true}, {"primary", true}, {"deviceName", "DISPLAY-A"}},
                   QVariantMap{{"outputIndex", 2}, {"attached", true}, {"deviceName", "DISPLAY-B"}}};
        Oran7ScreenCaptureController capture;
        capture.setVideoItem(&item);
        capture.loadCaptureSettings();
        check(capture.start(), "start independent source FPS fixture");
        until([&] { return capture.previewStateName() == "Running"; });
        const int primary = capture.addSceneLayer(0);
        const auto beforePrimary = captureRates.size();
        check(capture.setSceneSourceFrameRate(primary, 60) && captureRates.size() == beforePrimary,
              "explicit FPS equal to global reuses the primary capture session");
        check(capture.setSceneSourceFrameRate(primary, 30), "the primary display layer supports its own FPS override");
        check(liveWorkers == 1 && desktopRate(0) == 60 && captureRates.size() == beforePrimary,
              "a slower primary layer samples the existing display session");
        check(capture.setSceneSourceFrameRate(primary, 120) && desktopRate(0) == 120 && liveWorkers == 1,
              "a faster primary layer raises the existing display session rate");
        capture.removeSceneLayer(primary);
        check(desktopRate(0) == 60 && liveWorkers == 1, "removing the override restores the main preview rate");
        const int first = capture.addSceneLayer(2), second = capture.addSceneLayer(2);
        until([&] { return liveWorkers == 2; });
        check(capture.setSceneSourceFrameRate(first, 30), "set a source to 30 FPS without changing the global cap");
        check(desktopRate(2) == 60 && liveWorkers == 2 && capture.captureSettings().value("fps").toInt() == 60,
              "different layer rates still use one desktop worker at the higher rate");
        const auto opened = captureRates.size();
        check(capture.setSceneSourceFrameRate(second, 30), "same physical source may share an independent FPS");
        check(liveWorkers == 2 && desktopRate(2) == 30 && captureRates.size() == opened,
              "reducing both layer rates also reduces the worker rate in place");
        check(!capture.setSceneSourceFrameRate(first, 241) && !capture.setSceneSourceFrameRate(first, -1) &&
                  !capture.setSceneSourceFrameRate(-1, 60), "invalid source FPS or ID is rejected");
        check(capture.setSceneSourceFrameRate(first, 0), "switch one source back to following global FPS");
        check(liveWorkers == 2 && desktopRate(2) == 60, "switching to the global rate keeps one display session");
        check(capture.applyCaptureSettings(0, 120, true, false).value("ok").toBool(), "change the global cap");
        until([&] { return capture.previewStateName() == "Running" && liveWorkers == 2; });
        check(desktopRate(2) == 120, "global changes update the shared acquisition rate");
        check(capture.startRecording() && capture.startLive(), "both output sessions run during a source FPS edit");
        until([&] { return capture.isRecording() && capture.liveBusy(); });
        check(capture.setSceneSourceFrameRate(second, 75), "a source FPS override can change during both outputs");
        capture.removeSceneLayer(first);
        check(liveWorkers == 2 && desktopRate(2) == 75 && capture.isRecording() && capture.liveBusy()
                  && capture.previewStateName() == "Running",
              "source FPS changes leave recording, streaming and the primary capture running");
        capture.stopRecording();
        capture.stopLive();
        until([&] { return !capture.recordingBusy() && !capture.liveBusy(); });
        capture.removeSceneLayer(second);
        until([&] { return liveWorkers == 1; });
        QVariantMap recipe{{"kind", "display"}, {"deviceName", "DISPLAY-B"}, {"captureFps", 75}};
        const auto restored = capture.restoreSceneSource(recipe, {}).value("id").toInt();
        until([&] { return liveWorkers == 2; });
        check(restored > 0 && captureRates.back() == std::make_pair(2, 75),
              "restoring a scene applies its saved source FPS before the worker starts");
        check(capture.setSceneSourceFrameRate(restored, 120), "set explicit source FPS equal to global");
        check(liveWorkers == 2 && desktopRate(2) == 120, "a restored source can change its rate in place");
        const auto beforeSplit = captureRates.size();
        check(capture.applyCaptureSettings(0, 60, true, false).value("ok").toBool(), "lower the global cap");
        until([&] { return capture.previewStateName() == "Running" && liveWorkers == 2; });
        check(std::find(captureRates.begin() + beforeSplit, captureRates.end(), std::make_pair(2, 120)) != captureRates.end(),
              "an explicit value previously equal to global remains explicit after global changes");
        recipe["captureFps"] = 59.5;
        check(!capture.restoreSceneSource(recipe, {}).contains("id"), "invalid saved source FPS cannot create a worker");
        capture.removeSceneLayer(restored);
        until([&] { return liveWorkers == 1; });
        capture.shutdown();
        check(liveWorkers == 0, "all FPS variants release their workers after the sources are removed");
    }
    {
        mode = 0;
        outputs = {QVariantMap{{"outputIndex", 0}, {"attached", true}, {"primary", true}, {"deviceName", "DISPLAY-A"}},
                   QVariantMap{{"outputIndex", 2}, {"attached", true}, {"deviceName", "DISPLAY-B"}}};
        Oran7ScreenCaptureController capture;
        capture.setVideoItem(&item);
        check(capture.start(), "scene controller starts the primary display");
        until([&] { return capture.previewStateName() == "Running"; });
        const int primary = capture.captureSettings().value("outputIndex").toInt();
        const int secondary = primary == 0 ? 2 : 0;
        const int initialStarts = starts.load();
        const int copy = capture.addSceneLayer(primary);
        check(copy > 0 && liveWorkers == 1 && starts == initialStarts, "duplicate primary layer reuses the DDA session");
        const QSignalSpy layerErrors(&capture, &Oran7ScreenCaptureController::sceneLayerError);
        mode = 7;
        const int failing = capture.addSceneLayer(secondary);
        // 先让 worker 析构并置取消标记，再交还 GUI 处理失败通知。
        QThread::msleep(40);
        until([&] { return layerErrors.count() == 1 && liveWorkers == 1; });
        QTest::qWait(100);
        check(failing > 0 && layerErrors.at(0).at(0).toInt() == failing && starts == initialStarts + 1,
              "an auxiliary initialization failure is reported once after worker destruction, without a retry storm");
        mode = 0;
        capture.removeSceneLayer(failing);
        const int first = capture.addSceneLayer(secondary);
        const int second = capture.addSceneLayer(secondary);
        check(first > 0 && second > first, "one display can have independent scene layers");
        until([&] { return starts == initialStarts + 2; });
        check(liveWorkers == 2, "secondary display starts exactly one worker for both layers");
        capture.removeSceneLayer(first);
        check(liveWorkers == 2, "removing a layer keeps its display active for other layers");
        capture.removeSceneLayer(second);
        until([&] { return liveWorkers == 1; });
        check(capture.addSceneLayer(secondary) > 0, "a retiring display can be added again");
        until([&] { return liveWorkers == 2; });
        const auto request = capture.applyCaptureSettings(secondary, capture.captureSettings().value("fps").toInt(), true, false);
        check(request.value("ok").toBool() && request.value("pending").toBool(), "switch primary to a display already in the scene");
        until([&] { return capture.previewStateName() == "Running" && liveWorkers == 2; });
        check(capture.captureSettings().value("outputIndex").toInt() == secondary,
              "primary handoff preserves the auxiliary layer on the former primary display");
        capture.shutdown();
        check(liveWorkers == 0, "shutdown joins all display workers");
    }
    {
        mode = 0;
        auto settings = config.snapshot();
        settings.capture.outputIndex = 0;
        settings.capture.fps = 60;
        settings.recording.mode = 0;
        settings.recording.fps = 30;
        settings.live = {"custom", "rtmp://example.test/live", "FICTIONAL", 1920, 1080, 60, 6000, true};
        config.updateConfig(settings);
        const auto scene = [](bool removed) {
            return QVariantList{QVariantMap{{"id", 0}, {"fit", true}, {"geometry", QRectF(.5, .5, 1, 1)},
                {"scale", 1.0}, {"crop", QRectF(0, 0, 1, 1)}, {"quarterTurns", 0},
                {"mirrored", false}, {"removed", removed}}};
        };
        Oran7ScreenCaptureController capture;
        capture.setVideoItem(&item);
        capture.setSceneLayers(scene(true));
        const auto initialStarts = starts.load();
        check(capture.start(), "empty canvas retains the preview request");
        QTest::qWait(25);
        check(starts == initialStarts && liveWorkers == 0 && capture.previewStateName() == "Idle",
              "empty canvas does not allocate a primary capture worker");
        capture.setSceneLayers(scene(false));
        until([&] { return capture.previewStateName() == "Running"; });
        check(starts == initialStarts + 1, "adding an active source automatically resumes capture");
        QPointer<Oran7DesktopCaptureWorker> retired = latest.load();
        destructorDelay = 80;
        QElapsedTimer elapsed;
        elapsed.start();
        capture.setSceneLayers(scene(true));
        check(elapsed.elapsed() < 30, "last-source removal never waits for worker destruction on GUI thread");
        until([&] { return capture.previewStateName() == "Idle" && liveWorkers == 0; });
        destructorDelay = 0;
        check(!retired, "empty canvas retires the worker rather than merely hiding its render item");
        const auto beforeCancel = starts.load();
        check(capture.startRecording() && capture.recordingBusy() && capture.recordingStateName() == "Preparing",
              "recording from an idle empty canvas queues an asynchronous wake request");
        capture.stopRecording();
        check(capture.startLive() && capture.liveBusy(), "live output can also queue capture wakeup");
        capture.stopLive();
        QTest::qWait(30);
        check(starts == beforeCancel && !capture.recordingBusy() && !capture.liveBusy(),
              "cancelling queued outputs does not resurrect empty capture");
        check(capture.startRecording() && capture.startLive(), "empty canvas accepts independent dual-output wake requests");
        until([&] { return capture.isRecording() && capture.liveSession()->property("state") == "Streaming"; });
        const auto outputStarts = starts.load();
        capture.setSceneLayers(scene(true));
        QTest::qWait(30);
        check(capture.previewStateName() == "Running" && liveWorkers == 1 && starts == outputStarts,
              "empty canvas preserves the actual capture/feed while both outputs are active");
        outputFinishDelay = 80;
        capture.stopLive();
        until([&] { return !capture.liveBusy(); });
        check(capture.isRecording() && liveWorkers == 1, "stopping live keeps independent recording and capture alive");
        capture.stopRecording();
        check(capture.recordingBusy() && liveWorkers == 1,
              "capture remains alive throughout output stopping and finalization");
        until([&] { return !capture.recordingBusy() && capture.previewStateName() == "Idle" && liveWorkers == 0; });
        outputFinishDelay = 0;
        const auto beforeSettings = starts.load();
        const auto settingsRequest = capture.applyCaptureSettings(0, 120, true, false);
        check(settingsRequest.value("ok").toBool() && !settingsRequest.value("pending").toBool(),
              "empty scene saves capture settings without requesting a hardware first frame");
        for (int i = 0; i < 20; ++i)
        {
            const int fps = i % 2 ? 120 : 60;
            const auto request = capture.applyCaptureSettings(0, fps, i % 2, false);
            check(request.value("ok").toBool() && !request.value("pending").toBool(),
                  "repeated empty-scene settings complete synchronously");
            QTest::qWait(3);
        }
        check(starts == beforeSettings && liveWorkers == 0 && capture.previewStateName() == "Idle",
              "repeated empty-scene frame-rate edits allocate no capture workers");
        check(config.snapshot().capture.fps == 120 && capture.captureSettings().value("fps").toInt() == 120,
              "empty-scene settings persist for the next actual source");
        config.saveFails = true;
        check(!capture.applyCaptureSettings(0, 60, true, false).value("ok").toBool(),
              "empty-scene save failure is reported");
        config.saveFails = false;
        check(config.snapshot().capture.fps == 120 && capture.captureSettings().value("fps").toInt() == 120 &&
                  starts == beforeSettings,
              "failed empty-scene save preserves committed settings and does not create devices");
        capture.setSceneLayers(scene(false));
        until([&] { return capture.previewStateName() == "Running"; });
        check(capture.captureSettings().value("fps").toInt() == 120 && starts == beforeSettings + 1,
              "the next source starts exactly once with the last offline settings");
        mode = 5; // 已启动但尚无首帧，模拟清空发生在参数验证途中。
        QSignalSpy completed(&capture, &Oran7ScreenCaptureController::captureRequestFinished);
        const auto pending = capture.applyCaptureSettings(0, 60, true, false);
        check(pending.value("pending").toBool(), "nonempty scene still validates changed settings asynchronously");
        capture.setSceneLayers(scene(true));
        until([&] { return liveWorkers == 0 && capture.previewStateName() == "Idle"; });
        check(starts == beforeSettings + 1 && config.snapshot().capture.fps == 120 && completed.size() == 1 &&
                  completed[0][0].toMap().value("requestId") == pending.value("requestId") &&
                  !completed[0][0].toMap().value("ok").toBool(),
              "clearing during parameter handoff cancels the request without starting a replacement worker");
        // 退役期间保存新参数也不得让旧首帧重新提交旧配置。
        mode = 4;
        capture.setSceneLayers(scene(false));
        const auto beforeRetire = starts.load();
        until([&] { return starts > beforeRetire; });
        capture.setSceneLayers(scene(true));
        check(capture.applyCaptureSettings(0, 60, true, false).value("ok").toBool(),
              "empty scene accepts offline settings while a driver call is retiring");
        until([&] { return liveWorkers == 0 && capture.previewStateName() == "Idle"; });
        check(config.snapshot().capture.fps == 60 && starts == beforeRetire + 1,
              "late first-frame/error callbacks cannot overwrite offline settings or restart empty capture");
        mode = 5;
        capture.setSceneLayers(scene(false));
        until([&] { return starts == beforeRetire + 2; });
        // 首帧回调先排队、空场景的 drive 后排队，仍必须由场景门控否决首帧确认。
        const auto writesBeforeClear = config.writes.size();
        latest.load()->firstFrameReady();
        capture.setSceneLayers(scene(true));
        until([&] { return liveWorkers == 0 && capture.previewStateName() == "Idle"; });
        check(config.writes.size() == writesBeforeClear && starts == beforeRetire + 2,
              "a queued first frame cannot confirm capture after the scene has been cleared");
        mode = 0;
        capture.setSceneLayers(scene(false));
        until([&] { return capture.previewStateName() == "Running"; });
        capture.stop();
        until([&] { return liveWorkers == 0; });
        capture.setSceneLayers(scene(false));
        QTest::qWait(25);
        check(liveWorkers == 0, "scene updates cannot override an explicit preview stop");
        capture.setSceneLayers(scene(true));
        capture.start();
        QTest::qWait(20);
        check(capture.startRecording() && capture.startLive(), "queued output shutdown fixture is accepted");
        const auto beforeShutdown = starts.load();
        capture.shutdown();
        QTest::qWait(30);
        check(!capture.recordingBusy() && !capture.liveBusy() && starts == beforeShutdown && liveWorkers == 0,
              "shutdown cancels queued output wakeups without starting a late worker or backend");
    }
    {
        // 仅在临时目录生成 PNG，检查真实场景分类和控制器，不启动真实采集。
        QTemporaryDir directory;
        const auto path = directory.filePath("transparent.png");
        QImage image(32, 24, QImage::Format_ARGB32_Premultiplied);
        image.fill(QColor(100, 180, 220, 128));
        check(directory.isValid() && image.save(path), "create an isolated transparent image scene fixture");
        mode = 0;
        auto options = config.snapshot();
        options.capture = {0, 60, true, false};
        options.recording.mode = 0;
        options.recording.fps = 30;
        options.live = {"custom", "rtmp://example.test/live", "FICTIONAL", 1920, 1080, 60, 6000, true};
        config.updateConfig(options);
        outputs = {QVariantMap{{"outputIndex", 0}, {"attached", true}, {"primary", true}, {"deviceName", "DISPLAY-A"}},
                   QVariantMap{{"outputIndex", 2}, {"attached", true}, {"deviceName", "DISPLAY-B"}}};
        Oran7ScreenCaptureController capture;
        capture.setVideoItem(&item);
        capture.loadCaptureSettings();
        const auto layer = [](int id, bool removed) {
            return QVariantMap{{"id", id}, {"fit", true}, {"geometry", QRectF(0.5, 0.5, 1, 1)},
                {"crop", QRectF(0, 0, 1, 1)}, {"scale", 1}, {"quarterTurns", 0}, {"mirrored", false}, {"removed", removed}};
        };
        const auto hiddenPrimary = layer(0, true);
        capture.setSceneLayers({hiddenPrimary});
        check(capture.start(), "start an empty managed scene");
        until([&] { return capture.previewStateName() == "Idle" && liveWorkers == 0; });
        const auto beforeImages = starts.load();
        const int picture = capture.openSceneImage(QUrl::fromLocalFile(path)).value("id").toInt();
        check(picture > 0, "decode an image source without a capture worker");
        const QVariantList imageScene{hiddenPrimary, layer(picture, false)};
        capture.setSceneLayers(imageScene);
        until([&] { return capture.previewStateName() == "Running"; });
        QTest::qWait(25);
        check(liveWorkers == 0 && starts == beforeImages && !capture.previewBusy(),
              "image-only scene is editable and ready without a display capture device or thread");
        for (int fps : {60, 120, 60})
        {
            const auto result = capture.applyCaptureSettings(0, fps, true, false);
            check(result.value("ok").toBool() && !result.value("pending").toBool(),
                  "image preview saves global capture FPS without starting a worker");
            QTest::qWait(5);
        }
        check(capture.restartPreview(), "image scene reconnect remains a lightweight preview operation");
        until([&] { return capture.previewStateName() == "Running"; });
        check(starts == beforeImages && liveWorkers == 0, "reconnect does not capture the desktop for image preview");
        check(capture.startRecording() && capture.startLive(), "image scene accepts queued dual-output starts");
        capture.stopRecording();
        capture.stopLive();
        QTest::qWait(25);
        check(starts == beforeImages && liveWorkers == 0 && capture.previewStateName() == "Running",
              "cancelled output wakeups do not allocate image-scene capture resources");
        check(capture.startRecording() && capture.startLive(), "image-only scene wakes output composition on demand");
        until([&] { return capture.isRecording() && capture.liveSession()->property("state") == "Streaming"; });
        check(liveWorkers == 1 && starts == beforeImages + 1, "both image outputs share one existing composition clock");
        const int display = capture.addSceneLayer(2);
        capture.setSceneLayers({hiddenPrimary, layer(picture, false), layer(display, false)});
        until([&] { return liveWorkers == 2; });
        check(capture.isRecording() && capture.liveBusy(), "adding a display to an image scene keeps both outputs running");
        capture.setSceneLayers(imageScene);
        capture.removeSceneLayer(display);
        until([&] { return liveWorkers == 1; });
        outputFinishDelay = 80;
        capture.stopRecording();
        until([&] { return !capture.recordingBusy(); });
        check(capture.liveBusy() && liveWorkers == 1, "image composition remains alive while the other output is active");
        capture.stopLive();
        check(capture.liveBusy() && liveWorkers == 1, "image output retains its feed through finalization");
        until([&] { return !capture.liveBusy() && liveWorkers == 0 && capture.previewStateName() == "Running"; });
        outputFinishDelay = 0;
        const auto afterOutputs = starts.load();
        capture.setSceneLayers({hiddenPrimary});
        until([&] { return capture.previewStateName() == "Idle"; });
        capture.setSceneLayers(imageScene);
        until([&] { return capture.previewStateName() == "Running"; });
        check(starts == afterOutputs && liveWorkers == 0, "switching between empty and image scenes creates no capture device");
        const int laterDisplay = capture.addSceneLayer(0);
        capture.setSceneLayers({hiddenPrimary, layer(laterDisplay, false)});
        until([&] { return capture.previewStateName() == "Running" && liveWorkers == 1; });
        mode = 5;
        const auto beforePending = starts.load();
        const auto pending = capture.applyCaptureSettings(0, 120, true, false);
        check(pending.value("pending").toBool(), "display scene still validates capture parameters with a first frame");
        until([&] { return starts > beforePending && liveWorkers == 1; });
        const auto writes = config.writes.size();
        QMetaObject::invokeMethod(latest.load(), &Oran7DesktopCaptureWorker::firstFrameReady, Qt::QueuedConnection);
        capture.setSceneLayers(imageScene);
        capture.removeSceneLayer(laterDisplay);
        until([&] { return liveWorkers == 0 && capture.previewStateName() == "Running"; });
        check(config.writes.size() == writes && capture.captureSettings().value("fps").toInt() == 60,
              "late display frames cannot commit settings or reactivate capture after switching to images");
        capture.stop();
        until([&] { return capture.previewStateName() == "Idle"; });
        capture.setSceneLayers(imageScene);
        QTest::qWait(15);
        check(capture.previewStateName() == "Idle" && liveWorkers == 0, "image scene publication respects explicit preview stop");
        capture.removeSceneLayer(picture);
        capture.shutdown();
        mode = 0;
    }
    {
        Oran7CaptureSceneSources sources([](int, const QString&) {});
        Oran7CaptureComposition shown;
        shown.enabled = true;
        auto hidden = shown;
        hidden.removed = true;
        const int picture = sources.addImageLayer({});
        const int window = sources.addSavedWindowLayer({{"name", "Offline window"}, {"windowClass", "Fixture"}}, {});
        sources.setCompositions({{0, hidden}, {picture, shown}});
        check(!sources.hasActiveCaptureLayers(), "image composition does not require display or window capture");
        sources.setCompositions({{0, hidden}, {picture, shown}, {window, shown}});
        check(sources.hasActiveCaptureLayers(), "adding a waiting window source restores capture requirements");
        sources.setCompositions({{0, hidden}, {picture, shown}, {window, hidden}});
        check(!sources.hasActiveCaptureLayers(), "hidden capture layers do not wake an image-only preview");
    }
    {
        Oran7CaptureFramePacer slower, faster;
        int frames30 = 0, frames75 = 0;
        for (int frame = 0; frame < 120; ++frame)
        {
            const int64_t nowUs = 1000000 + frame * 1000000LL / 120;
            frames30 += slower.take(30, nowUs);
            frames75 += faster.take(75, nowUs);
        }
        check(frames30 == 30 && frames75 == 75, "shared desktop frames retain independent preview and scene rates");
        check(slower.take(30, 5000000) && !slower.take(30, 5008300),
              "a delayed frame resets pacing without a burst of catch-up samples");
    }
    std::printf("PASS: %d controller recovery checks\n", checks);
}
