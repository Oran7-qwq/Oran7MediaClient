#include "Oran7LyricsModel.h"
#include <QGuiApplication>
#include <QQmlEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlPropertyMap>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QFile>
#include <QDir>
#include <QSignalSpy>
#include <QJSValue>
#include <QImage>
#include <QMetaProperty>
#include <QSet>
#include <QTest>
#include <QElapsedTimer>
#include <algorithm>
#include <cstdio>
#include <memory>
#include <functional>
#include <vector>

// 使用真实歌词模型和 QML，只替换应用边界；不加载主程序或用户配置。
class Oran7LyricsClientFixture : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* playback READ playback CONSTANT)
public:
    QQmlPropertyMap state;
    Oran7LyricsClientFixture() { state.insert("positionMs", 0); }
    QObject* playback() { return &state; }
    void advance(double seconds) {
        state.insert("positionMs", qRound(seconds * 1000));
        emit playProgressUpdated(0, seconds);
    }
signals:
    void lyricsAvailable(const QString& path);
    void lyricsUnavailable();
    void onlineLyricsSearching();
    void onlineLyricsNotFound();
    void playProgressUpdated(int position, double seconds);
};

static int checks = 0;
static void check(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
    ++checks;
}
static QQuickItem* find(QQuickItem* root, const QString& name) {
    if (root->objectName() == name) return root;
    for (auto* child : root->childItems()) if (auto* result = find(child, name)) return result;
    return nullptr;
}
static QQuickItem* rowAt(QQuickItem* root, int index) {
    if (root->objectName() == "stageLyricRow" && root->property("lyricIndex").toInt() == index) return root;
    for (auto* child : root->childItems()) if (auto* result = rowAt(child, index)) return result;
    return nullptr;
}
static void checkFocus(QQuickItem* list, int index) {
    auto* row = rowAt(list, index);
    check(row, "current lyric has a real instantiated delegate");
    const auto center = row->mapToItem(list, QPointF(row->width() / 2, row->height() / 2));
    if (qAbs(center.y() - list->height() * 0.44) >= 2)
        std::fprintf(stderr, "focus row=%d actual=%.2f target=%.2f contentY=%.2f rowY=%.2f rowH=%.2f\n", index,
            center.y(), list->height() * 0.44, list->property("contentY").toReal(), row->y(), row->height());
    check(qAbs(center.y() - list->height() * 0.44) < 2, "actual wrapped row centers at the stage focus line");
}

static void checkBottomDockInput(QQmlEngine& engine) {
    const auto components = QUrl::fromLocalFile(QStringLiteral(APP_ROOT) + "/src/qml/Components/Oran7GlobalComponents").toString();
    const auto bottomPage = QUrl::fromLocalFile(QStringLiteral(APP_ROOT) + "/src/qml/BottomPage").toString();
    QQmlComponent fixture(&engine);
    fixture.setData(QString(R"qml(
import QtQuick
import QtQuick.Controls
import "%1"
import "%2"
Item {
    id: root
    width: 760; height: 450
    property int starts: 0
    property int ends: 0
    property int buttonClicks: 0
    Oran7CoverWall { anchors.fill: parent }
    Item {
        id: dock
        objectName: "dock"
        x: 180; y: 355; width: 340; height: 78
        Oran7BottomDockPointerArea { anchors.fill: parent }
        Button {
            x: 200; y: 18; width: 70; height: 42
            onClicked: ++root.buttonClicks
        }
        Oran7BottomDockPointerArea {
            id: grip
            objectName: "dockGrip"
            x: 32; y: 18; width: 130; height: 42
            canDragDock: true
            onDockDragStarted: sceneX => { dock.grabX = sceneX - dock.x; ++root.starts }
            onDockDragMoved: sceneX => dock.x = sceneX - dock.grabX
            onDockDragEnded: ++root.ends
        }
        property real grabX: 0
    }
})qml").arg(components, bottomPage).toUtf8(), QUrl());
    std::unique_ptr<QObject> object(fixture.create());
    if (!object)
        for (const auto& error : fixture.errors()) std::fprintf(stderr, "%s\n", qPrintable(error.toString()));
    check(bool(object), "load production dock pointer area above the cover wall");
    QQuickWindow host;
    host.resize(760, 450);
    auto* root = qobject_cast<QQuickItem*>(object.get());
    root->setParentItem(host.contentItem());
    host.show();
    QTest::qWait(30);
    auto* wall = find(root, "coverWall");
    auto* dock = find(root, "dock");
    auto* grip = find(root, "dockGrip");
    check(wall && dock && grip, "dock and cover wall are both interactive");
    const auto camera = [wall] { return wall->property("cameraPosition").toPointF(); };
    const auto origin = camera();
    const QPoint press = grip->mapToScene(QPointF(45, 21)).toPoint();
    const QPoint outsideDock = press + QPoint(110, -110);
    const auto dockX = dock->x();
    QTest::mousePress(&host, Qt::LeftButton, Qt::NoModifier, press);
    check(grip->property("pressed").toBool(), "dock owns the press before crossing the drag threshold");
    QTest::mouseMove(&host, press + QPoint(2, 0), 12);
    check(dock->x() == dockX && root->property("starts").toInt() == 0, "small movement keeps the dock still");
    QTest::mouseMove(&host, press + QPoint(35, -30), 12);
    QTest::mouseMove(&host, outsideDock, 12);
    check(dock->x() == dockX + 110 && root->property("starts").toInt() == 1 && camera() == origin,
          "only the dock follows a drag that leaves its bounds");
    QTest::mouseRelease(&host, Qt::LeftButton, Qt::NoModifier, outsideDock);
    check(root->property("ends").toInt() == 1 && !wall->property("moving").toBool() && camera() == origin,
          "dock release cannot start cover-wall inertia");

    const QPoint gap = dock->mapToScene(QPointF(10, 10)).toPoint();
    QTest::mousePress(&host, Qt::LeftButton, Qt::NoModifier, gap);
    QTest::mouseMove(&host, gap - QPoint(85, 80), 12);
    QTest::mouseRelease(&host, Qt::LeftButton, Qt::NoModifier, gap - QPoint(85, 80));
    check(camera() == origin && root->property("starts").toInt() == 1, "blank dock area also blocks background dragging");
    QTest::mouseClick(&host, Qt::LeftButton, Qt::NoModifier, dock->mapToScene(QPointF(235, 40)).toPoint());
    check(root->property("buttonClicks").toInt() == 1, "dock controls above the blocking area still receive clicks");

    const QPoint wallPress(160, 150);
    QTest::mousePress(&host, Qt::LeftButton, Qt::NoModifier, wallPress);
    QTest::mouseMove(&host, wallPress + QPoint(80, 45), 12);
    QTest::mouseMove(&host, wallPress + QPoint(100, 60), 12);
    check(QTest::qWaitFor([&] {
        return camera() != origin && wall->property("moving").toBool();
    }, 500), "the cover wall still drags outside the dock");
    QTest::mouseRelease(&host, Qt::LeftButton, Qt::NoModifier, wallPress + QPoint(100, 60));
    root->setParentItem(nullptr);
}

static void checkWorkspace(QQmlEngine& engine, const QStringList& warnings, const QString& directory) {
    // 覆盖所有槽位与朝向，验证跨拼块分摊、禁用细条、三格边长及 6×6 选中。
    QQmlComponent layoutFixture(&engine);
    const auto layoutUrl = QUrl::fromLocalFile(QStringLiteral(APP_ROOT)
        + "/src/qml/Components/Oran7GlobalComponents/Oran7CoverWallLayout.mjs").toString();
    layoutFixture.setData(QString(R"qml(
import QtQml
import "%1" as Layout
QtObject {
    function validate() {
        for (const slot of Layout.slots)
            if (!Layout.isNormalSize(slot[2], slot[3]))
                return "default slots must use an allowed normal size"
        for (const shape of [[2,2], [2,4], [4,2], [4,4], [2,3], [3,2], [3,3], [3,4], [4,3], [3,5], [5,3], [4,5], [5,4], [5,5]])
            if (!Layout.isNormalSize(shape[0], shape[1])) return "normal size strategy is missing"
        for (const shape of [[1,2], [2,1], [2,6], [6,2], [3,6], [6,3], [4,6], [6,4], [5,6], [6,5], [6,6]])
            if (Layout.isNormalSize(shape[0], shape[1])) return "forbidden normal size strategy was restored"
        const blockWidth = Layout.blockColumns * 110, blockHeight = Layout.blockRows * 110
        const blockArea = Layout.blockColumns * Layout.blockRows
        for (let variant = 0; variant < 4; ++variant)
            for (let span = 2; span <= 3; ++span) {
                let previous = null
                for (let slot = 0; slot < Layout.cardSlotCount; ++slot) {
                    const focus = {column: variant, row: -1, slot: slot}
                    const packed = Layout.packRegion(variant, -1, span, span, focus, 110, 6)
                    const keys = Object.keys(packed)
                    if (keys.length !== span * span * Layout.cardSlotCount) return "lost grid tile: " + variant + "," + span + "," + slot
                    const rects = keys.map(key => packed[key])
                    let area = 0
                    let changedBlocks = new Set()
                    for (let i = 0; i < rects.length; ++i) {
                        const rect = rects[i]
                        const w = (rect.width + 6) / 110, h = (rect.height + 6) / 110
                        if (w === 0 || h === 0) continue
                        if (w < 2 || h < 2 || Math.abs(w - Math.round(w)) > 0.001
                                || Math.abs(h - Math.round(h)) > 0.001
                                || Math.abs(rect.x / 110 - Math.round(rect.x / 110)) > 0.001
                                || Math.abs(rect.y / 110 - Math.round(rect.y / 110)) > 0.001)
                            return "non-integral or sub-minimum rectangle"
                        if (rect.x < variant * blockWidth - 0.001 || rect.y < -blockHeight - 0.001
                                || rect.x + rect.width > (variant + span) * blockWidth + 0.001
                                || rect.y + rect.height > (span - 1) * blockHeight + 0.001)
                            return "rectangle escaped packing region"
                        for (let j = 0; j < i; ++j) {
                            const other = rects[j]
                            if (other.width <= 0 || other.height <= 0) continue
                            if (rect.x < other.x + other.width && rect.x + rect.width > other.x
                                    && rect.y < other.y + other.height && rect.y + rect.height > other.y)
                                return "overlapping final grid layout"
                        }
                        const key = keys[i]
                        if (key === variant + ",-1," + slot) {
                            if (Math.abs(w - 6) > 0.001 || Math.abs(h - 6) > 0.001)
                                return "focus must occupy exactly 6x6 cells"
                        } else {
                            if (w > 5.001 || h > 5.001 || !Layout.isNormalSize(Math.round(w), Math.round(h))) return "forbidden normal cover size"
                            if (w > 2 * h + 0.001 || h > 2 * w + 0.001) return "forbidden slender cover shape"
                        }
                        const values = key.split(",").map(Number)
                        const base = Layout.slotRect(values[0], values[1], values[2], 110, 6)
                        if (rect.width * rect.height < base.width * base.height - 0.001)
                            changedBlocks.add(values[0] + "," + values[1])
                        area += w * h
                    }
                    if (Math.abs(area - span * span * blockArea) > 0.001) return "grid has an uncovered hole"
                    if (span === 2 && changedBlocks.size < 2) return "compression was not shared across blocks"
                    if (previous) {
                        for (const progress of [0.1, 0.3, 0.6, 0.9]) {
                            const moving = keys.map(key => Layout.interpolateRect(previous[key], packed[key], progress))
                            let movingArea = 0
                            for (let i = 0; i < moving.length; ++i) {
                                const rect = moving[i]
                                movingArea += (rect.width + 6) * (rect.height + 6) / (110 * 110)
                                for (let j = 0; j < i; ++j) {
                                    const other = moving[j]
                                    if (rect.width <= 0 || rect.height <= 0 || other.width <= 0 || other.height <= 0) continue
                                    if (rect.x < other.x + other.width && rect.x + rect.width > other.x
                                            && rect.y < other.y + other.height && rect.y + rect.height > other.y)
                                        return "covers cross during selection animation"
                                }
                            }
                            if (Math.abs(movingArea - span * span * blockArea) > 0.001) return "animation opens a gap"
                        }
                    }
                    previous = packed
                }
            }
        return ""
    }
})qml").arg(layoutUrl).toUtf8(), QUrl());
    std::unique_ptr<QObject> layoutObject(layoutFixture.create());
    check(bool(layoutObject), "production cover layout fixture loads");
    QVariant layoutError;
    check(QMetaObject::invokeMethod(layoutObject.get(), "validate", Q_RETURN_ARG(QVariant, layoutError)),
          "validate integral grid packing and shared compression for all slots");
    if (!layoutError.toString().isEmpty()) std::fprintf(stderr, "%s\n", qPrintable(layoutError.toString()));
    check(layoutError.toString().isEmpty(), "every selected slot has the same dominant square size without overlaps");
    QStringList covers;
    for (int i = 0; i < 64; ++i) {
        QImage image(32, 32, QImage::Format_RGBA8888);
        image.fill(QColor::fromHsv((i * 5) % 360, 140, 190));
        const auto file = directory + QString("/cover-%1.png").arg(i);
        check(image.save(file), "prepare isolated distinct cover images");
        covers.append(QUrl::fromLocalFile(file).toString());
    }
    engine.rootContext()->setContextProperty("workspaceFixtureCovers", covers);
    const auto folder = QUrl::fromLocalFile(QStringLiteral(APP_ROOT) + "/src/qml/Components/Oran7GlobalComponents").toString();
    QQmlComponent fixture(&engine);
    fixture.setData(QString(R"qml(
import QtQuick
import "%1"
Item {
    width: 1135; height: 639
    property alias workspace: workspace
    property alias tracks: tracks
    property alias alternateTracks: alternateTracks
    property int activations: 0
    property int activatedRow: -1
    property int playbackToggles: 0
    Item { id: fixtureMinimize; x: parent.width - 100; width: 30; height: 24 }
    ListModel { id: tracks }
    ListModel { id: alternateTracks }
    function copyReversedQueue() {
        alternateTracks.clear()
        for (let i = tracks.count - 1; i >= 0; --i) {
            const t = tracks.get(i)
            alternateTracks.append({trackId: t.trackId, title: t.title, artist: t.artist,
                path: t.path, cover: t.cover, songId: t.songId})
        }
    }
    function changeTitle(row, title) { tracks.setProperty(row, "title", title) }
    function changeUiState(row) {
        tracks.setProperty(row, "isSelected", true)
        tracks.setProperty(row, "needsAnimateIn", true)
        tracks.setProperty(row, "isLiked", true)
    }
    function changeCoverVariant(row) { tracks.setProperty(row, "cover", tracks.get(row).cover.split("?")[0] + "?param=1024y1024") }
    function changeCover(row) { tracks.setProperty(row, "cover", workspaceFixtureCovers[63]) }
    function rebuildTracksReversed() {
        const rows = []
        for (let i = tracks.count - 1; i >= 0; --i) {
            const t = tracks.get(i)
            rows.push({trackId: t.trackId, title: t.title, artist: t.artist,
                path: t.path, cover: t.cover, songId: t.songId,
                isSelected: false, needsAnimateIn: false, isLiked: false})
        }
        tracks.clear()
        for (const row of rows) tracks.append(row)
    }
    function setCoverCount(count) {
        for (let i = 0; i < tracks.count; ++i)
            tracks.setProperty(i, "cover", workspaceFixtureCovers[i % count])
    }
    function clearTracks() { tracks.clear() }
    function prepareRelocationTrack() {
        const track = {trackId: "relocation-track", title: "Relocation", path: "relocation-track",
                       cover: workspaceFixtureCovers[0]}
        tracks.append(track)
        workspace.currentTrack = track
        workspace.playbackPlaying = true
    }
    Component.onCompleted: {
        for (let i = 0; i < 1000; ++i)
            tracks.append({trackId: "track-" + i, title: "Cover " + i, artist: "Artist " + i,
                           path: "fixture-" + i, cover: workspaceFixtureCovers[i % 8]
                               + (i % 3 ? "?param=128y128" : "?param=512y512"), songId: i + 1,
                           isSelected: false, needsAnimateIn: false, isLiked: false})
    }
    Oran7LyricsWorkspace {
        id: workspace
        anchors.fill: parent
        songTitle: "Cover wall fixture"
        artist: "Oran7"
        sourceModels: [tracks]
        windowMinimizeButton: fixtureMinimize
        currentTrack: ({title: "Cover 0", artist: "Artist 0", path: "fixture-0", songId: 1})
        onTrackActivated: (model, index) => {
            if (model === tracks && index >= 0 && index < tracks.count) {
                activatedRow = index
                activations++
            }
        }
        onTogglePlaybackRequested: {
            playbackToggles++
            playbackPlaying = !playbackPlaying
        }
    }
})qml").arg(folder).toUtf8(), QUrl());
    std::unique_ptr<QObject> object(fixture.create());
    if (!object) for (const auto& error : fixture.errors()) std::fprintf(stderr, "%s\n", qPrintable(error.toString()));
    check(bool(object), "two-page lyric workspace loads production components");
    auto* root = qobject_cast<QQuickItem*>(object.get());
    QQuickWindow host;
    host.resize(1135, 639);
    root->setParentItem(host.contentItem());
    host.show();
    QTest::qWait(80);
    auto* workspace = object->property("workspace").value<QQuickItem*>();
    auto* lyricsPage = find(root, "lyricsWorkspaceLyricsPage");
    auto* coverLoader = find(root, "lyricsWorkspaceCoverPage");
    auto* navigation = find(root, "lyricsWorkspaceNavigation");
    check(workspace && lyricsPage && coverLoader && navigation, "workspace exposes separate pages and top-left navigation");
    check(lyricsPage->mapToItem(workspace, QPointF()) == QPointF() && lyricsPage->size() == workspace->size()
              && coverLoader->mapToItem(workspace, QPointF()) == QPointF() && coverLoader->size() == workspace->size(),
          "lyrics and cover pages fill the entire window behind the floating header");
    check(!find(root, "lyricsWorkspaceSongInfo"),
          "header removes duplicate song title/artist card and keeps only close + navigation");
    check(find(root, "lyricsVinylDisc") && find(root, "lyricsStyleMenu"),
          "redesigned lyrics workspace exposes vinyl disc and bottom-right style menu");
    auto* vinylCover = find(root, "lyricsVinylCover");
    auto* vinylDisc = find(root, "lyricsVinylDisc");
    check(vinylDisc && vinylCover && vinylCover->width() >= vinylDisc->width() * 0.52
              && vinylCover->width() <= vinylDisc->width() * 0.56,
          "vinyl center album cover occupies 52%-56% of total disc diameter");
    check(workspace->property("vinylStyle").toString() == QStringLiteral("acrylic")
              && qAbs(workspace->property("vinylOpacity").toReal() - 0.55) < 0.001,
          "vinyl defaults to translucent acrylic at 55% opacity");
    workspace->setProperty("ambientBlurEnabled", true);
    workspace->setProperty("vinylStyle", QStringLiteral("classic"));
    workspace->setProperty("vinylOpacity", 0.45);
    workspace->setProperty("lyricDepthBlurEnabled", false);
    check(workspace->property("ambientBlurEnabled").toBool()
              && workspace->property("vinylStyle").toString() == QStringLiteral("classic")
              && qAbs(workspace->property("vinylOpacity").toReal() - 0.45) < 0.001
              && !workspace->property("lyricDepthBlurEnabled").toBool(),
          "style menu properties update workspace state live");
    workspace->setProperty("ambientBlurEnabled", false);
    workspace->setProperty("vinylStyle", QStringLiteral("acrylic"));
    workspace->setProperty("vinylOpacity", 0.55);
    workspace->setProperty("lyricDepthBlurEnabled", true);
    check(workspace->property("currentIndex").toInt() == 0 && lyricsPage->isVisible()
              && !coverLoader->property("active").toBool(), "lyrics own the default page and cover wall is created lazily");
    check(navigation->mapToItem(workspace, QPointF()).x() == 76
              && navigation->mapToItem(workspace, QPointF()).y() == 16,
          "horizontal capsule sits twelve pixels right of the return button");
    auto* closeButton = find(root, "lyricsWorkspaceClose");
    check(closeButton && closeButton->property("background").value<QQuickItem*>()->property("radius").toInt() == 10,
          "lyric return button keeps the original rounded rectangle");
    const auto closeLeft = [&] { return closeButton->mapToItem(root, QPointF()).x(); };
    check(qAbs(closeLeft() - 24) < .01, "lyric return button sits at the far left of the header");
    root->setWidth(990);
    QCoreApplication::processEvents();
    check(qAbs(closeLeft() - 24) < .01, "return button stays left aligned during window resizing");
    root->setWidth(1135);
    QCoreApplication::processEvents();
    QMetaObject::invokeMethod(workspace, "selectPage", Q_ARG(QVariant, 1));
    check(workspace->property("currentIndex").toInt() == 0 && lyricsPage->isVisible()
              && workspace->property("pendingPageIndex").toInt() == 1,
          "first cover request retains the lyrics page until asynchronous creation and frame preparation finish");
    check(QTest::qWaitFor([&] { return coverLoader->opacity() > 0 && coverLoader->opacity() < 1; }, 600),
          "asynchronously created cover page reaches an intermediate crossfade frame");
    auto* wall = find(root, "coverWall");
    auto* viewport = find(root, "coverWallViewport");
    check(wall && viewport && wall->isVisible() && lyricsPage->isVisible()
              && coverLoader->opacity() > 0 && coverLoader->opacity() < 1
              && lyricsPage->opacity() > 0 && lyricsPage->opacity() < 1,
          "both persistent pages crossfade with intermediate opacity");
    check(QTest::qWaitFor([&] { return !workspace->property("pageTransitioning").toBool(); }, 600),
          "page crossfade completes");
    check(wall->isVisible() && !lyricsPage->isVisible(), "cover page owns its viewport after the crossfade");
    const int capacity = wall->property("cardCapacity").toInt();
    check(capacity > 0 && capacity < 400 && wall->property("sourceCount").toInt() == 1000,
          "a thousand source tracks create only a bounded viewport pool");
    const auto camera = [&] { return wall->property("cameraPosition").toPointF(); };
    const auto start = camera();
    if (QCoreApplication::arguments().contains("--measure-pan")) {
        QTest::qWait(420);
        QElapsedTimer measurement;
        measurement.start();
        for (int step = 0; step < 800; ++step) {
            const double delta = step % 2 ? -1 : 1;
            QMetaObject::invokeMethod(wall, "panBy", Q_ARG(QVariant, delta), Q_ARG(QVariant, delta));
            QCoreApplication::processEvents();
        }
        std::printf("PAN_BENCH: 800 small moves %.1f ms\n", measurement.nsecsElapsed() / 1e6);
    }
    const auto pan = [&](int x, int y) {
        check(QMetaObject::invokeMethod(wall, "panBy", Q_ARG(QVariant, x), Q_ARG(QVariant, y)), "pan live cover viewport");
        QCoreApplication::processEvents();
    };
    pan(350, 230);
    check(camera() == start + QPointF(350, 230), "cover wall pans right and down");
    pan(-700, -460);
    check(camera() == start - QPointF(350, 230), "cover wall extends left and up beyond the starting view");
    QPointer<QQuickItem> retainedWall(wall);
        std::function<QQuickItem*(QQuickItem*)> firstArtwork = [&](QQuickItem* item) -> QQuickItem* {
        if (item->objectName() == "coverWallCard" && item->isVisible() && item->property("artworkVisible").toBool())
            return find(item, "coverWallImage");
        for (auto* child : item->childItems()) if (auto* result = firstArtwork(child)) return result;
        return nullptr;
    };
    QPointer<QQuickItem> retainedImage = firstArtwork(wall);
    check(retainedImage && QTest::qWaitFor([&] { return retainedImage->property("status").toInt() == 1; }, 2000),
          "asynchronous fixture cover finishes loading");
    QSignalSpy imageSources(retainedImage, retainedImage->metaObject()->property(retainedImage->metaObject()->indexOfProperty("source")).notifySignal());
    QSignalSpy imageSizes(retainedImage, retainedImage->metaObject()->property(retainedImage->metaObject()->indexOfProperty("sourceSize")).notifySignal());
    QSignalSpy imageStatuses(retainedImage, retainedImage->metaObject()->property(retainedImage->metaObject()->indexOfProperty("status")).notifySignal());
    const auto saved = camera();
    QMetaObject::invokeMethod(workspace, "selectPage", Q_ARG(QVariant, 0));
    check(workspace->property("currentIndex").toInt() == 1 && wall->isVisible(),
          "cached lyrics warm behind the current cover page before the crossfade starts");
    check(QTest::qWaitFor([&] { return workspace->property("currentIndex").toInt() == 0; }, 600),
          "cached lyrics commit after frame preparation");
    check(lyricsPage->isVisible() && wall->isVisible() && !wall->property("active").toBool(),
          "outgoing cover page stays rendered during its fade while gestures suspend");
    check(QTest::qWaitFor([&] { return !workspace->property("pageTransitioning").toBool(); }, 600) && !wall->isVisible(),
          "outgoing cover page hides after fading out");
    QMetaObject::invokeMethod(workspace, "selectPage", Q_ARG(QVariant, 1));
    QTest::qWait(30);
    check(retainedWall && wall == retainedWall && camera() == saved, "switching back retains the same cover wall and camera");
    check(imageSources.isEmpty() && imageSizes.isEmpty() && imageStatuses.isEmpty(),
          "switching pages preserves cover source, decode size and ready status without reloading");
    QTest::qWait(400);
    pan(100000, -100000);
    check(camera() == saved + QPointF(100000, -100000), "coordinate rebasing preserves the logical map position");
    check(viewport->property("contentX").toReal() > viewport->property("contentWidth").toReal() / 4
              && viewport->property("contentX").toReal() < viewport->property("contentWidth").toReal() * .75,
          "long pan returns GPU geometry to a small local coordinate range");
    check(wall->property("cardCapacity").toInt() == capacity, "long pans do not grow the instantiated card pool");
    int visited = 0;
    QSet<QString> tileSizes;
    bool portrait = false, landscape = false, square = false;
    QList<QRectF> tileBounds;
    std::function<void(QQuickItem*)> inspect = [&](QQuickItem* item) {
        if (item->objectName() == "coverWallCard") {
            ++visited;
            const auto title = item->property("title").toString();
            check(item->rotation() == 0, "every cover remains upright");
            check(item->property("sourceIndex").toInt() < 0 || title == QString("Cover %1").arg(item->property("sourceIndex").toInt()),
                  "recycled tile reads the exact source row metadata");
            check(item->width() >= 0 && item->height() >= 0, "mixed tile bounds are valid");
            if (item->width() <= 0 || item->height() <= 0) return;
            tileSizes.insert(QString("%1x%2").arg(item->width()).arg(item->height()));
            portrait |= item->height() > item->width();
            landscape |= item->width() > item->height();
            square |= qAbs(item->width() - item->height()) < .001;
            const QRectF bounds(item->mapToItem(wall, QPointF()), item->size());
            check(item->isVisible() == bounds.intersects(QRectF(QPointF(), wall->size())),
                  "grid visibility matches the exact viewport after rebasing across distant blocks");
            for (const auto& other : tileBounds)
                check(!bounds.intersects(other), "cover rectangles never overlap across adjacent blocks");
            tileBounds.append(bounds);
        }
        for (auto* child : item->childItems()) inspect(child);
    };
    inspect(wall);
    check(visited >= capacity / 3 && visited <= capacity, "lazy split tiles stay within the bounded viewport pool");
    check(tileSizes.size() >= 3 && portrait && landscape && square,
          "wall retains portrait and landscape rectangles alongside squares");
    const auto visibleCards = [&] {
        QList<QQuickItem*> result;
        std::function<void(QQuickItem*)> visit = [&](QQuickItem* item) {
            if (item->objectName() == "coverWallCard" && item->isVisible()) result.append(item);
            for (auto* child : item->childItems()) visit(child);
        };
        visit(wall);
        return result;
    };
    const auto checkUnique = [&] {
        QSet<QString> identities;
        const auto cards = visibleCards();
        check(!cards.isEmpty(), "visible grid includes framed cards even when artwork is insufficient");
        for (auto* item : cards) {
                        if (!item->property("artworkVisible").toBool()) {
                check(item->property("emptySlot").toBool() && item->property("sourceIndex").toInt() == -1,
                      "insufficient artwork retains an empty framed card");
                continue;
            }
            const auto key = item->property("coverIdentity").toString();
            check(!key.isEmpty() && !identities.contains(key), "visible artwork is unique even across cover resize URL parameters");
            identities.insert(key);
        }
    };
    checkUnique();
    // 实际组件使用几何动画；稳定后的装箱必须对齐网格且互不重叠。
    QMetaObject::invokeMethod(wall, "resetView");
    wall->setProperty("followPlayingSelection", false);
    wall->setProperty("autoSelectPending", false);
    wall->setProperty("selectedTile", "");
    QTest::qWait(430);
    QQuickItem* enlarged = nullptr;
    for (auto* item : visibleCards()) {
        const auto rect = QRectF(item->mapToItem(wall, QPointF()), item->size());
        if (item->property("artworkVisible").toBool() && !item->property("currentCover").toBool() && rect.center().x() > 20 && rect.center().x() < wall->width()-20
                && rect.center().y() > 20 && rect.center().y() < wall->height()-20) { enlarged = item; break; }
    }
    check(enlarged, "visible unique cover can be selected for layout expansion");
    auto* enlargedImage = find(enlarged, "coverWallImage");
    check(QTest::qWaitFor([&] { return enlargedImage->property("status").toInt() == 1; }, 2000),
          "expanded fixture artwork is ready before animation");
    const auto sizeNotify = enlargedImage->metaObject()->property(enlargedImage->metaObject()->indexOfProperty("sourceSize")).notifySignal();
    const auto statusNotify = enlargedImage->metaObject()->property(enlargedImage->metaObject()->indexOfProperty("status")).notifySignal();
    QSignalSpy decodeChanges(enlargedImage, sizeNotify);
    QSignalSpy decodeStatus(enlargedImage, statusNotify);
    QSignalSpy geometrySteps(enlarged, &QQuickItem::widthChanged);
    const qreal originalArea = enlarged->width() * enlarged->height();
    QHash<QQuickItem*, QRectF> peerBounds;
    std::function<void(QQuickItem*)> rememberPeers = [&](QQuickItem* item) {
        if (item->objectName() == "coverWallCard") peerBounds.insert(item, QRectF(item->mapToItem(wall, QPointF()), item->size()));
        for (auto* child : item->childItems()) rememberPeers(child);
    };
    rememberPeers(wall);
    const auto checkPartition = [&](bool settled) {
        QList<QRectF> bounds;
        const bool transitioning = wall->property("layoutTransitioning").toBool();
        for (auto* peer : peerBounds.keys()) {
            const QRectF rect(peer->mapToItem(wall, QPointF()), peer->size());
            check(rect.width() >= 0 && rect.height() >= 0, "reflow keeps neighboring slots nonnegative");
            if ((transitioning && !peer->isVisible()) || rect.width() <= 0 || rect.height() <= 0) continue;
            if (settled) for (const auto& other : bounds) check(!rect.intersects(other), "settled grid reflow never overlaps neighboring covers");
            bounds.append(rect);
        }
        checkUnique();
    };
    wall->setProperty("selectedTile", enlarged->property("tileKey"));
    QTest::qWait(60);
    const qreal middleArea = enlarged->width() * enlarged->height();
    check(middleArea > originalArea, "selected cover enlarges over intermediate animation frames");
    checkPartition(true);
    QTest::qWait(100);
    checkPartition(true);
    QTest::qWait(300);
    check(enlarged->width() * enlarged->height() > middleArea
              && enlarged->width() * enlarged->height() > originalArea * 1.2 && geometrySteps.count() > 2,
          "selected cover grows smoothly to a larger allocation");
    check(qAbs(enlarged->width() - wall->property("selectedCoverSide").toReal()) < .01
              && qAbs(enlarged->width() - enlarged->height()) < .01,
          "actual selected card settles at the shared square size");
    const auto selectedBounds = QRectF(enlarged->mapToItem(wall, QPointF()), enlarged->size());
    check(selectedBounds.intersects(QRectF(0, 0, wall->width(), wall->height())),
          "selected square remains in the map viewport");
    bool peersChanged = false;
    bool peerShrank = false;
    for (auto* peer : peerBounds.keys()) {
        if (peer == enlarged) continue;
        const QRectF before = peerBounds.value(peer);
        peersChanged |= before != QRectF(peer->mapToItem(wall, QPointF()), peer->size());
        peerShrank |= peer->width() * peer->height() < before.width() * before.height();
    }
    check(peersChanged && peerShrank, "neighboring covers move and shrink to make room");
    checkPartition(true);
    QList<QRectF> settledBounds;
    std::function<void(QQuickItem*)> inspectSettled = [&](QQuickItem* item) {
        if (item->objectName() == "coverWallCard") {
            const QRectF rect(item->mapToItem(wall, QPointF()), item->size());
            if (rect.width() <= 0 || rect.height() <= 0) return;
            const qreal pitch = wall->property("pitch").toReal(), gap = wall->property("gap").toReal();
            const qreal cellsW = (rect.width() + gap) / pitch, cellsH = (rect.height() + gap) / pitch;
            check(cellsW >= 2 && cellsH >= 2 && qAbs(cellsW - qRound(cellsW)) < .001
                      && qAbs(cellsH - qRound(cellsH)) < .001 && cellsW <= 2 * cellsH && cellsH <= 2 * cellsW,
                  "live covers settle on integral grid units without thin strips");
            check(item->property("selected").toBool() || (cellsW <= 5.001 && cellsH <= 5.001),
                  "only the selected cover can have a six-cell side");
            for (const auto& other : settledBounds) check(!rect.intersects(other), "region reflow cannot overlap other blocks");
            settledBounds.append(rect);
        }
        for (auto* child : item->childItems()) inspectSettled(child);
    };
    inspectSettled(wall);
    check(decodeChanges.isEmpty() && decodeStatus.isEmpty(), "layout animation never resizes or reloads the cover decoder");
    const auto focusedKey = wall->property("selectedTile");
    const auto focusedCamera = camera();
    QMetaObject::invokeMethod(workspace, "selectPage", Q_ARG(QVariant, 0));
    QTest::qWait(80);
    QMetaObject::invokeMethod(workspace, "selectPage", Q_ARG(QVariant, 1));
    QTest::qWait(350);
    check(wall->property("selectedTile") == focusedKey && camera() == focusedCamera,
          "reversing a crossfade preserves the selected cover and dragged position");
    check(decodeChanges.isEmpty() && decodeStatus.isEmpty(), "returning to the focused cover page reuses ready artwork");
    auto* card = find(wall, "coverWallCard");
    auto* sampleImage = find(card, "coverWallImage");
    check(sampleImage && sampleImage->property("asynchronous").toBool()
              && sampleImage->property("sourceSize").toSize().width() <= 512,
          "cover decoding is asynchronous and bounded");
    // 使用视口内的真实卡片测试拖动不会误播放。
    QMetaObject::invokeMethod(wall, "resetView");
    QTest::qWait(30);
    const QPoint press = viewport->mapToScene(QPointF(viewport->width()/2, viewport->height()/2)).toPoint();
    const auto beforeDrag = camera();
    QTest::mousePress(&host, Qt::LeftButton, Qt::NoModifier, press);
    for (int i = 1; i <= 8; ++i) QTest::mouseMove(&host, press + QPoint(i * 12, i * 5), 10);
    check(QTest::qWaitFor([&] {
        const auto end = camera();
        return qAbs(end.x() - beforeDrag.x() + 96 * .85) < .5
            && qAbs(end.y() - beforeDrag.y() + 40 * .85) < .5 && wall->property("moving").toBool();
    }, 500),
          "held mouse drag moves the map at reduced sensitivity on both axes");
    const auto dragEnd = camera();
    QQuickItem* pressedCard = nullptr;
    std::function<void(QQuickItem*)> findPressedCard = [&](QQuickItem* item) {
        if (pressedCard) return;
        if (item->objectName() == "coverWallCard" && item->isVisible()
                && item->property("artworkReady").toBool()) pressedCard = item;
        for (auto* child : item->childItems()) findPressedCard(child);
    };
    findPressedCard(wall);
    check(pressedCard, "panned viewport keeps a ready cover for interaction");
    auto* pressedEffect = find(pressedCard, "coverWallImageEffect");
    auto* pressedMask = find(pressedCard, "coverWallMask");
    check(pressedEffect && pressedEffect->isVisible() && pressedMask && pressedMask->opacity() >= 0.09,
          "panning keeps the cover shadow and tint mask instead of swapping in a flat image");
    QTest::mouseRelease(&host, Qt::LeftButton, Qt::NoModifier, press + QPoint(96, 40));
    check(QLineF(camera(), dragEnd).length() < .5, "releasing a scaled drag does not jump the map position");
    check(viewport->property("flicking").toBool(), "release hands the measured drag velocity to native Flickable inertia");
    QTest::qWait(50);
    check(object->property("activations").toInt() == 0, "panning over cards never activates a song");
    QMetaObject::invokeMethod(viewport, "cancelFlick");
    QMetaObject::invokeMethod(wall, "resetView");
    const auto burstOrigin = camera();
    QTest::mousePress(&host, Qt::LeftButton, Qt::NoModifier, press);
    for (int i = 1; i <= 3; ++i) QTest::mouseMove(&host, press + QPoint(i * 16, i * 8), 10);
    check(QTest::qWaitFor([&] { return QLineF(camera(), burstOrigin - QPointF(48 * .85, 24 * .85)).length() < .5; }, 500),
          "the drag gesture is active before the burst");
    const auto beforeBurst = camera();
    QSignalSpy cameraCommits(wall, SIGNAL(visibilityCameraChanged()));
    const auto sendDragMove = [&](const QPoint& point) {
        QMouseEvent event(QEvent::MouseMove, point, point, host.mapToGlobal(point),
                          Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&host, &event);
    };
    for (int i = 1; i <= 12; ++i) sendDragMove(press + QPoint(48 + i * 3, 24 + i * 2));
    check(camera() == beforeBurst && cameraCommits.isEmpty(),
          "a burst of pointer events only updates the pending world coordinates");
    check(QTest::qWaitFor([&] { return cameraCommits.count() > 0; }, 500)
              && cameraCommits.count() == 1
              && QLineF(camera(), burstOrigin - QPointF(84 * .85, 48 * .85)).length() < .5,
          "the next scene graph frame commits the newest pointer sample once");
    QTest::mouseRelease(&host, Qt::LeftButton, Qt::NoModifier, press + QPoint(84, 48));
    QMetaObject::invokeMethod(viewport, "cancelFlick");
    QMetaObject::invokeMethod(wall, "resetView");
    QQuickItem* clickedCover = nullptr;
    const auto coverCenter = [](QQuickItem* tile) {
        return tile->mapToScene(QPointF(tile->width() / 2, tile->height() / 2)).toPoint();
    };
    check(QTest::qWaitFor([&] {
        if (wall->property("layoutTransitioning").toBool()) return false;
        for (auto* tile : visibleCards()) {
            if (!tile->property("artworkReady").toBool() || tile->property("selected").toBool()) continue;
            const auto center = tile->mapToItem(wall, QPointF(tile->width() / 2, tile->height() / 2));
            if (!QRectF(20, 180, wall->width() - 40, wall->height() - 210).contains(center)) continue;
            clickedCover = tile;
            return true;
        }
        return false;
    }, 800), "single click targets an unselected ready cover in the sparse grid");
    auto* focusedMask = find(clickedCover, "coverWallMask");
    check(focusedMask, "the clicked cover has an interaction mask");
    QTest::mouseMove(&host, coverCenter(clickedCover));
    check(QTest::qWaitFor([&] {
        return clickedCover->property("hovered").toBool() && focusedMask->opacity() < 0.11
            && clickedCover->property("artworkOpacity").toReal() == 1;
    }, 800), "the preview is fully visible and bright before the click");
    const qreal previewMask = focusedMask->opacity();
    const int clickedRow = clickedCover->property("sourceIndex").toInt();
    QTest::mouseClick(&host, Qt::LeftButton, Qt::NoModifier, coverCenter(clickedCover));
    check(clickedCover->property("selected").toBool() && object->property("activations").toInt() == 1
              && object->property("activatedRow").toInt() == clickedRow,
          "one click focuses an unfocused cover and starts its original track row");
    const auto originalPlayingTrack = workspace->property("currentTrack");
    const qreal focusSide = wall->property("selectedCoverSide").toReal();
    check(clickedCover->size() != QSizeF(focusSide, focusSide),
          "the playback backend can report playing before the selected cover finishes expanding");
    workspace->setProperty("currentTrack", clickedCover->property("track"));
    workspace->setProperty("playbackOpening", true);
    QTest::qWait(60);
    check(focusedMask->opacity() <= previewMask + .01 && clickedCover->property("artworkOpacity").toReal() == 1,
          "an opening track keeps its preview and the same shade through reflow");
    workspace->setProperty("playbackPlaying", true);
    workspace->setProperty("playbackOpening", false);
    check(!clickedCover->property("playing").toBool() && !clickedCover->property("accentVisible").toBool()
              && clickedCover->property("showTrack").toBool() && clickedCover->property("artworkReady").toBool()
              && clickedCover->property("artworkOpacity").toReal() == 1,
          "the rectangular tile keeps the image and waits for six-by-six before showing playback styling");
    QTest::mouseClick(&host, Qt::LeftButton, Qt::NoModifier, coverCenter(clickedCover));
    check(object->property("playbackToggles").toInt() == 1 && !workspace->property("playbackPlaying").toBool()
              && clickedCover->property("selected").toBool(),
          "one click pauses the focused track while its layout is still expanding");
    check(QTest::qWaitFor([&] {
        return !wall->property("layoutTransitioning").toBool() && clickedCover->size() == QSizeF(focusSide, focusSide);
    }, 800), "selected cover settles at its six-by-six hit position");
    QTest::mouseClick(&host, Qt::LeftButton, Qt::NoModifier, coverCenter(clickedCover));
    check(object->property("playbackToggles").toInt() == 2 && workspace->property("playbackPlaying").toBool()
              && object->property("activations").toInt() == 1,
          "one click resumes the focused cover through the existing playback toggle");
    const auto maskIsFading = [focusedMask] {
        return focusedMask->opacity() > 0.2 && focusedMask->opacity() < 0.9;
    };
    QTest::mouseMove(&host, coverCenter(clickedCover));
    check(QTest::qWaitFor([&] {
        return clickedCover->property("hovered").toBool() && focusedMask->opacity() < 0.11;
    }, 600), "the playing mask settles with the pointer over the cover");
    QTest::mouseClick(&host, Qt::LeftButton, Qt::NoModifier, coverCenter(clickedCover));
    check(!workspace->property("playbackPlaying").toBool() && focusedMask->opacity() < 0.2
              && QTest::qWaitFor(maskIsFading, 400),
          "pausing under the pointer brings the mask back gradually");
    check(QTest::qWaitFor([&] { return focusedMask->opacity() > 0.99; }, 600),
          "the paused mask settles at full opacity");
    QTest::mouseClick(&host, Qt::LeftButton, Qt::NoModifier, coverCenter(clickedCover));
    check(workspace->property("playbackPlaying").toBool() && focusedMask->opacity() > 0.9
              && QTest::qWaitFor(maskIsFading, 400),
          "resuming under the pointer lowers the mask gradually");
    QTest::mouseMove(&host, QPoint(-24, -24));
    check(QTest::qWaitFor([&] {
        return clickedCover->property("playing").toBool() && !clickedCover->property("hovered").toBool()
            && clickedCover->property("hoverProgress").toReal() == 1 && focusedMask->opacity() < 0.11;
    }, 800),
          "playing keeps the expanded and brightened appearance after pointer exit");
    auto* focusedBlock = clickedCover->property("blockHost").value<QQuickItem*>();
    QQuickItem* hoveredPeer = nullptr;
    const QRectF hoverArea(20, 180, wall->width() - 40, wall->height() - 210);
    for (auto* peer : visibleCards()) {
        if (peer->property("blockHost").value<QQuickItem*>() == focusedBlock || !peer->property("artworkReady").toBool())
            continue;
        const QRectF peerBounds(peer->mapToItem(wall, QPointF()), peer->size());
        const auto hitArea = peerBounds.intersected(hoverArea);
        if (hitArea.width() < 10 || hitArea.height() < 10) continue;
        QTest::mouseMove(&host, wall->mapToScene(hitArea.center()).toPoint());
        if (peer->property("hovered").toBool()) { hoveredPeer = peer; break; }
    }
    check(hoveredPeer && focusedBlock && clickedCover->z() > hoveredPeer->z()
              && focusedBlock->z() > hoveredPeer->property("blockHost").value<QQuickItem*>()->z(),
          "the focused playing cover stays above a real hover in another block");
    const auto outgoingFocus = clickedCover->property("tileKey");
    wall->setProperty("selectedTile", hoveredPeer->property("tileKey"));
    check(clickedCover->property("artworkReady").toBool() && clickedCover->property("artworkOpacity").toReal() == 1
              && !clickedCover->property("playing").toBool(),
          "the outgoing track retains its decoded image when focus changes ahead of playback");
    wall->setProperty("selectedTile", outgoingFocus);
    QTest::mouseMove(&host, QPoint(-24, -24));
    workspace->setProperty("playbackPlaying", false);
    check(QTest::qWaitFor([&] { return clickedCover->property("hoverProgress").toReal() == 0; }, 800)
              && clickedCover->property("selected").toBool(),
          "pausing clears the playback hover appearance while preserving selection");
    workspace->setProperty("currentTrack", originalPlayingTrack);
    workspace->setProperty("presentationActive", false);
    const auto beforeDisabled = workspace->property("currentIndex");
    QMetaObject::invokeMethod(workspace, "selectPage", Q_ARG(QVariant, 0));
    check(workspace->property("currentIndex") == beforeDisabled && !wall->property("active").toBool(),
          "window transitions suspend page switching and map interaction");
    workspace->setProperty("presentationActive", true);
    check(QMetaObject::invokeMethod(object.get(), "setCoverCount", Q_ARG(QVariant, 32)), "prepare sufficient unique artwork");
    QTest::qWait(80);
    int gridCheck = 0;
    const auto checkLiveGrid = [&](bool enough) {
        ++gridCheck;
        const auto cards = visibleCards();
        QList<QRectF> bounds;
        QSet<QString> identities;
        int empty = 0;
        const qreal gap = wall->property("gap").toReal(), pitch = wall->property("pitch").toReal();
        for (auto* item : cards) {
            const auto rect = QRectF(item->mapToItem(wall, QPointF()), item->size());
            for (const auto& other : bounds) check(!rect.intersects(other), "actual animation frames never cross or overlap");
            bounds.append(rect);
            if (!wall->property("layoutTransitioning").toBool()) {
                check((rect.width() + gap) / pitch >= 2 - .001 && (rect.height() + gap) / pitch >= 2 - .001,
                      "settled covers never fall below 2x2 cells");
                check(rect.width() + gap <= 2 * (rect.height() + gap) + .001
                          && rect.height() + gap <= 2 * (rect.width() + gap) + .001,
                      "settled covers keep their aspect ratio within 2:1");
                check(item->property("selected").toBool() || (rect.width() + gap <= 5 * pitch + .001
                          && rect.height() + gap <= 5 * pitch + .001), "ordinary covers never settle on a six-cell side");
            }
            if (item->property("emptySlot").toBool()) {
                ++empty;
                continue;
            }
            const auto identity = item->property("coverIdentity").toString();
            if (identity.isEmpty() || identities.contains(identity))
                std::fprintf(stderr, "grid %d duplicate at tile %s, camera %.1f/%.1f, progress %.3f\n",
                    gridCheck, qPrintable(item->property("tileKey").toString()), camera().x(), camera().y(),
                    wall->property("layoutProgress").toReal());
            check(!identity.isEmpty() && !identities.contains(identity), "refill uses distinct covers rather than repeats");
            identities.insert(identity);
        }
        std::function<void(QQuickItem*)> pending = [&](QQuickItem* item) {
            if (item->objectName() == "coverWallPendingTile" && item->isVisible()) {
                const QRectF rect(item->mapToItem(wall, QPointF()), item->size());
                for (const auto& other : bounds) check(!rect.intersects(other), "loading frame never overlaps a ready cover");
                bounds.append(rect);
            }
            for (auto* child : item->childItems()) pending(child);
        };
        pending(wall);
        for (int y = 7; y < wall->height(); y += 35)
            for (int x = 7; x < wall->width(); x += 35) {
                bool covered = false;
                for (const auto& rect : bounds)
                    covered |= QRectF(rect.topLeft(), rect.size() + QSizeF(gap, gap)).contains(QPointF(x, y));
                check(covered, "visible region stays tiled except for the intentional card padding");
            }
        if (enough) {
            // 新孵化的分割槽位可先画占位，补位逻辑通过 Qt.callLater 在后续事件提交。
            const bool filled = empty == 0 || (wall->property("layoutTransitioning").toBool() && QTest::qWaitFor([&] {
                const auto visible = visibleCards();
                return std::none_of(visible.begin(), visible.end(), [](QQuickItem* item) {
                    return item->property("emptySlot").toBool();
                });
            }, 100));
            if (!filled) std::fprintf(stderr, "grid %d has empty covers at progress %.3f, camera %.1f/%.1f\n",
                gridCheck, wall->property("layoutProgress").toReal(), camera().x(), camera().y());
            check(filled, "sufficient queue data fills every visible card");
        }
    };
    checkLiveGrid(true);
    // 固定视口与选择，避免跟随播放触发的重排让卡片进出视口，干扰数据更新的图片重载计数。
    wall->setProperty("followPlayingSelection", false);
    wall->setProperty("autoSelectPending", false);
    check(QTest::qWaitFor([&] { return !wall->property("layoutTransitioning").toBool(); }, 500),
          "incremental data checks start with a settled cover layout");
    // 对实例、曲目快照和图片加载状态分别计数，防止“看起来没变”的整池重建回归。
    struct RetainedCover {
        QPointer<QQuickItem> card, image;
        QString key;
        std::unique_ptr<QSignalSpy> tracks, sources, sizes, statuses;
    };
    std::vector<RetainedCover> retained;
    for (auto* card : visibleCards()) {
        if (card->property("emptySlot").toBool()) continue;
        auto* image = find(card, "coverWallImage");
        check(QTest::qWaitFor([&] { return image->property("status").toInt() == 1; }, 2000), "retained cover is ready");
        const auto watch = [](QObject* object, const char* property) {
            const auto signal = object->metaObject()->property(object->metaObject()->indexOfProperty(property)).notifySignal();
            return std::make_unique<QSignalSpy>(object, signal);
        };
        retained.push_back({card, image, card->property("tileKey").toString(), watch(card, "track"),
            watch(image, "source"), watch(image, "sourceSize"), watch(image, "status")});
    }
    check(retained.size() > 2, "retain several real covers for incremental update checks");
    const auto clearWatches = [&] {
        for (auto& value : retained) {
            value.tracks->clear(); value.sources->clear(); value.sizes->clear(); value.statuses->clear();
        }
    };
    const auto noImageReload = [&](const char* change) {
        for (const auto& value : retained) {
            if (!value.card || !value.image || !value.sources->isEmpty() || !value.sizes->isEmpty() || !value.statuses->isEmpty())
                std::fprintf(stderr, "%s reloaded cover at %s (source/size/status = %lld/%lld/%lld)\n", change,
                    qPrintable(value.key), static_cast<long long>(value.sources->count()),
                    static_cast<long long>(value.sizes->count()), static_cast<long long>(value.statuses->count()));
            check(value.card && value.image && value.sources->isEmpty() && value.sizes->isEmpty() && value.statuses->isEmpty(),
                  "existing cover and decoded image survive without reload");
        }
    };
    auto* metadataCard = retained.front().card.data();
    const auto originalTitle = metadataCard->property("title").toString();
    QQuickItem* titleLabel = nullptr;
    for (auto* child : metadataCard->findChildren<QQuickItem*>()) {
        if (child->isVisible() && child->property("text").toString() == originalTitle) {
            titleLabel = child;
            break;
        }
    }
    check(titleLabel, "visible cover paints its title");
    const int metadataIndex = metadataCard->property("sourceIndex").toInt();
    QMetaObject::invokeMethod(object.get(), "changeUiState", Q_ARG(QVariant, metadataIndex));
    QTest::qWait(40);
    noImageReload("UI roles");
    for (const auto& value : retained) check(value.tracks->isEmpty(), "selection and membership roles never republish cover snapshots");
    metadataCard->setProperty("showMetadata", false);
    QMetaObject::invokeMethod(object.get(), "changeTitle", Q_ARG(QVariant, metadataIndex), Q_ARG(QVariant, "Updated cover title"));
    QTest::qWait(40);
    check(metadataCard->property("title").toString() == "Updated cover title", "changed row publishes its current title");
    check(!titleLabel->isVisible() && titleLabel->property("text").toString() == originalTitle,
          "hidden cover text avoids layout on metadata updates");
    metadataCard->setProperty("showMetadata", true);
    check(QTest::qWaitFor([&] {
        return titleLabel->isVisible() && titleLabel->property("text").toString() == "Updated cover title";
    }, 300), "revealed cover text immediately uses current metadata");
    noImageReload("title change");
    for (const auto& value : retained)
        check(value.tracks->count() == (value.card == metadataCard ? 1 : 0), "only changed row updates its cover snapshot");
    clearWatches();
    QMetaObject::invokeMethod(object.get(), "changeCoverVariant", Q_ARG(QVariant, metadataIndex));
    QTest::qWait(40);
    noImageReload("cover URL size change");
    workspace->setProperty("currentTrack", QVariantMap{{"path", "fixture-1"}, {"songId", 2}, {"title", "Supplemented metadata"}});
    QTest::qWait(40);
    noImageReload("current song change");
    check(workspace->property("coverModel").value<QObject*>() == object->property("tracks").value<QObject*>(),
          "same queue retains its cover model while the current song changes");
    QMetaObject::invokeMethod(object.get(), "copyReversedQueue");
    auto* originalModel = object->property("tracks").value<QObject*>();
    auto* alternateModel = object->property("alternateTracks").value<QObject*>();
    workspace->setProperty("sourceModels", QVariantList{QVariant::fromValue(alternateModel), QVariant::fromValue(originalModel)});
    QTest::qWait(70);
    check(wall->property("renderModel").value<QObject*>() == alternateModel, "explicit queue change selects its new data source");
    noImageReload("queue switch");
    for (const auto& value : retained) {
        check(value.tracks->isEmpty(), "queue reorder relocates row numbers without republishing identical artwork");
        const auto index = value.card->property("sourceIndex").toInt();
        const auto title = value.card->property("title").toString();
        check(title == "Updated cover title" || title == QString("Cover %1").arg(999 - index),
              "retained artwork still addresses the correct row in the replacement queue");
    }
    workspace->setProperty("sourceModels", QVariantList{QVariant::fromValue(originalModel)});
    QTest::qWait(70);
    noImageReload("queue replacement");
    QMetaObject::invokeMethod(object.get(), "rebuildTracksReversed");
    QTest::qWait(70);
    noImageReload("queue row reorder");
    check(workspace->property("coverModel").value<QObject*>() == originalModel,
          "temporary empty state during model replacement does not switch the cover data source");
    for (const auto& value : retained) check(value.tracks->isEmpty(), "same model replacement preserves unchanged render snapshots");
    QMetaObject::invokeMethod(object.get(), "rebuildTracksReversed");
    QTest::qWait(70);
    noImageReload("queue row order restored");
    clearWatches();
    QMetaObject::invokeMethod(object.get(), "changeCover", Q_ARG(QVariant, metadataIndex));
    QTest::qWait(70);
    check(retained.front().sources->count() == 1, "new artwork reloads only the affected image");
    for (size_t i = 1; i < retained.size(); ++i)
        check(retained[i].sources->isEmpty() && retained[i].statuses->isEmpty(), "unrelated cover textures survive an artwork update");
    clearWatches();
    auto* selectedCard = metadataCard;
    wall->setProperty("selectedTile", selectedCard->property("tileKey"));
    QTest::qWait(420);
    auto* selectedImage = find(selectedCard, "coverWallImage");
    QSignalSpy selectedSource(selectedImage, selectedImage->metaObject()->property(selectedImage->metaObject()->indexOfProperty("source")).notifySignal());
    const auto selectedKey = selectedCard->property("tileKey");
    const int oldCapacity = wall->property("cardCapacity").toInt();
    root->setWidth(2100); root->setHeight(920);
    QTest::qWait(550);
    const int grownCapacity = wall->property("cardCapacity").toInt();
    check(grownCapacity > oldCapacity, "viewport capacity expands across the former repeater reset boundary");
    for (const auto& value : retained) check(value.card && value.image, "pool growth retains every pre-existing delegate and image");
    check(selectedCard->property("tileKey") == selectedKey && selectedSource.isEmpty(), "selected cover retains identity and texture during pool growth");
    const auto wideCards = visibleCards();
    const auto alternative = std::find_if(wideCards.begin(), wideCards.end(), [selectedCard](QQuickItem* card) {
        return card != selectedCard && card->property("artworkVisible").toBool();
    });
    check(alternative != wideCards.end(), "wide viewport has another selectable cover");
    wall->setProperty("selectedTile", (*alternative)->property("tileKey"));
    check(wall->property("runningLayoutRequest").toInt() > 0, "large reflow is solved outside the GUI thread");
    wall->setProperty("selectedTile", selectedKey);
    check(QTest::qWaitFor([&] {
        return wall->property("runningLayoutRequest").toInt() == 0 && !wall->property("layoutTransitioning").toBool();
    }, 1000), "latest large reflow completes after the obsolete request");
    check(qAbs(selectedCard->width() - wall->property("selectedCoverSide").toReal()) < .01 && selectedSource.isEmpty(),
          "latest large reflow expands only the selected slot and retains its texture");
    root->setWidth(1135); root->setHeight(639);
    QTest::qWait(550);
    check(wall->property("cardCapacity").toInt() == grownCapacity, "pool shrink preserves cached spare blocks");
    check(selectedCard->property("tileKey") == selectedKey && selectedSource.isEmpty(), "restore retains selected cover instead of refreshing the entire wall");
    checkLiveGrid(true);
    for (int selection = 0; selection < 5; ++selection) {
        QQuickItem* target = nullptr;
        for (auto* candidate : visibleCards()) {
            if (!candidate->property("emptySlot").toBool() && !candidate->property("selected").toBool()) {
                target = candidate; break;
            }
        }
        check(target, "another nearby cover remains selectable during reflow");
        const int retainedIndex = target->property("sourceIndex").toInt();
        wall->setProperty("selectedTile", target->property("tileKey"));
        auto* targetEffect = find(target, "coverWallImageEffect");
        auto* targetMask = find(target, "coverWallMask");
        check(wall->property("layoutTransitioning").toBool() && targetEffect && targetEffect->isVisible()
                  && targetMask && targetMask->opacity() > 0.99,
              "selected reflow keeps the cover shadow and tint mask");
        for (int frame = 0; frame < 3; ++frame) { QTest::qWait(22); checkLiveGrid(true); }
        check(target->property("sourceIndex").toInt() == retainedIndex, "selection retains the clicked artwork identity");
        if (selection == 2) { pan(900, 0); QTest::qWait(22); checkLiveGrid(true); }
    }
    QTest::qWait(420);
    checkLiveGrid(true);
    QQuickItem* splitCard = nullptr;
    std::function<void(QQuickItem*)> findSplit = [&](QQuickItem* item) {
        if (!splitCard && item->objectName() == "coverWallCard" && item->property("slotIndex").toInt() >= 7
                && item->width() > 0 && item->height() > 0) splitCard = item;
        for (auto* child : item->childItems()) findSplit(child);
    };
    findSplit(wall);
    check(splitCard, "six-cell neighbor regions create independent smaller covers");
    const auto splitCenter = splitCard->mapToItem(wall, QPointF(splitCard->width()/2, splitCard->height()/2));
    pan(splitCenter.x() - wall->width()/2, splitCenter.y() - wall->height()/2);
    QTest::qWait(80);
    check(splitCard->isVisible() && !splitCard->property("emptySlot").toBool(), "a split cover keeps its slot when brought into view");
    const auto splitKey = splitCard->property("tileKey");
    const auto splitTitle = splitCard->property("title");
    const int splitIndex = splitCard->property("sourceIndex").toInt();
    auto* splitImage = find(splitCard, "coverWallImage");
    QSignalSpy splitReloads(splitImage, splitImage->metaObject()->property(splitImage->metaObject()->indexOfProperty("source")).notifySignal());
    QTest::mouseClick(&host, Qt::LeftButton, Qt::NoModifier,
        splitCard->mapToScene(QPointF(splitCard->width()/2, splitCard->height()/2)).toPoint());
    QTest::qWait(60);
    checkLiveGrid(true);
    QTest::qWait(360);
    check(splitCard->property("selected").toBool() && wall->property("selectedTile") == splitKey
              && splitCard->property("sourceIndex").toInt() == splitIndex && splitCard->property("title") == splitTitle,
          "clicking a split cover selects the exact original track");
    check(qAbs(splitCard->width() - wall->property("selectedCoverSide").toReal()) < .01
              && splitCard->width() == splitCard->height() && splitReloads.isEmpty(),
          "split cover grows to 6x6 without replacing its image source");
    checkLiveGrid(true);
    // 根占位不变，只扩展内部视觉框；鼠标在扩展出的 Padding 内仍应保持悬停。
    QTest::mouseMove(&host, QPoint(-24, -24));
    check(QTest::qWaitFor([&] { return splitCard->property("hoverProgress").toReal() == 0; }, 500),
          "cover hover clears when the pointer leaves the window");
    auto* splitVisual = find(splitCard, "coverWallVisual");
    const auto hoverLayoutSize = splitCard->size();
    const auto hoverSourceSize = splitImage->property("sourceSize");
    QTest::mouseMove(&host, splitCard->mapToScene(QPointF(splitCard->width()/2, splitCard->height()/2)).toPoint());
    QTest::qWait(60);
    check(splitCard->property("hovered").toBool() && splitCard->property("hoverProgress").toReal() > 0
              && splitCard->property("hoverProgress").toReal() < 1 && splitVisual && splitVisual->width() > splitCard->width(),
          "real pointer hover gradually expands the visual card");
    check(QTest::qWaitFor([&] { return splitCard->property("hoverProgress").toReal() == 1; }, 400),
          "hover expansion settles smoothly");
    const auto hoverGap = wall->property("gap").toReal();
    check(qAbs(splitVisual->width() - splitCard->width() - 2 * hoverGap) < .01
              && qAbs(splitVisual->height() - splitCard->height() - 2 * hoverGap) < .01,
          "hover fills the full padding on all four sides");
    auto* hoverBlock = splitCard->property("blockHost").value<QQuickItem*>();
    auto* hoverTileHost = splitCard->parentItem();
    while (hoverTileHost && hoverTileHost->parentItem() != hoverBlock) hoverTileHost = hoverTileHost->parentItem();
    check(splitCard->z() == 4 && hoverBlock && hoverBlock->z() == 4 && hoverTileHost && hoverTileHost->z() == 4,
          "hover elevation reaches the lazy tile host and its enclosing block");
    QTest::mouseMove(&host, splitVisual->mapToScene(QPointF(hoverGap / 2, splitVisual->height()/2)).toPoint());
    QTest::qWait(25);
    check(splitCard->property("hovered").toBool(), "hover remains active inside the expanded padding");
    QTest::mouseMove(&host, QPoint(-24, -24));
    check(QTest::qWaitFor([&] { return splitCard->property("hoverProgress").toReal() == 0; }, 500),
          "hover fades back without leaving an elevated layer behind");
    check(splitCard->size() == hoverLayoutSize && splitVisual->size() == hoverLayoutSize
              && splitImage->property("sourceSize") == hoverSourceSize && splitReloads.isEmpty() && hoverBlock->z() == 1,
          "hover restores its frame without reflow or cover reload");
    const auto trackBeforeSplitPlayback = workspace->property("currentTrack");
    workspace->setProperty("currentTrack", splitCard->property("track"));
    workspace->setProperty("playbackPlaying", true);
    check(splitCard->z() > 4 && hoverTileHost->z() == splitCard->z() && hoverBlock->z() == splitCard->z(),
          "focused playback raises a split cover, its lazy host and its block above hover");
    workspace->setProperty("playbackPlaying", false);
    wall->setProperty("followPlayingSelection", false);
    workspace->setProperty("currentTrack", trackBeforeSplitPlayback);
    check(QMetaObject::invokeMethod(object.get(), "setCoverCount", Q_ARG(QVariant, 2)), "reduce artwork to insufficient queue data");
    QTest::qWait(80);
    checkLiveGrid(false);
    int emptyCount = 0, artworkCount = 0;
    for (auto* item : visibleCards()) {
        if (item->property("emptySlot").toBool()) {
            ++emptyCount;
            check(!find(item, "coverWallImageEffect")->isVisible(), "empty frame contains no old cover texture");
        } else ++artworkCount;
    }
    check(emptyCount > 0 && artworkCount == 2, "insufficient artwork leaves framed slots and shows each cover only once");
    check(QMetaObject::invokeMethod(object.get(), "clearTracks"), "empty isolated queue");
    QTest::qWait(430);
    checkLiveGrid(false);
    for (auto* item : visibleCards()) check(item->property("emptySlot").toBool(), "empty queue preserves the framed grid");
    const QPointF wheelPoint = viewport->mapToScene(QPointF(viewport->width() / 2, viewport->height() / 2));
    const auto sendWheel = [&](const QPoint& pixels, const QPoint& angle, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QWheelEvent event(wheelPoint, host.mapToGlobal(wheelPoint.toPoint()), pixels, angle,
                          Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(&host, &event);
        check(event.isAccepted(), "cover wall consumes its wheel input");
    };
    const auto wheelStart = camera();
    sendWheel({}, QPoint(0, -120));
    QTest::qWait(45);
    const auto wheelMiddle = camera();
    check(wheelMiddle.y() > wheelStart.y(), "wheel inertia moves in the requested direction");
    QTest::qWait(65);
    check(camera().y() > wheelMiddle.y(), "wheel continues smoothly after the input event ends");
    sendWheel({}, QPoint(0, -120));
    check(QTest::qWaitFor([&] { return !viewport->property("moving").toBool(); }, 1800), "consecutive wheel impulses decelerate to rest");
    check(camera().y() - wheelStart.y() > 72 && camera().y() - wheelStart.y() < 500,
          "wheel momentum accumulates without an excessive runaway distance");
    checkLiveGrid(false);
    const auto reverseStart = camera();
    sendWheel({}, QPoint(0, 120));
    QTest::qWait(45);
    check(camera().y() < reverseStart.y(), "reversed wheel direction responds immediately");
    check(QTest::qWaitFor([&] { return !viewport->property("moving").toBool(); }, 1800), "reversed wheel motion settles");
    const auto horizontalStart = camera();
    sendWheel({}, QPoint(0, -120), Qt::ShiftModifier);
    QTest::qWait(45);
    check(camera().x() > horizontalStart.x(), "shift wheel keeps horizontal momentum navigation");
    check(QTest::qWaitFor([&] { return !viewport->property("moving").toBool(); }, 1800), "horizontal wheel motion settles");
    const auto precisionStart = camera();
    sendWheel(QPoint(0, -20), QPoint(0, -120));
    QTest::qWait(30);
    check(qAbs(camera().y() - precisionStart.y() - 16) < .01, "precision touchpad distance uses the reduced sensitivity");
    const auto precisionEnd = camera();
    QTest::qWait(60);
    check(camera() == precisionEnd, "precision input does not gain a second synthetic inertia tail");
    checkLiveGrid(false);
    wall->setProperty("followPlayingSelection", true);
    check(QMetaObject::invokeMethod(object.get(), "prepareRelocationTrack"), "prepare an isolated playing cover for distant pans");
    QVariant priorPlayingTile;
    const auto checkPlayingTile = [&] {
        QVariant readyTile;
        const bool ready = QTest::qWaitFor([&] {
            for (auto* tile : visibleCards()) {
                if (!tile->property("playing").toBool() || !tile->property("showTrack").toBool()) continue;
                const qreal side = wall->property("selectedCoverSide").toReal();
                check(tile->property("selected").toBool() && qAbs(tile->width() - side) < .01
                          && qAbs(tile->height() - side) < .01,
                      "a playing cover is presented in its six-by-six allocation");
                if (tile->property("artworkReady").toBool()) readyTile = tile->property("tileKey");
            }
            return readyTile.isValid() && readyTile != priorPlayingTile;
        }, 2500);
        if (!ready) std::fprintf(stderr, "playback arrival after %s, focus %s, reserved %s, camera %.1f/%.1f\n",
            qPrintable(priorPlayingTile.toString()), qPrintable(wall->property("selectedTile").toString()),
            qPrintable(wall->property("playbackArrival").value<QJSValue>().property("tileKey").toString()), camera().x(), camera().y());
        check(ready, "the playing cover is ready at the new focus position");
        priorPlayingTile = readyTile;
    };
    const auto beforeRelocationRequests = object->property("activations");
    checkPlayingTile();
    check(QTest::qWaitFor([&] { return !wall->property("navigating").toBool(); }, 500),
          "the initial precision pan settles before the arrival test");
    QSignalSpy navigationChanges(wall, SIGNAL(navigatingChanged()));
    const auto layoutBeforeFastPan = wall->property("layoutRequestId");
    pan(80, 0);
    const auto prepared = wall->property("playbackArrival").value<QJSValue>();
    const auto preparedBounds = prepared.property("bounds").toVariant().toRectF();
    const auto preparedTile = prepared.property("tileKey").toString();
    check(!preparedTile.isEmpty() && !preparedBounds.intersects(QRectF(camera(), wall->size())),
          "the incoming playback block is laid out completely outside the viewport");
    bool enteredWhilePanning = false;
    for (int step = 0; step < 45 && !enteredWhilePanning; ++step) {
        QHash<QString, QRectF> before;
        for (auto* tile : visibleCards()) before.insert(tile->property("tileKey").toString(), tile->property("localRect").toRectF());
        pan(110, 0);
        QTest::qWait(20);
        check(navigationChanges.count() == 1 && wall->property("navigating").toBool(),
              "continuous precision input keeps one navigation state across blocks");
        check(wall->property("layoutRequestId") == layoutBeforeFastPan && !wall->property("layoutTransitioning").toBool(),
              "continuous panning does not reflow the visible layout");
        for (auto* tile : visibleCards()) {
            const auto key = tile->property("tileKey").toString();
            if (before.contains(key)) check(before.value(key) == tile->property("localRect").toRectF(),
                  "tiles shared by consecutive viewports keep their exact geometry");
            if (key == preparedTile && tile->property("playing").toBool() && tile->property("selected").toBool()) {
                const qreal side = wall->property("selectedCoverSide").toReal();
                check(tile->width() == side && tile->height() == side,
                      "the reserved focus enters at its final six-by-six size");
                enteredWhilePanning = wall->property("navigating").toBool();
            }
        }
    }
    check(enteredWhilePanning, "a prepared playback cover enters before panning stops");
    checkPlayingTile();
    check(QTest::qWaitFor([&] { return !wall->property("navigating").toBool(); }, 500)
              && navigationChanges.count() == 2,
          "precision navigation ends once after its input settles");
    checkLiveGrid(false);
    pan(-33000, 29000);
    checkPlayingTile();
    checkLiveGrid(false);
    host.resize(1560, 900);
    root->setSize(QSizeF(1560, 900));
    QTest::qWait(150);
    pan(24000, -19000);
    checkPlayingTile();
    check(object->property("activations") == beforeRelocationRequests, "relocating the playing cover keeps the existing playback request");
    check(warnings.isEmpty(), "cover wall and page switching have no QML warnings");
}

static void checkWrappedEmphasis(QQmlEngine& engine, QTemporaryDir& dir, Oran7LyricsClientFixture& client) {
    const QString phrase = "One more step you're immortal now 'cause";
    QFile file(dir.filePath("wrapped-emphasis.lrc"));
    check(file.open(QIODevice::WriteOnly), "prepare isolated wrapped lyric");
    file.write("[00:05.00]" + phrase.toUtf8() + "\n[00:10.00]Next line\n");
    file.close();
    QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(APP_ROOT)
        + "/src/qml/Components/Oran7GlobalComponents/Oran7LyricsView.qml"));
    std::unique_ptr<QObject> object(component.create());
    if (!object) for (const auto& error : component.errors()) std::fprintf(stderr, "%s\n", qPrintable(error.toString()));
    check(bool(object), "load real lyrics view for wrap boundary");
    auto* view = qobject_cast<QQuickItem*>(object.get());
    view->setProperty("stagePresentation", true);
    view->setProperty("hightLight_LyricsFontSize", 48);
    view->setProperty("deepLight_LyricsFontSize", 36);
    QQuickWindow host;
    host.resize(1500, 600);
    view->setParentItem(host.contentItem());
    view->setSize(host.size());
    host.show();
    client.advance(0);
    emit client.lyricsAvailable(file.fileName());
    QTest::qWait(80);
    auto* list = find(view, "lyricsStageList");
    auto* row = rowAt(list, 0);
    check(row, "real wrapped lyric delegate exists");
    auto* normal = find(row, "stageLyricText");
    auto* bold = find(row, "stageLyricBoldText");
    auto* shadow = find(row, "stageLyricTextContainer");
    check(normal && bold && shadow, "both weights and shared shadow exist");
    const auto normalWidth = QFontMetricsF(normal->property("font").value<QFont>()).horizontalAdvance(phrase);
    const auto boldWidth = QFontMetricsF(bold->property("font").value<QFont>()).horizontalAdvance(phrase);
    check(boldWidth > normalWidth + 4, "fixture exercises different wrapping for normal and bold weights");
    view->setWidth((normalWidth + boldWidth) / 2);
    client.advance(5);
    QTest::qWait(100);
    // 字体回退和 DPI 会影响临界宽度，使用实际 QML 排版寻找一行/两行的边界。
    for (int w = int(boldWidth); w >= int(normalWidth * 0.65); w -= 4) {
        view->setWidth(w);
        QTest::qWait(2);
        if (normal->property("lineCount").toInt() == 1 && bold->property("lineCount").toInt() == 2) break;
    }
    check(normal->property("lineCount").toInt() == 1 && bold->property("lineCount").toInt() == 2,
          "normal lyric fits one line while selected bold lyric wraps to two");
    const auto checkBounds = [&] {
        const auto needed = qMax(normal->implicitHeight(), bold->implicitHeight());
        check(shadow->height() + 0.01 >= needed, "shadow texture contains both wrapped text weights");
        check(row->height() + 0.01 >= needed + 22, "lyric row reserves complete wrapped height and spacing");
        const auto top = row->mapToItem(list, QPointF());
        check(top.y() >= -0.5 && top.y() + row->height() <= list->height() + 0.5,
              "focused wrapped lyric stays fully inside the viewport");
    };
    const auto reservedHeight = row->height();
    checkBounds();
    QTest::qWait(560);
    checkBounds();
    checkFocus(list, 0);
    client.advance(10);
    QTest::qWait(80);
    check(shadow->height() + 0.01 >= bold->implicitHeight(), "fading-out bold lyric is not clipped either");
    check(qAbs(row->height() - reservedHeight) < 0.01, "switching emphasis never changes the reserved wrapping height");
}

static void checkBackdropAndGeometry(QQmlEngine& engine, QTemporaryDir& dir, QStringList& warnings,
                                     Oran7LyricsClientFixture& client, const QString& lyricPath) {
    const auto folder = QStringLiteral(APP_ROOT) + "/src/qml/Components/Oran7GlobalComponents/";
    for (const auto* name : {"Oran7AnimatedWindow.qml", "Oran7LyricsBackdrop.qml", "Oran7LyricsStage.qml",
                             "Oran7LyricsView.qml", "Oran7LyricsVinylDisc.qml", "Oran7RoundedImage.qml"}) {
        QFile input(folder + name), output(dir.filePath(name));
        check(input.open(QIODevice::ReadOnly) && output.open(QIODevice::WriteOnly), "read actual animated window and backdrop");
        auto data = input.readAll();
        // 只替换全局服务的导入，几何、动画、模糊生产代码保持原样。
        data.replace("import \"../../Basic\"", "import BasicConfig 1.0");
        data.replace("import \"../../Settings/GlobalSettings\"", "");
        data.replace("qrc:/image/Oran7.png", QUrl::fromLocalFile(QStringLiteral(APP_ROOT) + "/image/Oran7.png").toEncoded());
        output.write(data);
    }
    QQmlPropertyMap settings;
    settings.insert("openAnimatedWindowCount", 0);
    engine.rootContext()->setContextProperty("Oran7MainUiSetting", &settings);
    QQmlComponent fixture(&engine);
    fixture.setData(R"qml(
import QtQuick
Item {
    id: fixture
    width: 1280; height: 720
    Rectangle { id: background; anchors.fill: parent; color: "#4b375d" }
    Rectangle { id: icon; x: 60; y: 620; width: 48; height: 48; radius: 24; color: "#eeeeee" }
    function open() { animated.open(icon) }
    function close() { animated.isAnimating = true; animated.state = "iconState" }
    Oran7AnimatedWindow {
        id: animated
        objectName: "fixtureAnimatedWindow"
        stableContentGeometry: true
        showCloseButton: false
        animDuration: 260
        Oran7LyricsBackdrop {
            anchors.fill: parent
            backgroundSource: background
            renderingActive: animated.visible
            transitionActive: (animated.isAnimating && animated.state !== "fullscreenState") || animated.contentGeometryPending
        }
        Oran7LyricsStage {
            anchors.fill: parent
            songTitle: "Fixture"
            presentationActive: animated.visible && !animated.isAnimating
        }
    }
})qml", QUrl::fromLocalFile(dir.filePath("backdrop-fixture.qml")));
    std::unique_ptr<QObject> object(fixture.create());
    if (!object) for (const auto& error : fixture.errors()) std::fprintf(stderr, "%s\n", qPrintable(error.toString()));
    check(bool(object), "real animated window instantiates with the low resolution backdrop");
    QQuickWindow host;
    host.resize(1280, 720);
    auto* root = qobject_cast<QQuickItem*>(object.get());
    root->setParentItem(host.contentItem());
    host.show();
    auto* animated = find(root, "fixtureAnimatedWindow");
    auto* area = find(root, "animatedWindowContentArea");
    auto* backdrop = find(root, "lyricsWindowBackground");
    auto* capture = find(root, "lyricsBackdropCapture");
    check(animated && area && backdrop && capture, "actual geometry and sampling items exist");
    check(!backdrop->property("samplingLive").toBool(), "closed lyric window does not sample the main background");
    check(QMetaObject::invokeMethod(root, "open"), "start production open transition");
    emit client.lyricsAvailable(lyricPath);
    client.advance(9);
    check(area->size() == QSizeF(1280, 720), "content is laid out at final size before the first animation frame");
    QSignalSpy widthChanges(area, SIGNAL(widthChanged()));
    QSignalSpy heightChanges(area, SIGNAL(heightChanged()));
    QTest::qWait(100);
    check(animated->property("isAnimating").toBool(), "sample inside opening animation");
    check(backdrop->property("samplingLive").toBool(), "opening samples the smoothly moving background instead of freezing parallax");
    auto sampleSize = backdrop->property("sampleSize").toSize();
    check(sampleSize.width() > 1 && sampleSize.height() > 1 && qMax(sampleSize.width(), sampleSize.height()) <= 768,
          "first opening captures a bounded texture before animation finishes");
    check(QTest::qWaitFor([&] { return !animated->property("isAnimating").toBool(); }, 1200), "opening completes");
    check(widthChanges.count() == 0 && heightChanges.count() == 0, "open animation never resizes the content layout");
    check(backdrop->property("samplingLive").toBool(), "video backdrop resumes live updates once opening settles");
    QTest::qWait(30);
    auto* list = find(root, "lyricsStageList");
    checkFocus(list, 2);
    auto* shortRow = rowAt(list, 3);
    auto* shortText = find(shortRow, "stageLyricText");
    auto* shortShadow = find(shortRow, "stageLyricTextContainer");
    const auto fixedFont = shortText->property("font").value<QFont>();
    const auto fixedShadowWidth = shortShadow->width();

    widthChanges.clear(); heightChanges.clear();
    for (int i = 0; i < 8; ++i) {
        root->setSize(QSizeF(1160 - i * 35, 680 - i * 14));
        QTest::qWait(12);
        check(area->size() == root->size(), "continuous resize immediately supplies the actual layout width and height");
        const auto origin = area->mapToItem(root, QPointF());
        const auto unitX = area->mapToItem(root, QPointF(1,0)) - origin;
        const auto unitY = area->mapToItem(root, QPointF(0,1)) - origin;
        check(qAbs(unitX.x()-1) < 0.001 && qAbs(unitY.y()-1) < 0.001,
              "native resize never stretches the lyrics content transform");
        check(shortText->property("font").value<QFont>() == fixedFont, "resize uses one stable glyph texture size");
        check(qAbs(shortShadow->width() - fixedShadowWidth) < 0.01, "short lyric shadow never reallocates to full viewport width");
        checkFocus(list, 2);
        check(backdrop->property("sampleSize").toSize() == sampleSize, "continuous resize does not allocate new blur textures");
        check(!backdrop->property("samplingLive").toBool(), "continuous resize freezes background sampling");
    }
    const auto changesBeforeSettling = widthChanges.count() + heightChanges.count();
    QTest::qWait(300);
    check(area->size() == root->size(), "settled resize already has the correct layout");
    check(widthChanges.count() + heightChanges.count() == changesBeforeSettling,
          "releasing native resize does not trigger a second layout jump");
    check(backdrop->property("sampleSize").toSize() == sampleSize, "settled resize also retains the existing blur texture allocation");
    sampleSize = backdrop->property("sampleSize").toSize();
    check(qMax(sampleSize.width(), sampleSize.height()) <= 768, "settled background stays within the texture budget");
    check(backdrop->property("samplingLive").toBool(), "settled resize restores live background sampling");

    widthChanges.clear(); heightChanges.clear();
    check(QMetaObject::invokeMethod(root, "close"), "start production close transition");
    QTest::qWait(90);
    check(!backdrop->property("samplingLive").toBool(), "closing also freezes the captured background");
    check(QTest::qWaitFor([&] { return !animated->isVisible(); }, 1200), "closing completes and hides the window");
    check(widthChanges.count() == 0 && heightChanges.count() == 0, "close animation never resizes the content layout");
    check(settings.value("openAnimatedWindowCount").toInt() == 0, "theme window counter remains balanced");
    check(warnings.isEmpty(), "animated backdrop has no QML warnings");
}

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "software");
    qputenv("QT_QUICK_CONTROLS_STYLE", "Basic");
    QGuiApplication app(argc, argv);
    const bool layoutPreview = app.arguments().contains("--layout-preview");
    QFontDatabase::addApplicationFont("C:/Windows/Fonts/msyh.ttc");
    // 离屏后端需显式载入粗体字面，避免以等宽度的合成粗体掩盖换行临界情况。
    QFontDatabase::addApplicationFont("C:/Windows/Fonts/msyhbd.ttc");
    app.setFont(QFont("Microsoft YaHei"));
    QTemporaryDir dir;
    check(dir.isValid(), "isolated lyric directory");
    QFile lrc(dir.filePath("stage.lrc"));
    check(lrc.open(QIODevice::WriteOnly), "create fake LRC");
    lrc.write(QString::fromUtf8(
        "[00:01.00]风穿过了安静的街道\n"
        "[00:05.00]让我们在这一刻相遇\n"
        "[00:09.00]这是一句很长很长的歌词，跨过街灯与漫长的夜色，在这里自然换行，也应完整呈现\n"
        "[00:13.00]听见远方的回声\n"
        "[00:17.00]沿着光慢慢前行\n"
        "[00:21.00]When the night is falling, every little light will find its way back home\n"
        "[00:25.00]最后一句也能停在焦点\n").toUtf8());
    lrc.close();

    Oran7LyricsClientFixture client;
    QQmlPropertyMap basic, theme;
    basic.insert("globalPlayingFocus", 0);
    basic.insert("globalPlayer_MusicPlayerIndex", 0);
    basic.insert("runningInfinitePropertyAnimation", false);
    theme.insert("Primary", QVariantMap{{"durationFast", 120}});
    qmlRegisterSingletonInstance("Client", 1, 0, "Client", &client);
    qmlRegisterSingletonInstance("BasicConfig", 1, 0, "BasicConfig", &basic);
    qmlRegisterSingletonInstance("Oran7UI.Impl", 1, 0, "Oran7Theme", &theme);
    qmlRegisterType<Oran7LyricsModel>("LyricsModel", 1, 0, "LyricsModel");

    QQmlEngine engine;
    QStringList warnings;
    QObject::connect(&engine, &QQmlEngine::warnings, [&](const QList<QQmlError>& errors) {
        for (const auto& error : errors) {
            warnings.append(error.toString());
            std::fprintf(stderr, "%s\n", qPrintable(error.toString()));
        }
    });
    if (app.arguments().contains("--backdrop-only")) {
        checkBackdropAndGeometry(engine, dir, warnings, client, lrc.fileName());
        std::printf("PASS: %d lyrics backdrop checks\n", checks);
        return 0;
    }
    if (app.arguments().contains("--wrap-only")) {
        checkWrappedEmphasis(engine, dir, client);
        check(warnings.isEmpty(), "wrapped emphasis has no QML warnings");
        std::printf("PASS: %d wrapped lyric checks\n", checks);
        return 0;
    }
    if (app.arguments().contains("--workspace-only")) {
        checkWorkspace(engine, warnings, dir.path());
        std::printf("PASS: %d lyrics workspace checks\n", checks);
        return 0;
    }
    checkBottomDockInput(engine);
    auto componentFolder = QStringLiteral(APP_ROOT) + "/src/qml/Components/Oran7GlobalComponents/";
    if (layoutPreview) {
        // 软件后端不支持 DropShadow；独立预览进程只关闭临时副本的纹理层。
        // 默认验证进程始终加载未替换的生产组件，避免在运行中切换 Qt 的阴影资源。
        for (const auto* name : {"Oran7LyricsStage.qml", "Oran7LyricsView.qml", "Oran7LyricsVinylDisc.qml", "Oran7RoundedImage.qml"}) {
            QFile input(componentFolder + name), output(dir.filePath(name));
            check(input.open(QIODevice::ReadOnly) && output.open(QIODevice::WriteOnly), "prepare isolated layout-only copy");
            auto data = input.readAll();
            data.replace("layer.enabled: true", "layer.enabled: false");
            output.write(data);
        }
        componentFolder = dir.path() + "/";
    }
    const auto url = QUrl::fromLocalFile(componentFolder + "Oran7LyricsStage.qml");
    QQmlComponent component(&engine, url);
    std::unique_ptr<QObject> stage(component.create());
    if (!stage) for (const auto& error : component.errors()) std::fprintf(stderr, "%s\n", qPrintable(error.toString()));
    check(bool(stage), "production lyrics stage instantiates");
    auto* item = qobject_cast<QQuickItem*>(stage.get());
    QQuickWindow window;
    window.setColor(QColor("#171520"));
    window.resize(1135, 639);
    item->setParentItem(window.contentItem());
    item->setSize(window.size());
    item->setProperty("songTitle", QString::fromUtf8("在夜色中 · 第一版歌词舞台"));
    item->setProperty("artist", "Oran7 / Design study");
    item->setProperty("songIdentity", "fixture-one");
    window.show();
    QTest::qWait(80);
    auto* view = find(item, "lyricsStageView");
    auto* list = find(item, "lyricsStageList");
    auto* area = find(item, "lyricsStageArea");
    auto* close = find(item, "lyricsStageClose");
    check(view && list && area && close, "production stage and lyric controls exist");
    emit client.lyricsAvailable(lrc.fileName());
    client.advance(1);
    QTest::qWait(600);
    check(view->property("lineCount").toInt() == 7, "real model supplies all lyric rows");
    checkFocus(list, 0);
    check(area->y() >= item->property("contentTop").toReal(), "lyrics do not overlap song header");
    check(area->y() + area->height() <= item->height() - 100, "existing BottomPage retains its bottom clearance");

    client.advance(9);
    QTest::qWait(650);
    checkFocus(list, 2);
    auto* longRow = rowAt(list, 2);
    auto* text = find(longRow, "stageLyricText");
    check(text && text->property("lineCount").toInt() > 1, "long lyric wraps instead of truncating");
    const auto font = text->property("font").value<QFont>();
    const auto rowHeight = longRow->height();
    client.advance(13);
    QTest::qWait(140);
    check(text->property("font").value<QFont>() == font, "font texture size is fixed during emphasis animation");
    check(qAbs(longRow->height() - rowHeight) < 0.01, "emphasis animation does not reflow lyric rows");
    QTest::qWait(520);
    checkFocus(list, 3);
    QDir().mkpath(QStringLiteral(APP_ROOT) + "/build/refactor-work/lyrics-stage-20261130");
    if (layoutPreview) check(window.grabWindow().save(QStringLiteral(APP_ROOT)
        + "/build/refactor-work/lyrics-stage-20261130/stage-wide.png"), "save isolated layout preview");

    client.advance(25);
    QTest::qWait(650);
    checkFocus(list, 6);
    view->setProperty("userInteracting", true);
    const auto savedY = list->property("contentY").toReal();
    client.advance(17);
    QTest::qWait(600);
    check(qAbs(list->property("contentY").toReal() - savedY) < 0.01, "manual browsing is not pulled back by a line change");
    view->setProperty("userInteracting", false);
    item->setProperty("presentationActive", false);
    client.advance(5);
    item->setProperty("presentationActive", true);
    QTest::qWait(100);
    checkFocus(list, 1);

    window.resize(560, 480);
    item->setSize(window.size());
    client.advance(9);
    QTest::qWait(650);
    checkFocus(list, 2);
    check(close->mapToItem(item, QPointF(close->width(), close->height())).x() <= item->width(),
          "close control remains inside narrow stage");
    if (layoutPreview) check(window.grabWindow().save(QStringLiteral(APP_ROOT)
        + "/build/refactor-work/lyrics-stage-20261130/stage-narrow.png"), "save narrow layout preview");

    QSignalSpy closed(item, SIGNAL(closeRequested()));
    const auto center = close->mapToScene(QPointF(close->width()/2, close->height()/2));
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, center.toPoint());
    check(closed.count() == 1, "stage close button forwards to the existing animated window");
    item->setProperty("songIdentity", "fixture-two");
    check(view->property("lineCount").toInt() == 0, "new song immediately clears the previous lyrics");
    emit client.onlineLyricsSearching();
    check(find(item, "lyricsEmptyState")->property("text").toString().contains(QString::fromUtf8("正在拉取")),
          "loading state still follows Client");
    emit client.lyricsAvailable(lrc.fileName());
    QTest::qWait(150);
    checkFocus(list, 2);
    check(warnings.isEmpty(), "production stage has no QML binding or runtime warnings");
    std::printf("PASS: %d lyrics stage checks\n", checks);
}

#include "stage.moc"
