#include "Oran7TrackLibrary.h"
#include "Oran7PlaybackState.h"
#include "Oran7CloudMusicService.h"
#include "Oran7PlaybackViewModel.h"
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlPropertyMap>
#include <QQmlContext>
#include <QQmlProperty>
#include <QMetaProperty>
#include <QQuickWindow>
#include <QQuickItem>
#include <QWheelEvent>
#include <QFontDatabase>
#include <QPointer>
#include <QSignalSpy>
#include <QCursor>
#include <QTest>
#include <QTimer>
#include <QElapsedTimer>
#include <QTranslator>
#include <QFile>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>

class Oran7QQLikesFixture : public QObject {
    Q_OBJECT
public:
    Q_INVOKABLE bool isLiked(const QString&) const { return false; }
};
class Oran7ClientFixture : public QObject {
    Q_OBJECT
    Q_PROPERTY(Oran7TrackLibrary* tracks MEMBER library CONSTANT)
    Q_PROPERTY(Oran7PlaybackState* playback MEMBER state CONSTANT)
    Q_PROPERTY(Oran7CloudMusicService* cloudMusic MEMBER cloud CONSTANT)
    Q_PROPERTY(Oran7PlaybackViewModel* musicQueue MEMBER queue CONSTANT)
    Q_PROPERTY(QObject* qqMusicService READ qqMusicService CONSTANT)
public:
    Oran7TrackLibrary* library; Oran7PlaybackState* state; Oran7CloudMusicService* cloud; Oran7PlaybackViewModel* queue;
    Oran7QQLikesFixture qqLikes;
    QObject* qqMusicService() { return &qqLikes; }
    Q_INVOKABLE qint64 currentSongId() const { return state->currentTrack().songId; }
    Q_INVOKABLE void playNext() { queue->advance(1); }
    Q_INVOKABLE void toggleTrackIntegration(const QVariantMap&) { ++integrationRequests; }
    Q_INVOKABLE void setVolume(int value) { ++volumeRequests; state->setVolume(value); }
    int integrationRequests = 0;
    int volumeRequests = 0;
signals:
    void playProgressUpdated(int position, double seconds);
    void totalDurationUpdated(int seconds);
    void stopIconUpdated();
};
class Oran7KeyboardFixture : public QObject {
    Q_OBJECT
signals:
    void keyCombinationTriggered(const QString& combination);
};
static int count=0;
static void check(bool ok,const char* name) {if(!ok){std::fprintf(stderr,"FAIL: %s\n",name);std::exit(1);}++count;}
static QQuickItem* find(QQuickItem* item,const QString& name){if(item->objectName()==name)return item;for(auto* c:item->childItems())if(auto* r=find(c,name))return r;return nullptr;}

static QList<QQuickItem*> visiblePlaylistRows(QQuickItem* list)
{
    QList<QQuickItem*> rows;
    const auto* content = list->property("contentItem").value<QQuickItem*>();
    const qreal top = list->property("contentY").toReal();
    for (auto* loader : content->childItems()) {
        if (loader->isVisible() && loader->height() > 0 && loader->y() + loader->height() > top
                && loader->y() < top + list->height()) {
            if (auto* row = loader->property("item").value<QQuickItem*>())
                rows.append(row);
        }
    }
    return rows;
}

static bool playlistRowsSettled(QQuickItem* list)
{
    if (list->property("initialRevealPending").toBool() || list->property("entryReplayPending").toBool())
        return false;
    const auto rows = visiblePlaylistRows(list);
    return std::none_of(rows.begin(), rows.end(), [](QQuickItem* row) {
        return row->property("isAnimating").toBool();
    });
}
static bool visiblePlaylistEntryStarted(QQuickItem* list)
{
    const auto rows = visiblePlaylistRows(list);
    return !rows.isEmpty() && std::all_of(rows.begin(), rows.end(), [](const QQuickItem* row) {
        return row->parentItem()->property("revealed").toBool()
            && row->property("isAnimating").toBool() && row->opacity() < .99;
    });
}
static bool finishesRowFade(QQuickItem* row) {
    if (!row || !row->isVisible() || row->opacity() >= 0.99)
        return false;
    auto previousOpacity = row->opacity();
    bool monotonic = true;
    const auto connection = QObject::connect(row, &QQuickItem::opacityChanged, row, [&] {
        monotonic = monotonic && row->opacity() >= previousOpacity;
        previousOpacity = row->opacity();
    });
    const auto finished = QTest::qWaitFor([&] { return row->opacity() == 1; }, 800);
    QObject::disconnect(connection);
    return finished && monotonic;
}
int main(int argc,char**argv) {
    qputenv("QT_QPA_PLATFORM","offscreen");qputenv("QT_QUICK_BACKEND","software");qputenv("QT_QUICK_CONTROLS_STYLE","Fusion");
    QGuiApplication app(argc,argv);QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR", "C:/Windows") + "/Fonts/msyh.ttc");QFont::insertSubstitution(QString::fromUtf8("微软雅黑"),"Microsoft YaHei");
    Oran7TrackLibrary library; Oran7PlaybackState state;
    Oran7CloudMusicService cloud(library,{[]{return QVariantMap{{"isLoggedIn",false}};}, {},[](qint64){},[](qint64,bool){}});
    Oran7PlaybackViewModel queue(library,state,cloud);
    Oran7ClientFixture client;client.library=&library;client.state=&state;client.cloud=&cloud;client.queue=&queue;
    QQmlPropertyMap theme;
    theme.insert("isDark", true);
    QVariantMap primary;for(const auto* name:{"durationMid","durationVerySlow","durationFast","durationVeryFast","durationSlow"})primary.insert(name,100);
    theme.insert("Primary",primary);
    theme.insert("Oran7CaptionBar", QVariantMap{{"selectedColor", "#fa8c16"},
        {"hoveredColor", "#ffc069"}, {"iconColorBase-6", "#fef2e8"},
        {"iconColorBase-7", "#fef2e8"}, {"textColorBase-6", "#fef2e8"}});
    QVariantMap colors{{"listViewFontPixelSize",16}};
    for(int i=0;i<15;++i){colors.insert("textColorBase-"+QString::number(i),"#cccccc");colors.insert("colorPrimaryBase-"+QString::number(i),"#888888");}
    colors.insert("colorPrimaryBase-5", "#ff9c6e");
    colors.insert("colorPrimaryBase-7", "#f0541a");
    colors.insert("colorPrimaryBase-8", "#d4380d");
    // 与生产语义主题接口一致；此处仅提供隔离界面的测试配色。
    colors.insert("rowBackgroundColor", "#ede7db");
    colors.insert("rowTextColor", "");
    colors.insert("rowAccentColor", "#22d3ee");
    colors.insert("rowSurfaceLight", "#edf0f3");
    colors.insert("rowSurfaceHoverLight", "#e0e5ea");
    colors.insert("rowSurfaceSelectedLight", "#d7dde3");
    colors.insert("rowTextLight", "#242a31");
    colors.insert("rowSecondaryTextLight", "#58616c");
    colors.insert("rowDetailLight", "#b9c1cb");
    colors.insert("rowAccentLight", "#92751b");
    colors.insert("rowSurfaceDark", "#c7353a40");
    colors.insert("rowSurfaceHoverDark", "#e041474f");
    colors.insert("rowSurfaceSelectedDark", "#eb494f57");
    colors.insert("rowTextDark", "#f0f1f3");
    colors.insert("rowSecondaryTextDark", "#bbc1ca");
    colors.insert("rowDetailDark", "#616a75");
    colors.insert("rowAccentDark", "#ead16c");
    theme.insert("Oran7MusicPlaylistView",colors);
    theme.insert("Oran7MusicPlayControls", QVariantMap{
        {"textColorBase-5", "#dedbe1"}, {"textColorBase-6", "#f2eff2"},
        {"textColorBase-7", "#f2eff2"},
        {"iconColorBase-5", "#fef2e8"}, {"iconColorBase-6", "#dedbe1"},
        {"iconColorBase-7", "#f2eff2"}, {"iconColorBase-8", "#ffffff"},
        {"colorPrimaryBase-5", "#ff9c6e"}, {"progressVisibleBar_ColorIndex", 0},
        {"progressVisibleBar_dynamicGradientEnabled", false}});
    theme.insert("Oran7ProgressSlider", QVariantMap{
        {"trackColor", "#eeeeee"}, {"trackOpacity", 0.5}, {"moveThreshold", 2}});
    theme.insert("Oran7MainGUI",QVariantMap{{"isDarkMode",true},{"themeColor","#beb7ff"}});
    qmlRegisterSingletonInstance("Oran7UI.Impl",1,0,"Oran7Theme",&theme);
    qmlRegisterSingletonInstance("Client",1,0,"Client",&client);
    qmlRegisterUncreatableType<Oran7TrackLibrary>("Client",1,0,"Oran7TrackLibrary","fixture");
    qmlRegisterUncreatableType<Oran7TrackListModel>("Client",1,0,"Oran7TrackListModel","fixture");
    qmlRegisterUncreatableType<Oran7PlaybackState>("Client",1,0,"Oran7PlaybackState","fixture");
    qmlRegisterUncreatableType<Oran7CloudMusicService>("Client",1,0,"Oran7CloudMusicService","fixture");
    qmlRegisterUncreatableType<Oran7PlaybackViewModel>("Client",1,0,"Oran7PlaybackViewModel","fixture");
    const auto fakeAuth=QUrl::fromLocalFile(QStringLiteral(APP_ROOT)+"/tests/playlist/FakeAuth.qml");
    for(const auto* name:{"NcmSession","NcmWebLogin","NcmPlaylistApi"}) qmlRegisterSingletonType(fakeAuth,"Oran7NetEaseAuth",1,0,name);
    const auto networkMonitorId = qmlRegisterSingletonType(fakeAuth,"Oran7Network",1,0,"Oran7NetworkMonitor");
    qmlRegisterSingletonType(fakeAuth,"Oran7Async",1,0,"Oran7AsyncManager");
    const auto settingsId = qmlRegisterSingletonType(
        QUrl::fromLocalFile(QStringLiteral(APP_ROOT) + "/src/qml/Settings/GlobalSettings/Oran7MainUiSetting.qml"),
        "Oran7MainUiSetting", 1, 0, "Oran7MainUiSetting");
    QQmlApplicationEngine engine;QStringList warnings;
    QObject::connect(&engine,&QQmlEngine::warnings,[&](const QList<QQmlError>& list){for(const auto&e:list){warnings<<e.toString();std::fprintf(stderr,"%s\n",qPrintable(e.toString()));}});
    Oran7KeyboardFixture keyboard;
    engine.rootContext()->setContextProperty("globalEventFilter",&keyboard);
    QVariantList songs;for(int i=0;i<20;++i)songs.append(QVariantMap{{"songId",i+1},{"title",QString::fromUtf8("歌曲")+QString::number(i)},{"artist","artist"},{"album","album"},{"timesize","60"},{"cover","qrc:/image/Oran7.jpg"}});
    library.replaceSearchResults(songs);library.replaceLikedTracks({songs[1],songs[3]});
    QObject::connect(&queue,&Oran7PlaybackViewModel::trackRequested,[&](const QVariantMap& fields,bool){state.selectTrack(*Oran7Track::fromVariantMap(fields));state.setState(Oran7PlaybackState::Opening);});
    const auto folder=QUrl::fromLocalFile(QStringLiteral(APP_ROOT)+"/src/qml/Components/Oran7GlobalComponents").toString();
    if (app.arguments().contains("--sidebar-motion-only")) {
        auto captionTheme = theme.value("Oran7CaptionBar").toMap();
        captionTheme.insert("blurEffectEnabled", true);
        captionTheme.insert("saturation", .3);
        captionTheme.insert("brightness", .1);
        captionTheme.insert("contrast", .3);
        captionTheme.insert("isSimpleMode", false);
        theme.insert("Oran7CaptionBar", captionTheme);
        auto mainTheme = theme.value("Oran7MainGUI").toMap();
        mainTheme.insert("topBarDefaultHeight", 50);
        theme.insert("Oran7MainGUI", mainTheme);

        QFile mainFile(QStringLiteral(APP_ROOT) + "/main.qml");
        check(mainFile.open(QIODevice::ReadOnly), "read the production sidebar and toggle from main.qml");
        const auto production = QString::fromUtf8(mainFile.readAll());
        const auto sidebarStart = production.indexOf(QStringLiteral("// -- 主体左部 --"));
        const auto sidebarEnd = production.indexOf(QStringLiteral("// -- 最左上角关于开发者头像icon"), sidebarStart);
        check(sidebarStart >= 0 && sidebarEnd > sidebarStart, "find the production sidebar and toggle blocks");
        const auto sidebarCode = production.mid(sidebarStart, sidebarEnd - sidebarStart);
        const auto leftFolder = QUrl::fromLocalFile(QStringLiteral(APP_ROOT) + "/src/qml/LeftPage").toString();
        const auto basicFolder = QUrl::fromLocalFile(QStringLiteral(APP_ROOT) + "/src/qml/Basic").toString();
        const auto source = QStringLiteral(R"(
import QtQuick
import QtQuick.Controls
import Client 1.0
import Oran7UI.Impl
import "%1"
import "%2"
import "%3"
Window {
    id: mainWindow
    width: 990; height: 564; visible: true
    property var preferences: ({developerMode: false})
    readonly property bool toggleImagesReady: openedCaptionIcon.status === Image.Ready
        && closedCaptionIcon.status === Image.Ready
    QtObject { id: bottomPage; property bool coverOccludesMain: false }
    Rectangle { id: mainWindowBackground; anchors.fill: parent; color: "#523951" }
    Item {
        id: rightRectangle
        objectName: "sidebarFixtureContent"
        anchors.fill: parent
        anchors.leftMargin: leftRectangle.extent
        property string currentStackName: "IntegratedMusicStack"
        function navigateTo(name) { currentStackName = name }
        function preloadStack(name) {}
        Oran7MusicPlaylistView { anchors.fill: parent; animatePageEntry: false; listModel: Client.tracks.search }
    }
    %4
})").arg(folder, leftFolder, basicFolder, sidebarCode);
        engine.loadData(source.toUtf8(), QUrl("qrc:/MainSidebarFixture.qml"));
        check(!engine.rootObjects().isEmpty(), "main sidebar and its preloaded toggle compile in QML");
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
        auto* sidebar = find(window->contentItem(), "mainSidebarViewport");
        check(sidebar, "main sidebar viewport is mounted");
        auto* surface = find(sidebar, "mainSidebarSurface");
        auto* toggle = find(window->contentItem(), "mainSidebarToggle");
        auto* rightPage = find(window->contentItem(), "sidebarFixtureContent");
        auto* rowTexture = find(rightPage, "playlistNormalRowTexture");
        check(surface && toggle && rowTexture && QTest::qWaitFor([&] {
            return window->property("toggleImagesReady").toBool() && find(surface, "blurCardSource");
        }, 1500), "both images and the original blur surface are ready before clicking");
        const auto clickToggle = [&] {
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                toggle->mapToScene(QPointF(toggle->width() / 2, toggle->height() / 2)).toPoint());
        };
        for (const bool compact : {false, true}) {
            sidebar->setProperty("simpleMode", compact);
            const qreal panelWidth = compact ? 70 : 204;
            check(QTest::qWaitFor([&] { return sidebar->width() == panelWidth && rightPage->x() == panelWidth + 14; }),
                  "sidebar and content align at the expanded endpoint");
            auto* blurSource = find(surface, "blurCardSource");
            const auto captureSize = blurSource->size();
            const auto captureRect = blurSource->property("sourceRect");
            const auto rowTextureSize = rowTexture->property("textureSize");
            check(rowTextureSize.toSize().width() >= rightPage->width(), "playlist allocation covers the moving row width");
            const QSignalSpy surfaceResizes(surface, &QQuickItem::widthChanged);
            const QSignalSpy captureResizes(blurSource, &QQuickItem::widthChanged);
            const QSignalSpy playlistResizes(rowTexture, rowTexture->metaObject()->property(
                rowTexture->metaObject()->indexOfProperty("textureSize")).notifySignal());
            const QSignalSpy revealSteps(sidebar, &QQuickItem::widthChanged);
            const QSignalSpy rightLayoutSteps(rightPage, &QQuickItem::widthChanged);
            clickToggle();
            check(QTest::qWaitFor([&] { return sidebar->width() > 0 && sidebar->width() < panelWidth; }, 200)
                      && sidebar->clip() && sidebar->property("animating").toBool(),
                  "collapse clips the fixed surface while the toggle remains clickable");
            clickToggle();
            check(QTest::qWaitFor([&] { return sidebar->width() == panelWidth && rightPage->x() == panelWidth + 14; }),
                  "clicking during collapse reverses from the current position");
            clickToggle();
            check(QTest::qWaitFor([&] { return !sidebar->isVisible() && rightPage->x() == 0 && toggle->x() == 0; }),
                  "the closed endpoint returns the full width to the main content");
            clickToggle();
            check(QTest::qWaitFor([&] { return sidebar->width() == panelWidth && rightPage->x() == panelWidth + 14; }),
                  "reopening finishes at the same expanded layout");
            check(revealSteps.count() > 3 && rightLayoutSteps.count() > 3 && surfaceResizes.isEmpty()
                      && captureResizes.isEmpty() && blurSource->size() == captureSize
                      && blurSource->property("sourceRect") == captureRect
                      && playlistResizes.isEmpty() && rowTexture->property("textureSize") == rowTextureSize,
                  "animation advances the layout without resizing either the sidebar capture or playlist allocation");
            std::printf("Sidebar %.0f px: %lld reveal updates, %lld surface resizes, %lld blur capture resizes\n",
                        panelWidth, static_cast<long long>(revealSteps.count()),
                        static_cast<long long>(surfaceResizes.count()), static_cast<long long>(captureResizes.count()));
        }
        check(warnings.isEmpty(), "sidebar motion introduces no QML warnings");
        std::printf("PASS: %d production sidebar checks\n", count);
        return 0;
    }
    if (app.arguments().contains("--recommendation-dismiss-only")
            || app.arguments().contains("--recommendation-scroll-only")) {
        colors.insert("rowBlurEnabled", true);
        theme.insert("Oran7MusicPlaylistView", colors);
        const bool checkScrolling = app.arguments().contains("--recommendation-scroll-only");
        QVariantList recommendationSongs = songs;
        if (checkScrolling) {
            for (int i = 20; i < 30; ++i) {
                auto track = songs[0].toMap();
                track.insert("songId", i + 1);
                track.insert("title", QString::number(i + 1));
                recommendationSongs.append(track);
            }
            library.replaceRecommendations(recommendationSongs);
            state.selectTrack(*Oran7Track::fromVariantMap(recommendationSongs[24].toMap()));
        } else library.replaceRecommendations({songs[0], songs[1]});
        const auto drawerSource = QString(R"(
import QtQuick
import QtQuick.Controls
import Client 1.0
import "%1"
Window {
    width: 800; height: 600; visible: true
    property int outsideClicks: 0
    Rectangle { id: fixtureBackdrop; anchors.fill: parent; color: "#596b83" }
    Button { objectName: "outsideButton"; x: 20; y: 20; width: 110; height: 40; text: "Outside"; onClicked: outsideClicks++ }
    Oran7RecommendationDrawer { id: drawer; x: 350; y: 10; width: 440; height: 500; available: true; blurSource: fixtureBackdrop }
    Button { objectName: "drawerToggle"; x: 650; y: 540; width: 110; height: 40; text: "Toggle"; onClicked: drawer.toggle() }
    Oran7RecommendationButton { objectName: "modeButton"; x: 160; y: 540; width: 40; height: 40; queue: Client.musicQueue }
})").arg(folder);
        engine.loadData(drawerSource.toUtf8(), QUrl("qrc:/RecommendationDismissFixture.qml"));
        check(!engine.rootObjects().isEmpty(), "recommendation list fixture loads");
        QTest::qWait(80);
        auto* fixtureWindow = qobject_cast<QQuickWindow*>(engine.rootObjects().last());
        auto* drawer = find(fixtureWindow->contentItem(), "recommendationDrawer");
        auto* toggle = find(fixtureWindow->contentItem(), "drawerToggle");
        auto clickItem = [&](QQuickItem* item) {
            QTest::mouseClick(fixtureWindow, Qt::LeftButton, Qt::NoModifier,
                item->mapToScene(QPointF(item->width()/2, item->height()/2)).toPoint());
        };
        clickItem(toggle);
        check(QTest::qWaitFor([&] { return drawer->property("revealProgress").toDouble() == 1; }),
              "the opener button opens the list without immediate outside dismissal");
        auto* surface = find(drawer, "recommendationDrawerSurface");
        auto* navigation = find(drawer, "recommendationDrawerNavigation");
        auto* drawerPages = find(drawer, "recommendationDrawerPages");
        auto* playbackQueue = find(drawer, "recommendationDrawerPlaybackQueue");
        auto* history = find(drawer, "recommendationDrawerHistory");
        auto* recommendationTab = find(drawer, "recommendationDrawerTab1");
        auto* historyTab = find(drawer, "recommendationDrawerTab2");
        auto* drawerPlaylist = find(drawer, "recommendationDrawerPlaylist");
        check(navigation && drawerPages && playbackQueue && history && recommendationTab && historyTab && drawerPlaylist
                  && navigation->property("currentIndex").toInt() == 0 && playbackQueue->isVisible(),
              "the queue drawer opens on its playback tab");
        if (!checkScrolling) {
            check(queue.activate(library.search(), 0)
                      && playbackQueue->property("listModel").value<QObject*>() == library.search(),
                  "the playback page shows the active queue model");
            check(QTest::qWaitFor([&] { return find(playbackQueue, "playlistRow"); }, 3000),
                  "the playback page renders rows from the active queue");
            check(queue.activate(library.liked(), 0)
                      && playbackQueue->property("listModel").value<QObject*>() == library.liked(),
                  "the playback page follows a change of active queue");
            clickItem(historyTab);
            check(navigation->property("currentIndex").toInt() == 2 && history->isVisible()
                      && find(history, "drawerQueueEmptyState")->isVisible() && !drawerPlaylist->isVisible(),
                  "the history page shows its empty state");
            library.replaceRecommendations({songs[0], songs[1]});
            emit queue.recommendationActivated();
            check(navigation->property("currentIndex").toInt() == 1 && drawerPlaylist->isVisible(),
                  "the recommendation command selects its tab even when the drawer is already open");
        } else {
            clickItem(recommendationTab);
            check(navigation->property("currentIndex").toInt() == 1 && drawerPlaylist->isVisible(),
                  "the recommendation tab switches to its own list");
        }
        QQuickItem* drawerRow = nullptr;
        check(QTest::qWaitFor([&] {
            drawerRow = find(drawerPlaylist, "playlistRow");
            return drawerRow && drawerRow->isEnabled();
        }, 3000), "the recommendation row finishes loading and becomes interactive");
        auto* simpleBackground = find(drawerRow, "playlistSimpleBackground");
        auto* decorativeHeader = find(drawerPlaylist, "playlistTableHeaderBackdrop");
        check(simpleBackground && simpleBackground->property("radius").toDouble() > 0
                  && !find(drawerPlaylist, "playlistRowBlur")
                  && decorativeHeader && !decorativeHeader->isVisible()
                  && find(surface, "blurCardSource"),
              "simplified original playlist rows retain the window backdrop blur without row blur or header decorations");
        auto* simpleAccent = find(drawerRow, "playlistSimpleAccent");
        check(simpleAccent && simpleAccent->property("color").value<QColor>() == QColor("#22d3ee"),
              "simplified rows retain the original playlist theme accent");
        colors.insert("rowAccentColor", "#f0a56d");
        theme.insert("Oran7MusicPlaylistView", colors);
        check(QTest::qWaitFor([&] {
            return simpleAccent->property("color").value<QColor>() == QColor("#f0a56d");
        }), "simplified recommendation rows respond to live playlist accent changes");
        if (checkScrolling) {
            fixtureWindow->grabWindow().save(QStringLiteral(ORAN7_TEST_ARTIFACT_DIR)+"/recommendation-minimal.png");
            auto* viewport = find(drawerPlaylist, "playlistListView");
            check(viewport && viewport->property("contentY").toDouble() > 1000
                      && drawerPlaylist->property("curSelectingIndex").toInt() == 24,
                  "opening positions the viewport near the playing song with history above it");
            const double beforeHistoryScroll = viewport->property("contentY").toDouble();
            const QPointF wheelPosition = viewport->mapToScene(QPointF(80, 120));
            QWheelEvent wheel(wheelPosition, fixtureWindow->mapToGlobal(wheelPosition.toPoint()),
                QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(fixtureWindow, &wheel);
            QTest::qWait(150);
            check(!drawerPlaylist->property("followingPlayback").toBool()
                      && viewport->property("contentY").toDouble() < beforeHistoryScroll,
                  "a real wheel scroll browses history and suspends automatic playback following");
            viewport->setProperty("contentY", 180.0);
            QTest::qWait(80);
            const double historyY = viewport->property("contentY").toDouble();
            clickItem(historyTab);
            clickItem(recommendationTab);
            check(drawerPlaylist->isVisible() && !drawerPlaylist->property("followingPlayback").toBool()
                      && std::abs(viewport->property("contentY").toDouble() - historyY) < 1,
                  "switching tabs preserves the recommendation scroll position and manual browsing state");
            state.selectTrack(*Oran7Track::fromVariantMap(recommendationSongs[25].toMap()));
            QTest::qWait(80);
            check(std::abs(viewport->property("contentY").toDouble() - historyY) < 1,
                  "changing songs does not pull a reader away from history");
            recommendationSongs.removeFirst();
            auto next = songs[0].toMap(); next.insert("songId", 31);
            recommendationSongs.append(next);
            library.replaceRecommendations(recommendationSongs);
            check(QTest::qWaitFor([&] {
                return viewport->property("model").value<QObject*>() == library.recommendations()
                    && std::abs(viewport->property("contentY").toDouble() - (historyY - 60)) < 1;
            }, 2000), "rolling history eviction preserves the same visible song and pixel offset");
            clickItem(toggle);
            check(drawer->property("transitioning").toBool() && drawer->isVisible(),
                  "closing keeps the drawer visible while slide and fade are running");
            check(QTest::qWaitFor([&] { return !drawer->isVisible(); }, 1000)
                      && drawerPages->opacity() == 0,
                  "closing completes the list fade before hiding the drawer");
            clickItem(toggle);
            check(QTest::qWaitFor([&] { return !drawer->property("transitioning").toBool(); }, 1000)
                      && drawerPages->opacity() == 1
                      && viewport->property("contentY").toDouble() > 1000
                      && drawerPlaylist->property("followingPlayback").toBool(),
                  "reopening fades in the list and returns to the current song");
            state.selectTrack(*Oran7Track::fromVariantMap(recommendationSongs[5].toMap()));
            check(QTest::qWaitFor([&] { return viewport->property("contentY").toDouble() < 600; }),
                  "automatic following works until the next manual scroll");
            drawer->setProperty("opened", false);
            QTest::qWait(60);
            drawer->setProperty("opened", true);
            check(QTest::qWaitFor([&] { return !drawer->property("transitioning").toBool(); }, 1000)
                      && drawer->isVisible() && drawerPages->opacity() == 1,
                  "a quick reversal finishes open without a stale closing callback");
            check(warnings.isEmpty(), "recommendation scrolling and transitions introduce no QML warnings");
            std::printf("PASS: %d recommendation scrolling checks\n", count);
            return 0;
        }
        QSignalSpy playRequests(drawerPlaylist, SIGNAL(itemClicked(int)));
        QSignalSpy likeRequests(drawerPlaylist, SIGNAL(itemLoved(int)));
        QSignalSpy integrateRequests(drawerPlaylist, SIGNAL(itemIntegrated(int)));
        QSignalSpy doubleClicks(drawerPlaylist, SIGNAL(itemDoubleClicked(int)));
        clickItem(find(drawerRow, "playlistPlayButtonArea"));
        check(playRequests.count() == 1, "the recommendation play button receives a real pointer click");
        clickItem(find(drawerRow, "playlistIntegrateButtonArea"));
        check(integrateRequests.count() == 1 && client.integrationRequests == 1,
              "the recommendation integrate button dispatches its command");
        clickItem(find(drawerRow, "playlistLikeButtonArea"));
        check(likeRequests.count() == 1, "the recommendation like button dispatches its command");
        QTest::mouseDClick(fixtureWindow, Qt::LeftButton, Qt::NoModifier,
            drawerRow->mapToScene(QPointF(150, drawerRow->height()/2)).toPoint());
        check(doubleClicks.count() == 1 && drawer->property("opened").toBool(),
              "double clicking a recommendation dispatches playback and keeps the list open");
        QTest::mouseClick(fixtureWindow, Qt::LeftButton, Qt::NoModifier,
            surface->mapToScene(QPointF(surface->width()/2, 20)).toPoint());
        QTest::qWait(30);
        check(drawer->property("opened").toBool(), "clicking inside the list keeps it open");
        clickItem(find(fixtureWindow->contentItem(), "outsideButton"));
        check(QTest::qWaitFor([&] { return !drawer->property("opened").toBool(); }) &&
                  fixtureWindow->property("outsideClicks").toInt() == 1,
              "outside clicks close the list and still activate the external control");
        QTest::qWait(300);
        clickItem(toggle);
        QTest::qWait(300);
        clickItem(toggle);
        QTest::qWait(40);
        check(!drawer->property("opened").toBool(), "the opener can also close without reopening the list");
        auto* modeButton = find(fixtureWindow->contentItem(), "modeButton");
        clickItem(modeButton);
        check(QTest::qWaitFor([&] { return modeButton->property("popupOpen").toBool(); }),
              "the mode menu still opens with the shared surface");
        auto* popup = modeButton->findChild<QObject*>("recommendationPopup");
        auto* background = popup ? popup->property("background").value<QQuickItem*>() : nullptr;
        check(background && background->property("radius").toInt() == 18,
              "the mode popup uses the same rounded recommendation surface");
        check(warnings.isEmpty(), "recommendation styling and dismissal introduce no QML warnings");
        std::printf("PASS: %d recommendation list checks\n", count);
        return 0;
    }
    if (app.arguments().contains("--volume-hover-only")) {
        engine.loadData(QString(R"qml(
import QtQuick
import "%1"
Window {
    width: 700; height: 480; visible: true
    Rectangle { anchors.fill: parent; color: "#304050" }
    Oran7PlayerVolumeComponent {
        objectName: "volumeHoverFixture"
        x: 330; y: 370; width: 32; height: 32; iconSize: 22
        volumeSliderBkgrdColor: "#22d3ee"
    }
})qml").arg(folder).toUtf8(), QUrl("qrc:/VolumeHoverFixture.qml"));
        check(!engine.rootObjects().isEmpty(), "volume hover fixture loads actual production component");
        auto* host = qobject_cast<QQuickWindow*>(engine.rootObjects().last());
        auto* volume = find(host->contentItem(), "volumeHoverFixture");
        QTest::qWait(80);
        const auto iconCenter = volume->mapToScene(QPointF(16, 16)).toPoint();
        QTest::mouseMove(host, iconCenter - QPoint(0, 160));
        QTest::mouseMove(host, iconCenter);
        auto* popup = volume->findChild<QObject*>("volumeSliderPopup");
        check(popup && QTest::qWaitFor([&] { return popup->property("visible").toBool(); }, 300),
              "entering the icon from above opens the volume popup");
        auto* surface = popup->property("background").value<QQuickItem*>();
        check(surface, "volume popup uses its actual shared frosted surface");
        const auto popupCenter = surface->mapToScene(QPointF(surface->width()/2, surface->height()/2)).toPoint();
        // 快速在图标和弹窗之间穿梭，覆盖旧图标退出定时器晚于重新进入才触发的情况。
        QTest::qWait(20);
        QTest::mouseMove(host, popupCenter);
        QTest::qWait(20);
        QTest::mouseMove(host, iconCenter);
        QTest::qWait(300);
        check(popup->property("visible").toBool(),
              "returning to the icon cannot be closed by stale popup or icon exit timers");
        for (int i = 0; i < 4; ++i) {
            QTest::mouseMove(host, popupCenter);
            QTest::qWait(10);
            QTest::mouseMove(host, iconCenter);
            QTest::qWait(10);
        }
        QTest::qWait(250);
        check(popup->property("visible").toBool(), "rapid hover crossings leave the popup open over the icon");
        QTest::mouseMove(host, popupCenter);
        QTest::qWait(180);
        check(popup->property("visible").toBool(), "hovering the popup itself keeps it open");
        QTest::mousePress(host, Qt::LeftButton, Qt::NoModifier, popupCenter);
        QTest::mouseMove(host, iconCenter + QPoint(80, 0));
        QTest::qWait(200);
        check(popup->property("visible").toBool(), "dragging volume outside the popup does not close it");
        QTest::mouseRelease(host, Qt::LeftButton, Qt::NoModifier, iconCenter + QPoint(80, 0));
        check(QTest::qWaitFor([&] { return !popup->property("visible").toBool(); }, 600),
              "releasing outside both regions closes the popup normally");
        QTest::mouseMove(host, iconCenter);
        check(QTest::qWaitFor([&] { return popup->property("visible").toBool(); }, 300),
              "volume can reopen after normal dismissal");
        volume->setVisible(false);
        check(QTest::qWaitFor([&] { return !popup->property("visible").toBool(); }, 300),
              "hiding the volume component dismisses its popup");
        check(warnings.isEmpty(), "hover transitions introduce no QML warnings");
        std::printf("PASS: %d volume hover checks\n", count);
        return 0;
    }
    if (app.arguments().contains("--controls-layout-only")) {
        const auto layoutSource = QString(R"(
import QtQuick
import "%1"
Window {
    width: 880; height: 80; visible: true
    Oran7MusicPlayControls {
        objectName: "layoutControls"; anchors.fill: parent
        expandedWidth: 880; showPinButton: true; showRecommendationQueue: true
    }
})").arg(folder);
        engine.loadData(layoutSource.toUtf8(), QUrl("qrc:/ControlsLayoutFixture.qml"));
        check(!engine.rootObjects().isEmpty(), "play controls layout fixture loads");
        QTest::qWait(100);
        auto* fixtureWindow = qobject_cast<QQuickWindow*>(engine.rootObjects().last());
        auto* controls = find(fixtureWindow->contentItem(), "layoutControls");
        auto* transport = find(controls, "musicTransportGroup");
        auto* progress = find(controls, "musicPlaybackProgress");
        check(transport && progress && progress->parentItem() == transport,
              "transport and progress share one visual container");
        check(qAbs(transport->x() + transport->width() / 2 - controls->width() / 2) < 0.5,
              "the complete transport group is centered in the bottom bar");
        check(progress->x() == 0 && qAbs(progress->width() - transport->width()) < 0.5,
              "expanded progress spans the centered transport group");
        fixtureWindow->setWidth(272);
        QTest::qWait(60);
        check(qAbs(progress->mapToItem(controls, 0, 0).x() - 88) < 0.5,
              "compact progress retains alignment with the song label");
        check(warnings.isEmpty(), "grouping controls introduces no QML or anchor warnings");
        std::printf("PASS: %d playback controls layout checks\n", count);
        return 0;
    }
    auto source=QString(R"(
import QtQuick
import QtQuick.Controls
import Client 1.0
import "%1"
Window {
    width:1000;height:680;visible:true;color:"#303038"
    property real sidebarWidth: 0
    property bool interactiveResizing: false
    Rectangle { id: backdrop; objectName:"playlistFixtureBackdrop"; anchors.fill:parent; color:"#303038" }
    Item {
        x: sidebarWidth; width: parent.width - x; height: parent.height
        Oran7MusicPlaylistView {
            id: list;objectName:"playlist";anchors.fill:parent
            blurSource: backdrop
            titleModel:["搜索","收藏"]
            pageListModels:[Client.tracks.search,Client.tracks.liked]
            showLoveButton:true;showIntegrateButton:true
            onItemClicked: function(index) {Client.musicQueue.activate(listModel,index);syncIndicesToCurrentMedia();}
            onItemDoubleClicked: function(index) {Client.musicQueue.activate(listModel,index);syncIndicesToCurrentMedia();}
            onItemIntegrated: function(index) {
                if (listModel !== Client.tracks.integrated) return;
                const track = listModel.get(index);
                Client.tracks.removeIntegratedTrack(track.songId, track.url, track.filepath);
            }
        }
    }
})").arg(folder);
    engine.loadData(source.toUtf8(),QUrl("qrc:/P17PlaylistFixture.qml"));
    check(!engine.rootObjects().isEmpty(),"production playlist loads");QTest::qWait(120);
    auto* window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    auto* root=find(window->contentItem(),"playlist");auto* list=find(root,"playlistListView");
    check(list && list->property("count").toInt()==20,"real model delegates instantiate");
    if (app.arguments().contains("--switch-animation-only")) {
        const QSignalSpy viewportOpacity(list, &QQuickItem::opacityChanged);
        const auto hasRowFade = [&] {
            const auto rows = visiblePlaylistRows(list);
            return !rows.isEmpty() && std::all_of(rows.begin(), rows.end(), [](QQuickItem* row) {
                return row->property("isAnimating").toBool();
            });
        };
        check(QTest::qWaitFor([&] { return playlistRowsSettled(list); }, 5000),
              "initial presentation settles before switch animation checks");
        bool sawFirstTabFrame = false;
        bool firstTabFrameFading = false;
        const auto tabFrame = QObject::connect(window, &QQuickWindow::beforeSynchronizing, list, [&] {
            if (sawFirstTabFrame || root->property("currentPageIndex").toInt() != 1
                    || list->property("initialRevealPending").toBool() || !list->isVisible()) return;
            sawFirstTabFrame = true;
            firstTabFrameFading = visiblePlaylistEntryStarted(list);
        });
        QMetaObject::invokeMethod(root, "switchToPage", Q_ARG(QVariant, 1));
        check(QTest::qWaitFor(hasRowFade, 2000), "playlist tab switch fades the visible delegates in");
        check(QTest::qWaitFor([&] { return sawFirstTabFrame; }, 1000) && firstTabFrameFading,
              "the new tab's first ready frame starts all visible fades without an opaque flash");
        QObject::disconnect(tabFrame);
        check(QTest::qWaitFor([&] { return playlistRowsSettled(list); }, 1000), "liked rows settle");
        QMetaObject::invokeMethod(root, "switchToPage", Q_ARG(QVariant, 0));
        check(QTest::qWaitFor(hasRowFade, 2000), "switching back replays the visible delegate fades");
        check(QTest::qWaitFor([&] { return playlistRowsSettled(list); }, 1000), "search rows settle");
        list->setProperty("contentY", 100);
        QTest::qWait(160);
        const auto contentY = list->property("contentY");
        const auto visibleRows = visiblePlaylistRows(list);
        check(!visibleRows.isEmpty(), "cached page has a visible delegate at its saved scroll position");
        QPointer<QQuickItem> retainedRow = visibleRows.front();
        const QSignalSpy roleChanges(library.search(), &QAbstractItemModel::dataChanged);
        QSignalSpy fadeChanges(retainedRow.data(), retainedRow->metaObject()->property(
            retainedRow->metaObject()->indexOfProperty("isAnimating")).notifySignal());
        QMetaObject::invokeMethod(root, "animateItemsFromIndex", Q_ARG(QVariant, 0));
        check(retainedRow->opacity() == 1 && !list->property("initialRevealPending").toBool()
                  && list->property("entryReplayPending").toBool(),
              "cached entry retains the rendered frame until the animation frame boundary");
        QMetaObject::invokeMethod(root, "animateItemsFromIndex", Q_ARG(QVariant, 0));
        check(QTest::qWaitFor(hasRowFade, 1000), "cached page activation replays the delegate fades");
        QTest::qWait(60);
        QMetaObject::invokeMethod(root, "animateItemsFromIndex", Q_ARG(QVariant, 0));
        check(QTest::qWaitFor([&] { return playlistRowsSettled(list); }, 1000)
                  && fadeChanges.count() == 2,
              "duplicate activation requests share one fade without restarting it");
        check(retainedRow && list->property("contentY") == contentY && roleChanges.isEmpty(),
              "page entry keeps delegates, scroll position and model roles unchanged");
        root->setVisible(false);
        QMetaObject::invokeMethod(root, "animateItemsFromIndex", Q_ARG(QVariant, 0));
        QTest::qWait(60);
        check(fadeChanges.count() == 2 && retainedRow->opacity() == 1,
              "late requests cannot animate a hidden page");
        check(viewportOpacity.isEmpty() && list->opacity() == 1,
              "delegate entry never changes the opacity of the ListView");
        std::printf("PASS: playlist switch and cached entry animation checks\n");
        return 0;
    }
    const auto checkSearchModelSwitch = [&] {
        // 模拟从收藏页发起搜索，在同一轮事件中切页并重置搜索模型。
        for (int round = 0; round < 3; ++round) {
            QPointer<QQuickItem> previousRow = find(list, "playlistRow");
            QElapsedTimer switchTimer;
            switchTimer.start();
            QMetaObject::invokeMethod(root, "switchToPage", Q_ARG(QVariant, 1));
            QMetaObject::invokeMethod(root, "switchToPage", Q_ARG(QVariant, 0));
            library.clearSearchResults();
            std::printf("Playlist switch and clear synchronous work: %lld ms\n",
                        static_cast<long long>(switchTimer.elapsed()));
            check(!list->isVisible(), "model handoff immediately hides the old rendered viewport");
            QTest::qWait(20);
            check(previousRow.isNull(), "model handoff destroys old delegates instead of reusing their render state");
            check(root->property("listModel").value<QObject*>() == library.search() &&
                      list->property("count").toInt() == 0,
                  "search submission switches to its empty model without retaining liked rows");
            QVariantList results;
            for (int i = 0; i < 5; ++i)
                results.append(QVariantMap{{"songId", 1000 + round * 10 + i},
                    {"title", QString("search-%1-%2").arg(round).arg(i)}, {"artist", "fixture"}});
            library.replaceSearchResults(results);
            check(!list->isVisible(), "resetting the same search model also unloads old rendering");
            QTest::qWait(40);
            check(list->property("count").toInt() == results.size(), "only new search results are listed");
            for (int i = 0; i < results.size(); ++i) {
                QQuickItem* displayed = nullptr;
                check(QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, displayed), Q_ARG(int, i)),
                      "query rendered search delegate");
                if (!displayed || displayed->property("itemTitle").toString() != results[i].toMap().value("title").toString())
                    std::fprintf(stderr, "search row %d round %d: actual=%s\n", i, round,
                        displayed ? qPrintable(displayed->property("itemTitle").toString()) : "null");
                check(displayed && displayed->property("itemTitle").toString() == results[i].toMap().value("title").toString(),
                      "each rendered search row matches the active model after repeated tab changes");
                check(displayed->property("asynchronous").toBool() &&
                          QTest::qWaitFor([&] { return displayed->property("status").toInt() == 1; }, 2000),
                      "the whole row is incubated asynchronously before decoration checks");
                auto* decorationLoader = find(displayed, "playlistDecorationLoader");
                check(decorationLoader && decorationLoader->property("asynchronous").toBool(),
                      "complex row decoration uses asynchronous QML incubation");
                check(QTest::qWaitFor([&] { return decorationLoader->property("status").toInt() == 1; }, 1000),
                      "asynchronous decoration finishes for the current model");
            }
        }
        library.replaceSearchResults(songs);
    };
    if (app.arguments().contains("--integrated-model-only")) {
        const auto integratedTrack = [](int id) {
            const bool local = id % 3 == 0;
            return QVariantMap{{"songId", local ? 0 : id},
                {"path", local ? QString("C:/fixture/local-%1.flac").arg(id) : QString()},
                {"title", QString("integrated-title-%1").arg(id)},
                {"artist", QString("artist-%1").arg(id)}, {"album", QString("album-%1").arg(id)},
                {"timesize", QString::number(60 + id % 200)}, {"isVip", id % 3 == 1},
                {"cover", id % 2 ? "qrc:/image/Oran7.jpg" : "qrc:/image/Oran7.png"}};
        };
        QVariantList integrated, local;
        for (int i = 0; i < 240; ++i) integrated.append(integratedTrack(30000 + i));
        for (int i = 0; i < 40; ++i) {
            auto fields = integratedTrack(60000 + i);
            fields.insert("title", QString("local-tab-%1").arg(i));
            local.append(fields);
        }
        library.restoreIntegratedTracks(integrated);
        library.replaceLocalTracks(local);
        root->setProperty("pageListModels", QVariantList{
            QVariant::fromValue(library.integrated()), QVariant::fromValue(library.local())});
        const auto verifyVisibleRows = [&](Oran7TrackListModel* model) {
            check(QTest::qWaitFor([&] {
                return list->property("model").value<QObject*>() == model
                    && list->property("count").toInt() == model->count()
                    && !list->property("initialRevealPending").toBool();
            }, 4000), "integrated page publishes the active model and completes its asynchronous viewport");
            const double top = list->property("contentY").toDouble();
            int visible = 0;
            for (int i = 0; i < model->count(); ++i) {
                QQuickItem* row = nullptr;
                QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, row), Q_ARG(int, i));
                if (!row || row->y() + row->height() <= top || row->y() >= top + list->height()) continue;
                ++visible;
                check(QTest::qWaitFor([&] { return row->property("revealReady").toBool(); }, 2000),
                      "visible integrated row finishes asynchronous loading");
                auto* rendered = find(row, "playlistRow");
                auto* title = find(row, "playlistSongTitle");
                auto* cover = find(row, "playlistCover");
                const auto expected = model->get(i);
                check(rendered && title && cover
                          && title->property("text") == expected.value("music_name")
                          && rendered->property("itemArtist") == expected.value("music_artist")
                          && rendered->property("itemAlbum") == expected.value("music_album")
                          && rendered->property("itemFilepath") == expected.value("filepath")
                          && rendered->property("itemSongId").toLongLong() == expected.value("songId").toLongLong()
                          && cover->property("source").toUrl() == QUrl(expected.value("icon").toString()),
                      "rendered integrated title, artist, album, cover and identity match the exact current row");
            }
            check(visible > 0, "integrated viewport contains rows to verify");
        };
        // 精确回归：取消最后一首整合 → 离开页面 → 加入另一首 → 返回并播放。
        for (int round = 0; round < 8; ++round) {
            auto oldTrack = integratedTrack(70001 + round * 6);
            oldTrack.insert("title", QString::fromUtf8("朋友的酒-%1").arg(round));
            library.restoreIntegratedTracks({oldTrack});
            verifyVisibleRows(library.integrated());
            QQuickItem* loader = nullptr;
            QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, loader), Q_ARG(int, 0));
            QPointer<QQuickItem> oldRow = find(loader, "playlistRow");
            auto* removeButton = find(oldRow, "playlistIntegrateButtonArea");
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                removeButton->mapToScene(QPointF(removeButton->width()/2, removeButton->height()/2)).toPoint());
            check(library.integrated()->count() == 0,
                  "the actual row button removes the last integrated track");
            check(QTest::qWaitFor([&] {
                return root->property("renderedModel").isNull() && oldRow.isNull();
            }, 1000), "an empty integrated model releases its rendered delegate pool");
            root->setVisible(false);
            auto newTrack = integratedTrack(70002 + round * 6);
            newTrack.insert("title", QString("new-integration-%1").arg(round));
            library.addIntegratedTrack(newTrack);
            QTest::qWait(20);
            root->setVisible(true);
            verifyVisibleRows(library.integrated());
            QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, loader), Q_ARG(int, 0));
            auto* newRow = find(loader, "playlistRow");
            check(newRow->property("itemTitle") == newTrack.value("title"),
                  "returning from the terminal renders the newly integrated title instead of the removed song");
            auto* playButton = find(newRow, "playlistPlayButtonArea");
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                playButton->mapToScene(QPointF(playButton->width()/2, playButton->height()/2)).toPoint());
            check(state.currentTrack().title == newTrack.value("title").toString(),
                  "the visible new integration and the played song have the same identity");
        }
        library.restoreIntegratedTracks(integrated);
        verifyVisibleRows(library.integrated());
        for (int round = 0; round < 12; ++round) {
            library.addIntegratedTrack(integratedTrack(40000 + round));
            const auto removed = library.integrated()->get(3);
            library.removeIntegratedTrack(removed.value("songId").toLongLong(),
                removed.value("url").toString(), removed.value("filepath").toString());
            library.integrated()->moveTrack(0, 7);
            list->setProperty("contentY", round % 2 ? 2400.0 : 0.0);
            QTest::qWait(30);
            verifyVisibleRows(library.integrated());
            QMetaObject::invokeMethod(root, "switchToPage", Q_ARG(QVariant, 1));
            library.addIntegratedTrack(integratedTrack(50000 + round));
            verifyVisibleRows(library.local());
            QMetaObject::invokeMethod(root, "switchToPage", Q_ARG(QVariant, 0));
            verifyVisibleRows(library.integrated());
        }
        auto edited = library.integrated()->serializedTracks();
        for (int i = 0; i < edited.size(); ++i) {
            auto fields = edited[i].toMap(); fields.insert("music_name", QString("updated-%1").arg(i));
            edited[i] = fields;
        }
        library.restoreIntegratedTracks(edited);
        QTest::qWait(40);
        verifyVisibleRows(library.integrated());
        QMetaObject::invokeMethod(list, "positionViewAtBeginning");
        QTest::qWait(80);
        verifyVisibleRows(library.integrated());
        auto* firstRow = find(list, "playlistRow");
        auto* play = find(firstRow, "playlistPlayButtonArea");
        const auto displayedTitle = firstRow->property("itemTitle").toString();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
            play->mapToScene(QPointF(play->width()/2, play->height()/2)).toPoint());
        check(state.currentTrack().title == displayedTitle,
              "clicking a rendered integrated row plays the song actually shown to the user");
        check(warnings.isEmpty(), "integrated mutations and tab switches introduce no binding or incubation warnings");
        std::printf("PASS: %d integrated rendering checks\n", count);
        return 0;
    }
    if (app.arguments().contains("--model-switch-only")) {
        QVariantList largeLiked;
        for (int i = 0; i < 1000; ++i)
            largeLiked.append(QVariantMap{{"songId", 10000 + i}, {"title", QString("liked-%1").arg(i)},
                {"artist", "fixture"}, {"album", "fixture"}});
        library.replaceLikedTracks(largeLiked);
        QTest::qWait(100);
        checkSearchModelSwitch();
        library.replaceSearchResults(largeLiked);
        check(QTest::qWaitFor([&] { return !list->property("initialRevealPending").toBool(); }, 5000),
              "large playlist finishes its initial viewport reveal");
        for (int offset : {1000, 2000, 3000}) {
            list->setProperty("contentY", offset);
            QTest::qWait(60);
            int visibleIndex = -1;
            QMetaObject::invokeMethod(list, "indexAt", Q_RETURN_ARG(int, visibleIndex),
                Q_ARG(qreal, 10.0), Q_ARG(qreal, offset + list->height() / 2));
            QQuickItem* scrolledRow = nullptr;
            QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, scrolledRow),
                                      Q_ARG(int, visibleIndex));
            check(scrolledRow && QTest::qWaitFor([&] {
                return scrolledRow->property("revealReady").toBool() && scrolledRow->property("revealed").toBool();
            }, 3000), "scrolling asynchronously loads the visible row");
            auto* delegate = find(scrolledRow, "playlistRow");
            check(delegate && !delegate->property("isAnimating").toBool() && delegate->opacity() == 1
                      && scrolledRow->opacity() == 1,
                  "newly visible rows appear fully opaque without a scrolling fade");
            auto* renderedTitle = find(scrolledRow, "playlistSongTitle");
            check(renderedTitle && renderedTitle->property("text").toString() == library.search()->get(visibleIndex).value("music_name").toString(),
                  "reused scroll rows still match the current model");
        }
        for (int activation = 0; activation < 2; ++activation) {
            check(QTest::qWaitFor([&] { return playlistRowsSettled(list); }, 800),
                  "the current model finishes its first presentation before leaving the page");
            QSignalSpy viewportOpacity(list, &QQuickItem::opacityChanged);
            const qreal viewportY = list->property("contentY").toReal();
            QPointer<QQuickItem> stableRow = find(list, "playlistRow");
            root->setVisible(false);
            QTest::qWait(20);
            root->setVisible(true);
            check(list->opacity() == 1 && list->property("contentY").toReal() == viewportY && stableRow,
                  "platform activation immediately restores the presented rows and scroll point");
            QSignalSpy refreshReset(library.search(), &QAbstractItemModel::modelReset);
            auto refreshed = library.search()->serializedTracks();
            library.replaceSearchResults(refreshed);
            check(refreshReset.isEmpty() && stableRow,
                  "a platform refresh with identical songs retains the rendered row instances");
            const int refreshedIndex = stableRow->property("index").toInt();
            auto updatedFields = refreshed[refreshedIndex].toMap();
            updatedFields["music_name"] = QString("refreshed-%1").arg(activation);
            refreshed[refreshedIndex] = updatedFields;
            library.replaceSearchResults(refreshed);
            check(refreshReset.isEmpty() && stableRow &&
                      stableRow->property("itemTitle").toString() == updatedFields.value("music_name").toString(),
                  "same-order metadata refresh updates the existing row without resetting the viewport");
            QTest::qWait(300);
            check(viewportOpacity.isEmpty(), "platform activation and refresh retain full viewport opacity");
        }
        check(warnings.isEmpty(), "model switching produces no QML warnings");
        std::printf("PASS: %d playlist model switch checks\n", count);
        return 0;
    }
    QQuickItem* firstRowLoader = nullptr;
    QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, firstRowLoader), Q_ARG(int, 0));
    QQuickItem* row = nullptr;
    check(QTest::qWaitFor([&] {
        row = firstRowLoader ? find(firstRowLoader, "playlistRow") : nullptr;
        return row && find(row, "playlistBackgroundLayers");
    }, 2000), "the first asynchronous row and its decoration finish loading");
    check(!row->property("itemTitle").toString().isEmpty(),"extracted delegate resolves roles");
    check(row->property("index").toInt() == 0 && QTest::qWaitFor([&] {
        return firstRowLoader->property("revealed").toBool()
            && !row->property("isAnimating").toBool() && row->opacity() > 0.99;
    }, 700), "first delegate renders fully after its asynchronous reveal");
    auto* rowBlur = find(row, "playlistRowBlur");
    auto* rowBackground = find(row, "playlistBackgroundLayers");
    check(rowBlur && rowBackground && !rowBlur->property("active").toBool(),
          "row blur stays unloaded at the default setting");
    if (app.arguments().contains("--scroll-performance-only")) {
        root->setProperty("animatePageEntry", false);
        QVariantList tracks;
        for (int i = 0; i < 1000; ++i) {
            auto track = songs[i % songs.size()].toMap();
            track["songId"] = 20000 + i;
            track["title"] = QString("scroll-%1").arg(i);
            tracks.append(track);
        }
        library.replaceSearchResults(tracks);
        check(QTest::qWaitFor([&] { return !list->property("initialRevealPending").toBool(); }, 4000),
              "large playlist completes asynchronous first viewport");
        window->resize(1000, 370);
        QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, 31), Q_ARG(int, 0));
        auto* content = list->property("contentItem").value<QQuickItem*>();
        check(content, "playlist exposes the actual delegate viewport");
        const auto visibleLoaders = [&] {
            QList<QQuickItem*> rows;
            const qreal top = list->property("contentY").toReal();
            const qreal viewportHeight = list->property("viewportHeight").toReal();
            for (auto* item : content->childItems())
                if (item->property("revealReady").isValid() && item->isVisible() && item->height() > 0
                        && item->y() + item->height() > top && item->y() < top + viewportHeight)
                    rows.append(item);
            return rows;
        };
        const auto rowsReady = [](const QList<QQuickItem*>& rows) {
            return !rows.isEmpty() && std::all_of(rows.begin(), rows.end(), [](QQuickItem* row) {
                return row->property("revealReady").toBool() && row->opacity() == 1;
            });
        };
        check(QTest::qWaitFor([&] { return window->height() == 370 && rowsReady(visibleLoaders()); }, 2000),
              "the compact playlist is ready before growing the viewport");
        const auto resizeAnchorY = list->property("contentY");
        QPointer<QQuickItem> resizeAnchor = visibleLoaders().front();
        const auto compactLayout = list->size();
        const auto textureSize = root->property("rowBackdropTextureSize");
        const QSignalSpy dragWidths(list, &QQuickItem::widthChanged);
        const QSignalSpy dragHeights(list, &QQuickItem::heightChanged);
        const QSignalSpy forcedRefresh(list, list->metaObject()->property(
            list->metaObject()->indexOfProperty("viewportRefreshPending")).notifySignal());
        window->setProperty("interactiveResizing", true);
        for (int step = 1; step <= 36; ++step) {
            const int distance = step <= 20 ? step : 40 - step;
            window->resize(1000 + distance * 22, 370 + distance * 26);
            QTest::qWait(4);
            check(list->width() >= list->property("viewportWidth").toReal()
                      && list->height() >= list->property("viewportHeight").toReal(),
                  "the virtualized layout covers the live clip during a drag");
        }
        check(dragWidths.count() <= 5 && dragHeights.count() <= 6 && list->height() > compactLayout.height()
                  && forcedRefresh.isEmpty() && textureSize == root->property("rowBackdropTextureSize"),
              "live resizing amortizes pool changes and does not force delegates or reallocate backdrops each step");
        std::printf("Live resize: 36 events, %lld list width changes, %lld height changes, %lld forced refresh signals\n",
                    static_cast<long long>(dragWidths.count()), static_cast<long long>(dragHeights.count()),
                    static_cast<long long>(forcedRefresh.count()));
        check(QTest::qWaitFor([&] { return rowsReady(visibleLoaders()); }, 2000),
              "newly exposed rows continue to incubate while the drag is held");
        window->setProperty("interactiveResizing", false);
        check(QTest::qWaitFor([&] { return list->width() == list->property("viewportWidth").toReal()
                      && list->height() == list->property("viewportHeight").toReal()
                      && rowsReady(visibleLoaders()); }, 2000)
                  && resizeAnchor && resizeAnchor == visibleLoaders().front()
                  && list->property("contentY") == resizeAnchorY,
              "releasing the drag commits exact geometry and preserves existing rows and the scroll point");
        window->resize(1000, 370);
        check(QTest::qWaitFor([&] { return list->size() == compactLayout && rowsReady(visibleLoaders()); }, 2000),
              "the compact viewport is ready for the one-shot maximize check");
        const auto compactRows = visibleLoaders();
        const qreal anchorY = list->property("contentY").toReal();
        QPointer<QQuickItem> retained = compactRows.front();
        const auto retainedIndex = retained->property("index").toInt();
        root->setVisible(false);
        check(list->opacity() == 1 && !list->property("initialRevealPending").toBool(),
              "leaving a presented page retains its completed viewport");
        root->setVisible(true);
        check(list->opacity() == 1 && list->property("contentY").toReal() == anchorY,
              "reentering the page keeps its scroll point with no blank reveal frame");
        window->showMinimized();
        check(!root->property("viewportPresentable").toBool(), "minimizing suspends playlist presentation");
        window->showNormal();
        check(list->opacity() == 1 && !list->property("initialRevealPending").toBool(),
              "restoring does not replay the entry fade");
        bool sawExpandedFrame = false;
        bool expandedFrameReady = false;
        const auto compactHeight = list->height();
        auto frameCheck = QObject::connect(window, &QQuickWindow::beforeSynchronizing, list, [&] {
            if (sawExpandedFrame || list->height() <= compactHeight + 300) return;
            sawExpandedFrame = true;
            const auto expandedRows = visibleLoaders();
            expandedFrameReady = expandedRows.size() > compactRows.size() + 6 && rowsReady(expandedRows);
        });
        window->resize(1540, 1250);
        window->update();
        check(QTest::qWaitFor([&] { return sawExpandedFrame; }, 2000) && expandedFrameReady,
              "the first expanded frame shows all newly exposed rows together");
        QObject::disconnect(frameCheck);
        QQuickItem* sameRow = nullptr;
        QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, sameRow), Q_ARG(int, retainedIndex));
        check(retained && retained == sameRow && list->property("contentY").toReal() == anchorY,
              "window changes keep the scroll point and reuse existing delegates");
        window->resize(1000, 680);
        QTest::qWait(60);
        QPointer<QQuickItem> normal = root->property("normalRowBackdrop").value<QQuickItem*>();
        QPointer<QQuickItem> selected = root->property("selectedRowBackdrop").value<QQuickItem*>();
        check(normal && selected && normal != selected, "all rows share two distinct static background textures");
        QSignalSpy normalWidth(normal, &QQuickItem::widthChanged);
        QSignalSpy selectedWidth(selected, &QQuickItem::widthChanged);
        QSignalSpy reveals(list, list->metaObject()->property(
            list->metaObject()->indexOfProperty("rowRevealPending")).notifySignal());
        int loadedRows = 0;
        for (int step = 0; step < 30; ++step) {
            const qreal offset = step * 83;
            list->setProperty("contentY", offset);
            QMetaObject::invokeMethod(list, "forceLayout");
            QCoreApplication::processEvents();
            int index = -1;
            QMetaObject::invokeMethod(list, "indexAt", Q_RETURN_ARG(int, index),
                Q_ARG(qreal, 20), Q_ARG(qreal, offset + list->height() / 2));
            if (index < 0)
                QMetaObject::invokeMethod(list, "indexAt", Q_RETURN_ARG(int, index),
                    Q_ARG(qreal, 20), Q_ARG(qreal, offset + list->height() / 2 + 8));
            QQuickItem* loader = nullptr;
            QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, loader), Q_ARG(int, index));
            check(loader && QTest::qWaitFor([&] { return loader->property("revealReady").toBool(); }, 2000),
                  "scrolling keeps asynchronously loaded visible rows ready");
            auto* current = find(loader, "playlistRow");
            check(current && find(current, "playlistSongTitle")->property("text").toString()
                        == library.search()->get(index).value("music_name").toString(),
                  "scroll reuse renders the current model identity");
            auto* backdrop = find(current, "playlistStaticBackdrop");
            check(backdrop && backdrop->property("source").value<QQuickItem*>() == normal
                      && !QQmlProperty::read(backdrop, "layer.enabled").toBool(),
                  "ordinary rows sample shared decoration without their own offscreen layer");
            auto* blur = find(current, "playlistRowBlur");
            check(!blur->property("active").toBool() && !blur->isVisible(),
                  "disabled row blur does not track viewport visibility");
            const auto imageEffects = current->findChildren<QObject*>("playlistImageEffect");
            check(imageEffects.size() == 5, "cover and four icons use direct texture effects");
            for (auto* effect : imageEffects)
                check(!QQmlProperty::read(effect->parent(), "layer.enabled").toBool(),
                      "row image tinting and rounding do not allocate source layers");
            check(!current->findChildren<QObject*>("roundedImageMeasurer").size(),
                  "row covers create no hidden image measurer or mask");
            ++loadedRows;
        }
        check(loadedRows == 30 && normal && selected && normalWidth.isEmpty() && selectedWidth.isEmpty(),
              "vertical scrolling retains fixed shared background textures");
        check(reveals.isEmpty() && !list->property("rowRevealPending").toBool(),
              "scrolling never restarts the initial whole-viewport reveal traversal");
        int index = -1;
        const qreal contentY = list->property("contentY").toReal();
        QMetaObject::invokeMethod(list, "indexAt", Q_RETURN_ARG(int, index),
            Q_ARG(qreal, 20), Q_ARG(qreal, contentY + list->height() / 2));
        QQuickItem* loader = nullptr;
        QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, loader), Q_ARG(int, index));
        auto* current = find(loader, "playlistRow");
        const auto title = current->property("itemTitle").toString();
        auto* play = find(current, "playlistPlayButtonArea");
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
            play->mapToScene(QPointF(play->width()/2, play->height()/2)).toPoint());
        check(state.currentTrack().title == title, "playing a reused row matches its rendered title");
        root->setProperty("curSelectingIndex", index);
        check(find(current, "playlistStaticBackdrop")->property("source").value<QQuickItem*>() == selected,
              "selecting a reused row switches to the shared selected background");
        check(warnings.isEmpty(), "scroll optimization introduces no QML warnings");
        std::printf("PASS: %d playlist scrolling checks\n", count);
        return 0;
    }
    colors.insert("rowBackgroundOpacity", .5);
    theme.insert("Oran7MusicPlaylistView", colors);
    check(rowBackground->opacity() == .5 && row->opacity() == 1,
          "background opacity applies without fading row text and controls");
    colors.insert("rowBlurEnabled", true);
    colors.insert("rowBlurAmount", .4);
    colors.insert("rowBlurSaturation", -.2);
    colors.insert("rowBlurContrast", .15);
    theme.insert("Oran7MusicPlaylistView", colors);
    check(QTest::qWaitFor([&] {
        auto* slice = rowBlur->property("item").value<QQuickItem*>();
        auto* texture = root->property("playlistBlurTexture").value<QQuickItem*>();
        return slice && texture && slice->property("source").value<QQuickItem*>() == texture;
    }, 1000), "asynchronous row decoration attaches the selected blur texture");
    auto* sharedBlur = find(root, "playlistSharedBlur");
    auto* blurCapture = find(root, "playlistBlurSource");
    auto* blurSlice = rowBlur->property("item").value<QQuickItem*>();
    auto* backdrop = find(window->contentItem(), "playlistFixtureBackdrop");
    auto* blurTexture = root->property("playlistBlurTexture").value<QQuickItem*>();
    check(sharedBlur && sharedBlur->property("blur").toDouble() == .4 &&
          sharedBlur->property("saturation").toDouble() == -.2 &&
          sharedBlur->property("contrast").toDouble() == .15, "the shared blur uses the configured adjustment values");
    check(backdrop && blurCapture && blurSlice && blurTexture &&
              blurCapture->property("sourceItem").value<QQuickItem*>() == backdrop &&
              blurSlice->property("source").value<QQuickItem*>() == blurTexture,
          "the row samples the shared blurred texture");
    const double initialY = list->property("contentY").toDouble();
    const double initialSampleY = blurSlice->property("sourcePosition").toPointF().y();
    list->setProperty("contentY", initialY + 8);
    check(qAbs(blurSlice->property("sourcePosition").toPointF().y() - initialSampleY + 8) < .1,
          "blur sampling follows the row while the list scrolls");
    list->setProperty("contentY", initialY);
    const auto sharedSize = blurTexture->size();
    for (const double sidebarWidth : {170.0, 126.5, 84.25, 37.0, 0.0}) {
        window->setProperty("sidebarWidth", sidebarWidth);
        QCoreApplication::processEvents();
        check(root->property("playlistBlurTexture").value<QQuickItem*>() == blurTexture &&
                  rowBlur->property("item").value<QQuickItem*>() == blurSlice &&
                  blurTexture->size() == sharedSize && row->width() < blurTexture->width() + 1 &&
                  qAbs(blurSlice->property("sourcePosition").toPointF().x() -
                      row->mapToItem(backdrop, QPointF()).x()) < .1,
              "sidebar movement updates the sample position without recreating or resizing the blur texture");
    }
    if (app.arguments().contains("--blur-only")) {
        root->setProperty("renderingActive", false);
        check(root->isVisible() && !blurCapture->property("live").toBool(),
              "occluded playlist suspends sampling without hiding or resetting its rows");
        root->setProperty("renderingActive", true);
        root->setVisible(false);
        QCoreApplication::processEvents();
        check(find(root, "playlistBlurSource") == blurCapture && !blurCapture->property("live").toBool(),
              "hidden playlist keeps the original blur capture without live sampling");
        root->setVisible(true);
        check(find(root, "playlistBlurSource") == blurCapture && blurCapture->property("live").toBool()
                  && root->property("playlistBlurTexture").value<QQuickItem*>() == blurTexture,
              "returning reuses the original playlist blur texture");
        root->setProperty("textureIdleTimeout", 60);
        const auto currentModel = root->property("renderedModel").value<QObject*>();
        const auto currentOffset = list->property("contentY").toDouble();
        const auto currentSelection = root->property("curSelectingIndex").toInt();
        QPointer<QQuickItem> retainedRow = row;
        QPointer<QQuickItem> releasedCapture = blurCapture;
        QPointer<QQuickItem> releasedBackdrop = root->property("normalRowBackdrop").value<QQuickItem*>();
        root->setVisible(false);
        check(QTest::qWaitFor([&] { return releasedCapture.isNull() && releasedBackdrop.isNull(); }, 1500),
              "idle hidden playlist destroys only the blur and row texture subtrees");
        check(retainedRow && root->property("renderedModel").value<QObject*>() == currentModel &&
                  qAbs(list->property("contentY").toDouble() - currentOffset) < .01 &&
                  root->property("curSelectingIndex").toInt() == currentSelection,
              "texture eviction preserves the model, existing row, scroll position and selection");
        check(!root->property("presentationReady").toBool(),
              "evicted hidden page revokes preparation so navigation must warm it before showing");
        root->setVisible(true);
        check(!root->property("presentationReady").toBool(),
              "resuming page cannot be reported ready before the replacement textures are presented");
        check(QTest::qWaitFor([&] { return root->property("presentationReady").toBool(); }, 2000),
              "restored texture subtree becomes ready after real presentation frames");
        check(find(root, "playlistBlurSource") && retainedRow == row &&
                  qAbs(list->property("contentY").toDouble() - currentOffset) < .01,
              "warm restoration restores the blur while preserving the original row and viewport");
        check(warnings.isEmpty(), "playlist blur introduces no QML warnings");
        std::printf("PASS: %d playlist blur checks\n", count);
        return 0;
    }
    if (!app.arguments().contains("--navigation-only")) {
    colors.remove("rowBackgroundOpacity");
    colors.remove("rowBlurEnabled");
    theme.insert("Oran7MusicPlaylistView", colors);
    check(QTest::qWaitFor([&] { return playlistRowsSettled(list); }, 2000),
          "viewport reveal completes before testing independent row entry requests");
    library.search()->setAnimationPending(0,true);
    check(QTest::qWaitFor([&]{return row->opacity()>0.99 && !row->property("isAnimating").toBool()
              && !row->property("needsAnimateIn").toBool()
              && !library.search()->get(0).value("needsAnimateIn").toBool();},900),
          "entry request arriving after first delegate creation cannot leave row zero transparent");
    library.search()->setAnimationPending(0,true);
    check(QTest::qWaitFor([&]{return row->property("isAnimating").toBool();},500),
          "repeated model request still reaches the existing delegate");
    row->setProperty("animationEnabled",false);
    check(row->opacity()>0.99 && !row->property("isAnimating").toBool()
              && !row->property("needsAnimateIn").toBool(),"disabling entry animation restores an opaque row immediately");
    library.search()->setAnimationPending(0,true);
    check(QTest::qWaitFor([&]{return row->opacity()>0.99 && !row->property("needsAnimateIn").toBool();},500),
          "disabled entry effect consumes pending request without hiding the row");
    row->setProperty("animationEnabled",true);
    QMetaObject::invokeMethod(root,"animateItemsFromIndex",Q_ARG(QVariant,0));
    check(QTest::qWaitFor([&]{return row->opacity()>0.99 && !row->property("isAnimating").toBool();},900),
          "page activation animation keeps first row visible after its previous animation requests");
    auto* cover=find(row,"playlistCover");
    auto* coverContent=find(cover,"playlistImageSource");
    check(!find(cover,"roundedImageMeasurer") && coverContent &&
              coverContent->property("sourceSize").toSize().width()>0 &&
              coverContent->property("sourceSize").toSize().width()<=80,
          "ordinary cover decodes at display size without loading an original-size measurer");
    check(!find(cover,"roundedImageTiles"),
          "ordinary cover creates no hidden full-resolution tiled images");
    check(root->property("playlistColorMode").toString()=="Light" &&
              root->property("playlistSurface").value<QColor>()==QColor("#ede7db"),
          "ivory background selects readable dark text independently of window theme");
    colors.insert("rowBackgroundColor", "#243648");
    theme.insert("Oran7MusicPlaylistView",colors);
    check(root->property("playlistColorMode").toString()=="Dark" &&
              root->property("playlistText").value<QColor>()==QColor("#f0f1f3"),
          "live custom dark background switches text contrast without restart");
    colors.insert("rowBackgroundColor", "#ede7db");
    theme.insert("Oran7MusicPlaylistView",colors);
    const auto originalSecondary=root->property("playlistSecondaryText").value<QColor>();
    colors.insert("rowTextColor", "#315e77");
    theme.insert("Oran7MusicPlaylistView",colors);
    check(root->property("playlistText").value<QColor>()==QColor("#315e77") &&
              find(row,"playlistSongTitle")->property("color").value<QColor>()==QColor("#315e77") &&
              find(root,"playlistTabLabel0")->property("color").value<QColor>()==QColor("#d4380d") &&
              find(root,"playlistTabLabel1")->property("color").value<QColor>()==QColor("#ff9c6e") &&
              find(root,"playlistHeaderSearchField")->property("color").value<QColor>()==QColor("#315e77") &&
              find(root,"playlistColumnTitle")->property("color").value<QColor>()==QColor("#315e77") &&
              root->property("playlistSecondaryText").value<QColor>()!=originalSecondary,
          "custom text updates rows search and column labels while page titles retain original orange palette");
    colors.insert("rowTextColor", "");
    theme.insert("Oran7MusicPlaylistView",colors);
    check(root->property("playlistText").value<QColor>()==QColor("#242a31") &&
              root->property("playlistSecondaryText").value<QColor>()==QColor("#58616c"),
          "original palette restores exact actual title and metadata colors");
    const auto backgroundBeforeAccent=root->property("playlistSurface");
    const auto textBeforeAccent=root->property("playlistText");
    colors.insert("rowAccentColor", "#a78bfa");
    theme.insert("Oran7MusicPlaylistView",colors);
    check(root->property("playlistAccent").value<QColor>()==QColor("#a78bfa") &&
              root->property("playlistSurface")==backgroundBeforeAccent && root->property("playlistText")==textBeforeAccent,
          "independent accent changes live without recoloring background or text");
    colors.insert("rowAccentColor", "#22d3ee");
    theme.insert("Oran7MusicPlaylistView",colors);
    auto* headerColumns=find(root,"playlistColumns");
    auto* headerSelection=find(root,"playlistSelection");
    colors.insert("listViewFontPixelSize",20);
    theme.insert("Oran7MusicPlaylistView",colors);
    check(find(root,"playlistColumnTitle")->property("font").value<QFont>().pixelSize()==20 &&
              find(root,"playlistColumnAlbum")->property("font").value<QFont>().pixelSize()==20 &&
              find(root,"playlistColumnDuration")->property("font").value<QFont>().pixelSize()==20 &&
              find(root,"playlistSelectAllText")->property("font").value<QFont>().pixelSize()==20 &&
              find(root,"playlistTabLabel0")->property("font").value<QFont>().pixelSize()==24,
          "header and multi-select fonts follow list size while page tabs retain original size");
    colors.insert("listViewFontPixelSize",16);
    theme.insert("Oran7MusicPlaylistView",colors);
    QTest::mouseMove(window,QPoint(5,5));
    QTest::qWait(350); // 等字号恢复引起的布局与滚动静默期结束，再检查普通进入动画。
    const auto titleBeforeHighlight=find(row,"playlistSongTitle")->position();
    auto* highlightBase=find(row,"playlistHighlightBase");
    auto* highlightAccent=find(row,"playlistHighlightAccent");
    const auto highlightEdgeWidth=row->property("highlightEdgeWidth").toDouble();
    QTest::mouseMove(window,row->mapToScene(QPointF(260,row->height()/2)).toPoint());
    QTest::qWait(100);
    const auto highlightTime=row->property("highlightProgress").toDouble();
    const auto accentTime=row->property("highlightAccentTime").toDouble();
    check(highlightTime>0 && highlightTime<0.8 &&
              row->property("highlightEasingPower").toInt()==4 &&
              qAbs(row->property("highlightBaseProgress").toDouble()-(1-std::pow(1-highlightTime,4)))<0.00001 &&
              qAbs(row->property("highlightAccentProgress").toDouble()-(accentTime<0.5
                  ? std::pow(2*accentTime,4)/2 : 1-std::pow(2*(1-accentTime),4)/2))<0.00001 &&
              row->property("highlightBaseProgress").toDouble()>row->property("highlightAccentProgress").toDouble(),
          "quartic ease-out underlay leads the more pronounced ease-in-out surface mask");
    check(highlightBase && highlightAccent && highlightAccent->x()-highlightBase->x()>highlightEdgeWidth+10 &&
              highlightAccent->z()>=highlightBase->z() &&
              highlightBase->parentItem()->childItems().indexOf(highlightAccent)>
                  highlightBase->parentItem()->childItems().indexOf(highlightBase),
          "opaque surface mask trails above the accent leaving an expanded band during entry");
    window->grabWindow().save(QStringLiteral(ORAN7_TEST_ARTIFACT_DIR)+"/playlist-highlight-enter.png");
    QTest::qWait(300);
    check(row->property("hoverProgress").toDouble()>0.95,"stationary pointer enters normal smooth hover");
    check(highlightBase && highlightAccent && QTest::qWaitFor([&]{
              return highlightBase->x()<0.01 && qAbs(highlightAccent->x()-highlightEdgeWidth)<0.01;
          },600),
          "settled mask covers the accent except for a narrow slanted leading edge");
    check(find(row,"playlistSongTitle")->position()==titleBeforeHighlight,
          "highlight motion leaves song title geometry fixed");
    auto* highlightViewport = find(row, "playlistHighlightViewport");
    const auto hasVisibleAccent = [&] {
        const auto frame = window->grabWindow();
        const auto point = highlightViewport->mapToScene(QPointF(highlightViewport->width() * .38,
                                                                  highlightViewport->height() * .5));
        const auto pixel = frame.pixelColor((point * frame.devicePixelRatio()).toPoint());
        return pixel.blue() - pixel.red() > 100 && pixel.green() - pixel.red() > 90;
    };
    check(hasVisibleAccent(), "settled hover accent is actually visible in the rendered frame");
    window->grabWindow().save(QStringLiteral(ORAN7_TEST_ARTIFACT_DIR)+"/playlist-hover.png");
    QTest::mouseMove(window,QPoint(5,5));
    check(QTest::qWaitFor([&]{
              return highlightBase->x()>0 && highlightAccent->x()-highlightBase->x()>highlightEdgeWidth+10 &&
                  row->property("highlightProgress").toDouble()>0;
          },250),
          "exit uncovers a widening accent trail as the surface mask retracts first");
    window->grabWindow().save(QStringLiteral(ORAN7_TEST_ARTIFACT_DIR)+"/playlist-highlight-exit.png");
    QTest::mouseMove(window,row->mapToScene(QPointF(260,row->height()/2)).toPoint());
    check(QTest::qWaitFor([&]{return qAbs(highlightAccent->x()-highlightEdgeWidth)<0.01;},600),
          "re-entering mid-exit reverses and fully opens the highlight");
    root->setProperty("curSelectingIndex",row->property("itemIndex"));
    QTest::mouseMove(window,QPoint(5,5));
    QTest::qWait(450);
    check(row->property("hoverProgress").toDouble()<0.01 && qAbs(highlightAccent->x()-highlightEdgeWidth)<0.01,
          "selected track retains the accent panel after pointer leaves");
    colors.insert("rowBackgroundOpacity", .5);
    for (const bool blurEnabled : {true, false}) {
        colors.insert("rowBlurEnabled", blurEnabled);
        theme.insert("Oran7MusicPlaylistView", colors);
        QTest::qWait(80);
        check(rowBlur->property("active").toBool() == blurEnabled && hasVisibleAccent(),
              "changing blur while selected leaves the rendered highlight visible");
        root->setProperty("curSelectingIndex", -1);
        check(QTest::qWaitFor([&] { return !highlightViewport->isVisible(); }, 600) && !hasVisibleAccent(),
              "deselecting still retracts the highlight after a blur toggle");
        QTest::mouseMove(window, row->mapToScene(QPointF(260, row->height()/2)).toPoint());
        check(QTest::qWaitFor([&] { return row->property("highlightProgress").toDouble() > .99; }, 650) &&
                  hasVisibleAccent(), "hover still animates to a visible highlight after a blur toggle");
        root->setProperty("curSelectingIndex", row->property("itemIndex"));
        QTest::mouseMove(window, QPoint(5, 5));
    }
    colors.remove("rowBackgroundOpacity");
    colors.remove("rowBlurEnabled");
    theme.insert("Oran7MusicPlaylistView", colors);
    root->setProperty("curSelectingIndex",-1);
    check(QTest::qWaitFor([&] { return !find(row, "playlistHighlightViewport")->isVisible(); }, 650),
          "deselecting retracts and hides both layers");
    root->setProperty("isMultiSelected",true);
    library.search()->setSelected(row->property("itemIndex").toInt(),true);
    QTest::qWait(450);
    check(qAbs(highlightAccent->x()-highlightEdgeWidth)<0.01,"multi-selection uses the same persistent accent panel");
    root->setProperty("isMultiSelected",false);
    QTest::qWait(350);
    QTest::mouseMove(window,row->mapToScene(QPointF(260,row->height()/2)).toPoint());
    QTest::qWait(450);
    const auto staticSurface=row->property("surfaceColor");
    const auto initialContentY=list->property("contentY").toDouble();
    const auto pointerInList=list->mapFromScene(row->mapToScene(QPointF(260,row->height()/2)));
    list->setProperty("contentY",initialContentY+4);
    check(row->property("hovered").toBool() && row->property("hoverProgress").toDouble()>0.99 &&
              row->property("highlightProgress").toDouble()>0.99,
          "small scroll preserves highlight when pointer remains over the same track");
    const auto beforeWheel=list->property("contentY").toDouble();
    const auto wheelPosition=list->mapToScene(pointerInList);
    QWheelEvent wheel(wheelPosition,window->mapToGlobal(wheelPosition),QPoint(),QPoint(0,-8),
        Qt::NoButton,Qt::NoModifier,Qt::NoScrollPhase,false);
    QCoreApplication::sendEvent(window,&wheel);
    QTest::qWait(30);
    check(list->property("contentY").toDouble()>beforeWheel && row->property("hovered").toBool() &&
              row->property("highlightProgress").toDouble()>0.99,
          "real wheel input scrolls without clearing the track still under the mouse");
    QWheelEvent wheelEnd(wheelPosition,window->mapToGlobal(wheelPosition),QPoint(),QPoint(),
        Qt::NoButton,Qt::NoModifier,Qt::ScrollEnd,false,Qt::MouseEventSynthesizedBySystem);
    QCoreApplication::sendEvent(window,&wheelEnd);
    QMetaObject::invokeMethod(list,"cancelFlick");
    const qreal hoverRowStep = row->height() + root->property("listColumSpacing").toDouble();
    QSignalSpy hoverPublishes(root, SIGNAL(curHoveredIndexChanged()));
    const auto beforeBurstHover = root->property("curHoveredIndex");
    list->setProperty("contentY", initialContentY + hoverRowStep * 2);
    list->setProperty("contentY", initialContentY + hoverRowStep * 3);
    list->setProperty("contentY", initialContentY + hoverRowStep);
    check(root->property("curHoveredIndex") == beforeBurstHover && hoverPublishes.isEmpty(),
          "multiple scroll positions leave hover state pending until the window frame");
    check(QTest::qWaitFor([&] { return root->property("curHoveredIndex").toInt() == 1; }, 500)
                  && hoverPublishes.count() == 1,
          "the next frame publishes only the last scroll position's hover");
    QQuickItem* nextHoveredRow=nullptr;
    QMetaObject::invokeMethod(list,"itemAtIndex",Q_RETURN_ARG(QQuickItem*,nextHoveredRow),Q_ARG(int,1));
    check(root->property("curHoveredIndex").toInt()==1 && !row->property("hovered").toBool() &&
              nextHoveredRow && nextHoveredRow->property("hovered").toBool() &&
              nextHoveredRow->property("highlightProgress").toDouble()>0.99,
          "stationary pointer follows the actual row as content scrolls without replaying slide-ins");
    check(QMetaObject::invokeMethod(list,"flick",Q_ARG(qreal,0.0),Q_ARG(qreal,-700.0)),"start actual list flick");
    QTest::qWait(60);
    check(list->property("hoverSuspended").toBool(),"flick suspends transitions while preserving hover hit-testing");
    check(QTest::qWaitFor([&] {
        int expectedHovered = -1;
        QMetaObject::invokeMethod(list, "indexAt", Q_RETURN_ARG(int, expectedHovered),
            Q_ARG(qreal, pointerInList.x() + list->property("contentX").toDouble()),
            Q_ARG(qreal, pointerInList.y() + list->property("contentY").toDouble()));
        QQuickItem* flickHoveredRow = nullptr;
        QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, flickHoveredRow),
                                  Q_ARG(int, expectedHovered));
        return expectedHovered >= 0 && root->property("curHoveredIndex").toInt() == expectedHovered && flickHoveredRow
            && flickHoveredRow->property("highlightProgress").toDouble() > 0.99
            && flickHoveredRow->property("hoverProgress").toDouble() > 0.99;
    }, 400), "actual flick keeps the row under the stationary pointer fully highlighted");
    check(row->property("surfaceColor")==staticSurface,"flick leaves static gradient unchanged");
    QMetaObject::invokeMethod(list,"cancelFlick");
    list->setProperty("contentY",0);
    QTest::qWait(450);
    check(!list->property("hoverSuspended").toBool(),"hover resumes after list settles");
    check(root->property("curHoveredIndex").toInt()==0 && row->property("highlightProgress").toDouble()>0.99,
          "ending scroll leaves the actual hovered track highlighted");
    QTest::mouseMove(window,row->mapToScene(QPointF(260,row->height()+root->property("listColumSpacing").toDouble()/2)).toPoint());
    QTest::qWait(350);
    check(root->property("curHoveredIndex").toInt()==-1,
          "moving pointer into row spacing clears hover instead of sticking to previous track");
    QTest::mouseMove(window,QPoint(5,5));
    QTest::qWait(350);
    check(root->property("curHoveredIndex").toInt()==-1 && row->property("highlightProgress").toDouble()<0.01,
          "leaving playlist clears hover and retracts highlight normally");
    const qreal playIconX = list->property("indexLeftMargin").toReal() + list->property("indexWidth").toReal() / 2;
    const auto playPoint = row->mapToScene(QPointF(playIconX, row->height() / 2)).toPoint();
    auto* playArea = find(row, "playlistPlayButtonArea");
    check(playArea, "the play button has a stable pointer region");
    auto* cursorArea = find(root, "playlistCursorArea");
    auto* cursorController = find(root, "playlistReorder");
    const auto cursorOwnerName = [&] {
        auto* owner = cursorController->property("cursorOwner").value<QObject*>();
        return owner ? owner->objectName() : QString();
    };
    check(cursorArea && cursorController, "the shared cursor is attached to a single mouse area");
    QTest::mouseMove(window, playPoint);
    check(QTest::qWaitFor([&] { return row->property("playIconHovered").toBool(); }),
          "entering the play region directly highlights the icon while it fades in");
    check(cursorOwnerName() == "playlistPlayCursorHover" && window->cursor().shape() == Qt::PointingHandCursor,
          "play hover uses the common button pointing-hand cursor");
    QTest::mouseMove(window, row->mapToScene(QPointF(260, row->height() / 2)).toPoint());
    check(QTest::qWaitFor([&] {
        return !row->property("playIconHovered").toBool() && row->property("hovered").toBool();
    }, 500),
          "play icon hover clears when the pointer enters the rest of the same row");
    check(cursorOwnerName().isEmpty() && window->cursor().shape() == Qt::ArrowCursor,
          "leaving the play button restores the arrow cursor");
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, playPoint);
    check(state.currentTrack().songId == library.search()->get(0).value("songId").toLongLong() &&
              root->property("curSelectingIndex").toInt() == 0, "first row play icon selects the displayed track");
    check(QMetaObject::invokeMethod(root,"itemClicked",Q_ARG(int,3)),"play intent emitted");QTest::qWait(10);
    check(state.currentTrack().songId==4 && root->property("curSelectingIndex").toInt()==3,"click synchronizes metadata and selection");
    check(QMetaObject::invokeMethod(root,"switchToPage",Q_ARG(QVariant,1)),"switch page");QTest::qWait(10);
    check(list->property("count").toInt()==2 && root->property("curSelectingIndex").toInt()==1,"page switch preserves identity focus");
    QMetaObject::invokeMethod(root,"switchToPage",Q_ARG(QVariant,0));QTest::qWait(10);
    const auto listYBeforeMulti=list->y();
    root->setProperty("isMultiSelected",true);auto* selection=find(root,"playlistSelection");selection->setProperty("checked",true);
    check(headerSelection->position()==headerColumns->position() && headerSelection->size()==headerColumns->size() &&
              headerSelection->property("radius")==headerColumns->property("radius") &&
              headerSelection->property("color")==headerColumns->property("color") && list->y()==listYBeforeMulti,
          "multi-select header shares exact normal header geometry color radius without shifting rows");
    window->grabWindow().save(QStringLiteral(ORAN7_TEST_ARTIFACT_DIR)+"/playlist-multi-header.png");
    check(library.search()->get(10).value("isSelected").toBool(),"extracted select all");
    auto* reorder=find(root,"playlistReorder");
    QQuickItem* sourceRow=nullptr;
    QQuickItem* targetRow=nullptr;
    check(QMetaObject::invokeMethod(list,"itemAtIndex",Q_RETURN_ARG(QQuickItem*,sourceRow),Q_ARG(int,3)) && sourceRow,
          "source row exists for pointer drag");
    check(QMetaObject::invokeMethod(list,"itemAtIndex",Q_RETURN_ARG(QQuickItem*,targetRow),Q_ARG(int,0)) && targetRow,
          "target row exists for pointer drag");
    QQuickItem* handle = nullptr;
    check(QTest::qWaitFor([&] {
        handle = sourceRow->property("dragHandleItem").value<QQuickItem*>();
        return handle && handle->isVisible();
    }, 2000), "multi-select exposes a visible drag handle after asynchronous row loading");
    const auto dragStart=handle->mapToScene(QPointF(handle->width()/2,handle->height()/2)).toPoint();
    const auto dragEnd=targetRow->mapToScene(QPointF(targetRow->width()-60,3)).toPoint();
    QTest::mouseMove(window, dragStart);
    check(QTest::qWaitFor([&] { return sourceRow->property("dragIconHovered").toBool(); }),
          "multi-select hover follows the drag handle despite the capture layer");
    QSignalSpy dragHoverChanges(sourceRow, SIGNAL(dragIconHoveredChanged()));
    for (int offset : {1, -1, 2, -2}) {
        QTest::mouseMove(window, dragStart + QPoint(offset, 0));
        QTest::qWait(36);
    }
    const bool dragHoverRetained = sourceRow->property("dragIconHovered").toBool();
    const bool noSpuriousHoverChanges = dragHoverChanges.isEmpty();
    check(dragHoverRetained && noSpuriousHoverChanges
              && cursorOwnerName() == "playlistDragCursorHover" && window->cursor().shape() == Qt::ArrowCursor,
          "moving within the handle keeps its hover and arrow cursor stable");
    QTest::mouseMove(window, sourceRow->mapToScene(QPointF(260, sourceRow->height() / 2)).toPoint());
    check(QTest::qWaitFor([&] { return !sourceRow->property("dragIconHovered").toBool(); }, 500),
          "leaving the drag handle clears its hover");
    QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,dragStart);
    check(root->property("dragActive").toBool() && root->property("dragSourceIndex").toInt()==3,
          "pressing actual visible handle starts drag");
    QTest::mouseMove(window,dragEnd,30);
    check(window->cursor().shape() == Qt::ClosedHandCursor,
          "active drag changes the arrow to a closed hand");
    QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,dragEnd);
    QTest::qWait(10);
    check(!root->property("dragActive").toBool() && list->property("interactive").toBool(),
          "release ends pointer drag and restores scrolling");
    check(library.search()->get(0).value("songId")==4 && root->property("curSelectingIndex").toInt()==0,"reorder keeps playback selection");
    window->setWidth(700);
    list->setProperty("contentY",180);
    QTest::qWait(60);
    sourceRow=nullptr;targetRow=nullptr;
    QMetaObject::invokeMethod(list,"itemAtIndex",Q_RETURN_ARG(QQuickItem*,sourceRow),Q_ARG(int,6));
    QMetaObject::invokeMethod(list,"itemAtIndex",Q_RETURN_ARG(QQuickItem*,targetRow),Q_ARG(int,4));
    check(sourceRow && targetRow,"scrolled rows exist after window resize");
    const auto checkboxPos=sourceRow->mapToScene(QPointF(20,sourceRow->height()/2)).toPoint();
    QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,checkboxPos);
    check(!library.search()->get(6).value("isSelected").toBool() && !root->property("dragActive").toBool(),
          "checkbox toggles selection without starting drag");
    const auto movedSong=library.search()->get(6).value("songId");
    handle=sourceRow->property("dragHandleItem").value<QQuickItem*>();
    const auto resizedStart=handle->mapToScene(QPointF(handle->width()/2,handle->height()/2)).toPoint();
    const auto resizedEnd=targetRow->mapToScene(QPointF(targetRow->width()-60,3)).toPoint();
    QTest::mousePress(window,Qt::LeftButton,Qt::NoModifier,resizedStart);
    check(root->property("dragActive").toBool() && root->property("dragSourceIndex").toInt()==6,
          "resized and scrolled handle starts correct row drag");
    QTest::mouseMove(window,resizedEnd,30);
    QTest::mouseRelease(window,Qt::LeftButton,Qt::NoModifier,resizedEnd);
    QTest::qWait(10);
    check(library.search()->get(4).value("songId")==movedSong &&
              !library.search()->get(4).value("isSelected").toBool(),
          "pointer reorder after resize preserves track and selection");
    window->setWidth(1000);
    list->setProperty("contentY",0);
    root->setProperty("isMultiSelected",false);check(!library.search()->get(10).value("isSelected").toBool(),"clear multi selection");
    QTest::qWait(350);
    row=find(list,"playlistRow");
    check(row && row->opacity()>0.9 && row->height()>0 && row->width()>0,"rows remain visible after reorder animation");
    window->grabWindow().save(QStringLiteral(ORAN7_TEST_ARTIFACT_DIR)+"/playlist.png");
    auto* header=find(root,"playlistHeader");
    auto* tabs=find(root,"playlistHeaderTabs");
    auto* searchRect=find(root,"playlistHeaderSearchRect");
    auto* searchField=find(root,"playlistHeaderSearchField");
    auto* multiButton=find(root,"playlistHeaderMultiSelect");
    check(tabs->y()==0 && multiButton->width()==40 && multiButton->y()==4 &&
              multiButton->x()+multiButton->width()==header->width()-30 && searchRect->width()==60,
          "original tab search and multi-select geometry restored");
    window->setWidth(620);
    QTest::qWait(60);
    check(tabs->y()==0 && multiButton->y()==4 &&
              multiButton->x()+multiButton->width()==header->width()-30,
          "original header remains in its original row after resizing");
    searchField->forceActiveFocus();
    QTest::qWait(300);
    check(searchRect->width()==120,"original focus-triggered search expansion restored");
    searchField->setFocus(false);
    QTest::qWait(300);
    check(searchRect->width()==60,"original empty search collapse restored");
    QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,
                     multiButton->mapToScene(QPointF(multiButton->width()/2,multiButton->height()/2)).toPoint());
    check(root->property("isMultiSelected").toBool(),"original header multi-select button remains clickable");
    QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,
                     multiButton->mapToScene(QPointF(multiButton->width()/2,multiButton->height()/2)).toPoint());
    check(!root->property("isMultiSelected").toBool(),"original header button exits multi-select");
    auto* underline = find(header, "playlistHeaderUnderline");
    auto* firstTab = find(tabs, "playlistTabLabel0");
    auto* secondTab = find(tabs, "playlistTabLabel1");
    check(underline && firstTab && secondTab, "playlist tabs share an underline");
    const auto targetUnderlineWidth = [](QQuickItem* tab) {
        return qMin(tab->width(), qMax(12.0, tab->width() - 24));
    };
    const auto underlineAt = [&](QQuickItem* tab) {
        const auto center = tab->mapToItem(header, QPointF(tab->width() / 2, tab->height()));
        return underline->isVisible() && qAbs(underline->width() - targetUnderlineWidth(tab)) < 0.1 &&
               qAbs(underline->x() + underline->width() / 2 - center.x()) < 0.1 &&
               qAbs(underline->y() - center.y() - 3) < 0.1;
    };
    const auto stretched = [&] {
        return underline->width() > qMax(targetUnderlineWidth(firstTab), targetUnderlineWidth(secondTab)) + 8;
    };
    const auto clickPlaylistTab = [&](QQuickItem* tab) {
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
            tab->mapToScene(QPointF(tab->width() / 2, tab->height() / 2)).toPoint());
    };
    const auto fadingRow = [&]() -> QQuickItem* {
        for (auto* row : visiblePlaylistRows(list))
            if (row->property("isAnimating").toBool() && row->opacity() < 0.99)
                return row;
        return nullptr;
    };
    const QSignalSpy tabViewportOpacity(list, &QQuickItem::opacityChanged);
    check(underlineAt(firstTab), "the underline starts centered on the first tab");
    clickPlaylistTab(secondTab);
    check(root->property("currentPageIndex").toInt() == 1 && QTest::qWaitFor(stretched, 250) &&
              QTest::qWaitFor([&] { return fadingRow(); }, 600) && finishesRowFade(fadingRow()) &&
              QTest::qWaitFor([&] { return underlineAt(secondTab); }, 600),
          "clicking the next tab stretches the underline and fades the visible delegates in");
    check(QMetaObject::invokeMethod(root, "switchToPage", Q_ARG(QVariant, 0)) &&
              QTest::qWaitFor(stretched, 250) && QTest::qWaitFor([&] { return fadingRow(); }, 600),
          "programmatic tab changes also fade the visible delegates while moving the underline");
    QPointer<QQuickItem> outgoingRow = fadingRow();
    clickPlaylistTab(secondTab);
    check(QTest::qWaitFor([&] { return !outgoingRow && underlineAt(secondTab) && playlistRowsSettled(list); }, 1000)
              && tabViewportOpacity.isEmpty(),
          "a rapid reverse retires the old delegate and leaves the viewport opaque");
    clickPlaylistTab(secondTab);
    QTest::qWait(60);
    check(playlistRowsSettled(list) && tabViewportOpacity.isEmpty(),
          "clicking the selected tab does not replay delegate fades");
    QMetaObject::invokeMethod(root, "switchToPage", Q_ARG(QVariant, 0));
    check(QTest::qWaitFor([&] { return underlineAt(firstTab); }, 600),
          "the underline collapses to the first tab and stays aligned");
    window->setWidth(1000);
    window->setHeight(360);
    QTest::mouseMove(window, QPoint(5, 5));
    // 使用远大于视口缓存的模型，避免整份短名单仍驻留而无需复用。
    const auto tracksBeforeReuse = library.search()->serializedTracks();
    QVariantList reuseTracks;
    for (int i = 0; i < 100; ++i) {
        auto track = songs[i % songs.size()].toMap();
        track.insert("songId", 60000 + i);
        track.insert("music_name", QString("reuse-%1").arg(i));
        reuseTracks.append(track);
    }
    library.replaceSearchResults(reuseTracks);
    check(QTest::qWaitFor([&] {
        return list->property("count").toInt() == reuseTracks.size()
            && root->property("presentationReady").toBool();
    }, 1200), "the larger list has a complete initial viewport before reuse is checked");
    check(QMetaObject::invokeMethod(list, "positionViewAtBeginning"), "start reuse check at the top");
    QTest::qWait(80);
    QVector<QPair<QPointer<QQuickItem>, int>> initialRows;
    for (int i = 1; i < list->property("count").toInt(); ++i) {
        QQuickItem* item = nullptr;
        QMetaObject::invokeMethod(list, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, i));
        if (item) initialRows.append(qMakePair(QPointer<QQuickItem>(item), i));
    }
    const double offsetBeforeReuse = list->property("contentY").toDouble();
    const double rowStep = root->property("elementRectangleHeight").toDouble() + root->property("listColumSpacing").toDouble();
    bool reusedRow = false;
    for (int i = 1; i <= 16; ++i) {
        list->setProperty("contentY", offsetBeforeReuse + i * rowStep);
        QTest::qWait(20);
        for (const auto& [item, oldIndex] : initialRows) {
            if (!item || item->property("pooled").toBool() || item->property("index").toInt() == oldIndex) continue;
            const int newIndex = item->property("index").toInt();
            const auto* renderedRow = find(item, "playlistRow");
            if (!renderedRow) continue;
            check(renderedRow->property("itemSongId").toLongLong() ==
                    library.search()->get(newIndex).value("songId").toLongLong() &&
                      !renderedRow->property("hovered").toBool() && renderedRow->property("hoverProgress").toDouble() < .001,
                  "recycled delegate uses the new track and clears the old pointer state");
            reusedRow = true;
        }
    }
    check(reusedRow, "scrolling reuses existing playlist delegates");
    window->setHeight(680);
    library.replaceSearchResults(tracksBeforeReuse);
    check(QTest::qWaitFor([&] { return list->property("count").toInt() == tracksBeforeReuse.size(); }, 800),
          "restore the original playlist after the reuse check");
    QMetaObject::invokeMethod(list, "positionViewAtBeginning");
    if (app.arguments().contains("--scroll-interaction-only")) {
        check(warnings.isEmpty(), "playlist scrolling, hover and reorder introduce no QML warnings");
        std::printf("PASS: %d playlist interaction checks\n", count);
        return 0;
    }
    }
    const auto pages=QUrl::fromLocalFile(QStringLiteral(APP_ROOT)+"/src/qml/RightPage/MainStackView").toString();
    const auto basicFolder=QUrl::fromLocalFile(QStringLiteral(APP_ROOT)+"/src/qml/Basic").toString();
    auto pagesSource=QString(R"(
import QtQuick
import QtQuick.Controls
import Client 1.0
import Oran7NetEaseAuth 1.0
import "%1"
import "%2"
import "%3"
Window { width:1000;height:680;visible:true;color:"#222228"
    property int qqImplicitRefreshes: 0
    property int staleNavigationCallbacks: 0
    property bool recommendationDrawerAvailable: true
    property alias viewportTransitionRunning: stack.viewportTransitionRunning
    readonly property Item currentPage: stack.currentItem
    readonly property int stackDepth: stack.depth
    function showAccount(name) { NcmSession.userName = name; NcmSession.isLoggedIn = name.length > 0 }
    function requestLogin() { BasicConfig.openNeteaseLoginPopup() }
    function coverTerminal() { stack.navigateTo("IntegratedMusicStack") }
    function requestThenKeepTerminal() {
        stack.navigateTo("IntegratedMusicStack", () => staleNavigationCallbacks++)
        stack.navigateTo("MusicTerminalStack")
    }
    function uncoverTerminal() { stack.goBack() }
    function tryUnknownRoute() { stack.navigateTo("constructor") }
    QtObject {
        id: qqBackend
        property bool searchBusy: false
        property bool likedBusy: false
        property string errorMessage: ""
        function fetchLiked() { qqImplicitRefreshes++ }
    }
    MainStackView {
        id: stack
        anchors.fill:parent
        anchors.bottomMargin: 80
        initialStackName: "MusicTerminalStack"
        pageInitialProperties: ({ MusicTerminalStack: {
            objectName: "musicTerminal",
            qqMusicService: qqBackend,
            qqLikedModel: Client.tracks.qqLiked,
            qqSearchModel: Client.tracks.qqSearch
        } })
    }
    Oran7RecommendationDrawer {
        id: drawer
        anchors.top: stack.top
        anchors.bottom: stack.bottom
        anchors.right: stack.right
        width: 440
        z: 1
        available: recommendationDrawerAvailable
    }
    Oran7MusicPlayControls {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 80
        visibleOpacity: 1
        showRecommendationQueue: recommendationDrawerAvailable
        recommendationQueueOpen: drawer.opened
        onRecommendationQueueClicked: drawer.toggle()
    }
    Connections {
        target: BasicConfig
        function onOpenNeteaseLoginPopup() {
            stack.navigateTo("MusicTerminalStack", page => page.openNeteaseLogin())
        }
    }
})").arg(pages,basicFolder,folder);
    engine.loadData(pagesSource.toUtf8(),QUrl("qrc:/P17PagesFixture.qml"));QTest::qWait(120);
    check(engine.rootObjects().size()==2,"production local/search pages load without playback strategy replicas");
    auto* pagesWindow=qobject_cast<QQuickWindow*>(engine.rootObjects().last());
    check(QTest::qWaitFor([&] { return pagesWindow->property("currentPage").value<QQuickItem*>(); }, 2000),
          "asynchronous startup commits the first route");
    auto* terminal=find(pagesWindow->contentItem(),"musicTerminal");
    check(terminal && pagesWindow->property("currentPage").value<QQuickItem*>()==terminal &&
              pagesWindow->property("stackDepth").toInt()==1, "main stack creates its initial route on startup");
    auto* cloudPage=find(terminal,"musicTerminalNeteasePage");
    auto* qqLoader=find(terminal,"musicTerminalQQLoader");
    auto* providerTabs=find(terminal,"musicTerminalProviderTabs");
    auto* qqTab=find(terminal,"musicTerminalQQTab");
    auto* neteaseTab=find(terminal,"musicTerminalNeteaseTab");
    auto* cloudList=find(cloudPage,"cloudMusicPlaylist");
    auto* neteaseLoginHint = find(cloudPage, "neteaseMusicLoginHint");
    check(neteaseLoginHint && neteaseLoginHint->isVisible(), "signed-out NetEase favorites show a login hint");
    check(cloudList && cloudList->property("currentPageIndex").toInt()==0 &&
              cloudList->property("listModel").value<QObject*>()==library.liked(),
          "cloud search page defaults to liked list after tab swap");
    check(cloudPage->property("isActive").toBool() && !qqLoader->property("active").toBool(),
          "terminal initially activates NetEase and defers creating QQ");
    if (app.arguments().contains("--navigation-only")) {
        library.restoreIntegratedTracks({songs[0]});
        bool sawIntegratedEntry = false;
        bool integratedEntryFading = false;
        bool observeTerminalReturn = false;
        bool sawTerminalEntry = false;
        bool terminalEntryFading = false;
        const auto stackFrames = QObject::connect(pagesWindow, &QQuickWindow::beforeSynchronizing, terminal, [&] {
            auto* current = pagesWindow->property("currentPage").value<QQuickItem*>();
            if (!sawIntegratedEntry && current && current != terminal && current->property("isActive").toBool()) {
                sawIntegratedEntry = true;
                integratedEntryFading = visiblePlaylistEntryStarted(find(current, "playlistListView"));
            } else if (observeTerminalReturn && !sawTerminalEntry && current == terminal
                    && cloudPage->property("isActive").toBool()) {
                sawTerminalEntry = true;
                terminalEntryFading = visiblePlaylistEntryStarted(find(cloudList, "playlistListView"));
            }
        });
        QPointer<QQuickItem> retainedTerminal = terminal;
        QPointer<QQuickItem> retainedCloudList = cloudList;
        QMetaObject::invokeMethod(pagesWindow, "requestThenKeepTerminal");
        check(pagesWindow->property("currentPage").value<QQuickItem*>() == terminal,
              "a cancelled cold route keeps the current production page");
        QMetaObject::invokeMethod(pagesWindow, "coverTerminal");
        check(pagesWindow->property("currentPage").value<QQuickItem*>() == terminal && terminal->isVisible(),
              "old production page stays visible during target incubation and warmup");
        check(QTest::qWaitFor([&] { return pagesWindow->property("currentPage").value<QQuickItem*>() != terminal; }, 3000),
              "production music library commits after warmup");
        auto* integrated = pagesWindow->property("currentPage").value<QQuickItem*>();
        check(integrated->property("__stack__") == "IntegratedMusicStack"
                  && integrated->property("presentationReady").toBool()
                  && !terminal->isVisible() && pagesWindow->property("staleNavigationCallbacks").toInt() == 0,
              "target viewport is ready and cancelled callbacks cannot commit");
        check(QTest::qWaitFor([&] { return sawIntegratedEntry; }, 1000) && integratedEntryFading,
              "a cold main stack commits directly to its visible row fades");
        observeTerminalReturn = true;
        QMetaObject::invokeMethod(pagesWindow, "uncoverTerminal");
        check(pagesWindow->property("currentPage").value<QQuickItem*>() == integrated && integrated->isVisible(),
              "cached return also retains the outgoing production page during preparation");
        check(QTest::qWaitFor([&] { return pagesWindow->property("currentPage").value<QQuickItem*>() == terminal; }, 3000)
                  && retainedTerminal && retainedCloudList && cloudPage->isVisible()
                  && terminal->property("presentationReady").toBool() && !integrated->isVisible(),
              "return restores the same ready terminal and playlist instances");
        auto* neteaseViewport = find(cloudList, "playlistListView");
        QPointer<QQuickItem> retainedNeteaseRow = find(neteaseViewport, "playlistRow");
        const auto neteaseRowAnimating = [&] {
            return retainedNeteaseRow && retainedNeteaseRow->property("isAnimating").toBool();
        };
        check(QTest::qWaitFor(neteaseRowAnimating, 1000),
              "returning to the cached main stack starts its visible row entry fades");
        check(QTest::qWaitFor([&] { return sawTerminalEntry; }, 1000) && terminalEntryFading,
              "a cached main stack starts the fade on its first active frame");
        QObject::disconnect(stackFrames);
        check(QTest::qWaitFor([&] { return playlistRowsSettled(neteaseViewport); }, 1000),
              "cached stack entry finishes without rebuilding the playlist");
        const auto chooseProvider = [&](QQuickItem* tab) {
            QTest::mouseClick(pagesWindow, Qt::LeftButton, Qt::NoModifier,
                tab->mapToScene(QPointF(tab->width() / 2, tab->height() / 2)).toPoint());
        };
        chooseProvider(qqTab);
        check(QTest::qWaitFor([&] {
            auto* page = find(qqLoader, "musicTerminalQQPage");
            return terminal->property("presentedProvider").toInt() == 1
                && page && page->property("isActive").toBool()
                && page->isVisible() && page->property("presentationReady").toBool();
        }, 1000), "the empty QQ provider page can complete presentation");
        auto* qqMusicList = find(qqLoader, "qqMusicPlaylist");
        auto* qqListView = find(qqMusicList, "playlistListView");
        bool sawQqRows = false;
        bool qqFirstRowsFading = false;
        const auto qqFrames = QObject::connect(pagesWindow, &QQuickWindow::beforeSynchronizing, qqListView, [&] {
            if (sawQqRows || qqListView->property("count").toInt() == 0
                    || qqListView->property("initialRevealPending").toBool()) return;
            sawQqRows = true;
            qqFirstRowsFading = visiblePlaylistEntryStarted(qqListView);
        });
        library.qqLiked()->replaceTracks({QVariantMap{{"path", "qqmusic://song/entryFixture"},
                                                     {"title", "QQ entry fixture"}}});
        check(QTest::qWaitFor([&] { return sawQqRows; }, 1000) && qqFirstRowsFading,
              "favorites arriving after QQ activation fade in on their first ready frame");
        QObject::disconnect(qqFrames);
        check(QTest::qWaitFor([&] { return playlistRowsSettled(qqListView); }, 1000), "QQ entry completes");
        QSignalSpy providerFadeChanges(retainedNeteaseRow.data(), retainedNeteaseRow->metaObject()->property(
            retainedNeteaseRow->metaObject()->indexOfProperty("isAnimating")).notifySignal());
        bool sawProviderEntry = false;
        bool providerEntryFading = false;
        const auto providerFrames = QObject::connect(pagesWindow, &QQuickWindow::beforeSynchronizing, neteaseViewport, [&] {
            if (sawProviderEntry || !cloudPage->property("isActive").toBool()) return;
            sawProviderEntry = true;
            providerEntryFading = visiblePlaylistEntryStarted(neteaseViewport);
        });
        chooseProvider(neteaseTab);
        const bool providerAnimated = QTest::qWaitFor(neteaseRowAnimating, 1000);
        if (!providerAnimated || !retainedNeteaseRow || retainedNeteaseRow != find(neteaseViewport, "playlistRow"))
            std::printf("PROVIDER_ENTRY: animated=%d active=%d visible=%d enabled=%d presentable=%d count=%d pending=%d retained=%d same=%d events=%lld\n",
                providerAnimated, cloudPage->property("isActive").toBool(), cloudList->isVisible(), cloudList->isEnabled(),
                cloudList->property("viewportPresentable").toBool(), library.liked()->count(),
                neteaseViewport->property("initialRevealPending").toBool(), bool(retainedNeteaseRow),
                retainedNeteaseRow == find(neteaseViewport, "playlistRow"), (long long)providerFadeChanges.count());
        check(providerAnimated
                  && cloudPage->isVisible()
                  && retainedNeteaseRow && retainedNeteaseRow == find(neteaseViewport, "playlistRow"),
              "switching providers replays entry with the same NetEase rows");
        check(QTest::qWaitFor([&] { return sawProviderEntry; }, 1000) && providerEntryFading,
              "the incoming provider starts fading on its first active frame");
        QObject::disconnect(providerFrames);
        check(QTest::qWaitFor([&] { return playlistRowsSettled(neteaseViewport); }, 1000)
                  && neteaseViewport->opacity() == 1 && providerFadeChanges.count() == 2,
              "a provider switch plays exactly one delegate fade per visible row");
        cloudList->setProperty("textureIdleTimeout", 60);
        const auto savedY = neteaseViewport->property("contentY").toDouble();
        bool sawCachedQqEntry = false;
        bool cachedQqEntryFading = false;
        const auto cachedQqFrame = QObject::connect(pagesWindow, &QQuickWindow::beforeSynchronizing, qqListView, [&] {
            if (sawCachedQqEntry || terminal->property("presentedProvider").toInt() != 1) return;
            sawCachedQqEntry = true;
            cachedQqEntryFading = visiblePlaylistEntryStarted(qqListView);
        });
        chooseProvider(qqTab);
        check(QTest::qWaitFor([&] { return terminal->property("presentedProvider").toInt() == 1; }, 1500),
              "provider switch commits QQ before idling the previous page");
        check(QTest::qWaitFor([&] { return sawCachedQqEntry; }, 1000) && cachedQqEntryFading,
              "the cached QQ provider starts fading on its first active frame");
        QObject::disconnect(cachedQqFrame);
        check(QTest::qWaitFor([&] { return !cloudList->property("normalRowBackdrop").value<QQuickItem*>(); }, 1500),
              "hidden provider page releases its texture cache after the idle deadline");
        auto* retainedQQPage = find(qqLoader, "musicTerminalQQPage");
        chooseProvider(neteaseTab);
        check(retainedQQPage->isVisible() && !cloudPage->property("isActive").toBool(),
              "cold provider return retains the outgoing page while warming textures");
        check(QTest::qWaitFor([&] { return terminal->property("presentedProvider").toInt() == 0 &&
                  cloudPage->property("isActive").toBool() && terminal->property("presentationReady").toBool(); }, 2000),
              "provider return commits only after the retained playlist becomes ready");
        check(retainedNeteaseRow && retainedNeteaseRow == find(neteaseViewport, "playlistRow") &&
                  qAbs(neteaseViewport->property("contentY").toDouble() - savedY) < .01,
              "cold provider handoff keeps the same row and scroll position");
        check(QTest::qWaitFor([&] { return playlistRowsSettled(neteaseViewport); }, 1000),
              "the last NetEase entry completes before the refresh check");
        library.replaceLikedTracks(songs);
        check(QTest::qWaitFor([&] { return playlistRowsSettled(neteaseViewport)
                      && neteaseViewport->property("count").toInt() == songs.size(); }, 1000),
              "a longer favorites list is ready to verify its saved scroll position");
        state.selectTrack(*Oran7Track::fromVariantMap(songs.front().toMap()));
        neteaseViewport->setProperty("contentY", 150);
        QTest::qWait(60);
        const auto refreshY = neteaseViewport->property("contentY").toReal();
        emit cloud.likedFetchFinished(library.liked()->count());
        QTest::qWait(50);
        check(neteaseViewport->property("contentY").toReal() == refreshY && playlistRowsSettled(neteaseViewport),
              "a later favorites completion neither recenters the active list nor replays its fade");
        const qreal cachedWidth = integrated->width();
        const QSignalSpy cachedResizes(integrated, &QQuickItem::widthChanged);
        pagesWindow->setProperty("viewportTransitionRunning", true);
        for (const int width : {970, 930, 890, 840}) {
            pagesWindow->setWidth(width);
            QCoreApplication::processEvents();
            check(terminal->width() == width && integrated->width() == cachedWidth,
                  "only the active stack page follows the changing viewport width");
        }
        check(cachedResizes.isEmpty(), "hidden cached stack avoids the resize cascade");
        pagesWindow->setProperty("viewportTransitionRunning", false);
        check(integrated->width() == 840 && cachedResizes.count() == 1,
              "the same cached page catches up to the new width once at the end of the transition");
        QMetaObject::invokeMethod(pagesWindow, "coverTerminal");
        check(pagesWindow->property("currentPage").value<QQuickItem*>() == integrated,
              "after the transition the prepared cache still reopens immediately");
        check(warnings.isEmpty(), "production page warmup introduces no QML warnings");
        std::printf("PASS: %d playlist navigation checks\n", count);
        return 0;
    }
    check(pagesWindow->property("qqImplicitRefreshes").toInt()==0,
          "entering the terminal does not fetch QQ favorites before the QQ tab is selected");
    check(providerTabs && neteaseTab && qqTab, "both provider tabs are mounted");
    const auto rightEdge = [](QQuickItem* item) { return item->mapToScene(QPointF(item->width(), 0)).x(); };
    const auto qqTabOrigin = qqTab->mapToScene(QPointF());
    const auto slant = providerTabs->property("slant").toDouble();
    check(slant > 0 && qAbs(rightEdge(neteaseTab) - qqTabOrigin.x() - slant) < 0.5 &&
              neteaseTab->mapToScene(QPointF()).y() == qqTabOrigin.y(),
          "the provider tabs share one slanted edge");
    for (const auto fraction : {0.2, 0.8}) {
        const auto join = qqTab->mapToScene(QPointF(slant * (1 - fraction), qqTab->height() * fraction));
        const auto left = join - QPointF(1, 0);
        const auto right = join + QPointF(1, 0);
        check(neteaseTab->contains(neteaseTab->mapFromScene(left)) && !qqTab->contains(qqTab->mapFromScene(left)) &&
                  !neteaseTab->contains(neteaseTab->mapFromScene(right)) && qqTab->contains(qqTab->mapFromScene(right)),
              "pointer hit testing follows the slanted divider");
    }
    auto* neteaseName = find(neteaseTab, "musicTerminalProviderName");
    auto* qqName = find(qqTab, "musicTerminalProviderName");
    check(neteaseName && qqName && neteaseName->property("text").toString() == QStringLiteral("网易云音乐") &&
              qqName->property("text").toString() == QStringLiteral("QQ 音乐"),
          "both tabs show their provider names as a single line");
    const auto tabsTop = providerTabs->mapToScene(QPointF()).y();
    const auto tabsBottom = tabsTop + providerTabs->height();
    const auto tabTop = neteaseTab->mapToScene(QPointF()).y();
    check(tabTop >= tabsTop && tabTop + neteaseTab->height() <= tabsBottom,
          "the tab buttons stay inside the search row vertically");
    const auto sharesSearchRow = [&](QQuickItem* search, QQuickItem* playlist) {
        return search && playlist && search->mapToScene(QPointF()).y() == tabsTop &&
               rightEdge(search) < providerTabs->mapToScene(QPointF()).x() &&
               playlist->mapToScene(QPointF()).y() > qMax(tabsBottom, tabsTop + search->height());
    };
    auto* searchBar = find(cloudPage, "neteaseSearchTopBar");
    auto* providerColumns = find(cloudList, "playlistColumns");
    auto* providerList = find(cloudList, "playlistListView");
    check(sharesSearchRow(searchBar, cloudList) && providerColumns && providerList &&
              rightEdge(providerColumns) >= rightEdge(providerTabs) && rightEdge(providerList) >= rightEdge(providerTabs),
          "the tabs share the search row and leave the full table width below");
    const auto tabsHeight = providerTabs->height();
    const auto songsTop = providerList->mapToScene(QPointF()).y();
    QTranslator terminalEnglish;
    check(terminalEnglish.load(":/i18n/oran7_en_US.qm") && QCoreApplication::installTranslator(&terminalEnglish),
          "load the production English translation for the terminal");
    engine.retranslate();
    QCoreApplication::processEvents();
    check(neteaseName->property("text").toString() == "NetEase Music" &&
              qqName->property("text").toString() == "QQ Music" &&
              providerTabs->height() == tabsHeight && providerList->mapToScene(QPointF()).y() == songsTop,
          "switching to English preserves the tabs' height and song viewport position");
    QCoreApplication::removeTranslator(&terminalEnglish);
    engine.retranslate();
    QCoreApplication::processEvents();
    const auto terminalPreview = pagesWindow->grabWindow();
    terminalPreview.copy(0, 0, terminalPreview.width(), qRound((songsTop + 7) * terminalPreview.devicePixelRatio()))
        .save(QStringLiteral(ORAN7_TEST_ARTIFACT_DIR) + "/music-terminal-bookmarks.png");
    const auto accountName = QStringLiteral("NetEase Test Account");
    QMetaObject::invokeMethod(pagesWindow, "showAccount", Q_ARG(QVariant, accountName));
    check(!neteaseLoginHint->isVisible(), "NetEase hides the hint after signing in");
    auto* nickname = find(cloudPage, "neteaseAccountNickname");
    check(nickname && nickname->property("font").value<QFont>().bold() &&
          QTest::qWaitFor([&] { return nickname->property("color").value<QColor>() == QColor("#fc3d49"); }, 450) &&
          nickname->property("text").toString().startsWith(accountName), "logged-in NetEase nickname is bold and red");
    QMetaObject::invokeMethod(pagesWindow, "showAccount", Q_ARG(QVariant, QString()));
    auto* searchInput = find(cloudPage, "neteaseSearchField");
    auto* searchButton = find(cloudPage, "neteaseSearchButton");
    check(searchInput && searchButton, "NetEase search field and button are present");
    const auto centerOf = [](QQuickItem* item) {
        return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
    };
    const QPoint outsideSearch = cloudList->mapToScene(QPointF(10, 10)).toPoint();
    const auto checkSearchMotion = [&](QQuickItem* input, QQuickItem* button, QQuickItem* account, QQuickItem* accountLabel) {
        check(input && button && account && accountLabel, "provider exposes its search and account controls");
        auto* frame = input->parentItem();
        const auto compactWidth = frame->property("compactWidth").toDouble();
        const auto expandedWidth = frame->property("expandedWidth").toDouble();
        const auto accountLeft = account->mapToScene(QPointF()).x();
        const auto searchFollowsAccount = [&] {
            return qAbs(account->mapToScene(QPointF()).x() - accountLeft) < 0.5
                && qAbs(frame->mapToScene(QPointF()).x() - rightEdge(account) - 10) < 0.5;
        };
        QTest::mouseMove(pagesWindow, outsideSearch);
        check(expandedWidth > compactWidth && QTest::qWaitFor([&] { return frame->width() == compactWidth; }, 650)
                  && searchFollowsAccount(), "provider search rests compact to the right of its login entry");
        QTest::mouseMove(pagesWindow, centerOf(button));
        check(QTest::qWaitFor([&] { return frame->width() > compactWidth && frame->width() < expandedWidth; }, 250)
                  && searchFollowsAccount()
                  && QTest::qWaitFor([&] { return frame->width() == expandedWidth; }, 650) && searchFollowsAccount(),
              "hover expands search to the right of the fixed login entry");
        const auto accountTextAlpha = [&] { return accountLabel->property("color").value<QColor>().alpha(); };
        const auto accountTextIsAnimating = [&] {
            const int alpha = accountTextAlpha();
            return alpha > 214 && alpha < 255;
        };
        QTest::mouseMove(pagesWindow, centerOf(account));
        check(QTest::qWaitFor(accountTextIsAnimating, 170) && QTest::qWaitFor([&] { return accountTextAlpha() == 255; }, 350),
              "signed-out account text fades to its full brand color on hover");
        check(frame->width() == expandedWidth, "the login entry stays reachable when leaving the expanded search field");
        const auto inputPoint = input->mapToScene(QPointF(12, input->height() / 2)).toPoint();
        QTest::mouseMove(pagesWindow, inputPoint);
        check(QTest::qWaitFor(accountTextIsAnimating, 170) && QTest::qWaitFor([&] { return accountTextAlpha() == 214; }, 350),
              "signed-out account text fades back when hover leaves");
        QTest::mouseClick(pagesWindow, Qt::LeftButton, Qt::NoModifier, inputPoint);
        QTest::mouseMove(pagesWindow, outsideSearch);
        QTest::qWait(320);
        check(input->hasActiveFocus() && frame->width() == expandedWidth,
              "leaving with active text focus keeps the search box open");
        input->setFocus(false);
        check(QTest::qWaitFor([&] { return frame->width() == compactWidth; }, 650) && searchFollowsAccount(),
              "the search box collapses after hover and focus leave while the login entry stays anchored");
    };
    checkSearchMotion(searchInput, searchButton, find(cloudPage, "neteaseMusicAccountButton"), nickname);
    searchInput->setProperty("text", "  fixture  ");
    QTest::mouseClick(pagesWindow, Qt::LeftButton, Qt::NoModifier,
                      searchButton->mapToScene(QPointF(searchButton->width()/2, searchButton->height()/2)).toPoint());
    check(cloudList->property("currentPageIndex").toInt()==1 &&
              cloudList->property("listModel").value<QObject*>()==library.search(),
          "new search switches to search results at second tab");
    check(!neteaseLoginHint->isVisible(), "NetEase search results remain available without the sign-in hint");
    QMetaObject::invokeMethod(cloudList,"switchToPage",Q_ARG(QVariant,0));
    check(cloudList->property("listModel").value<QObject*>()==library.liked(),
          "first tab returns to liked model after search");
    check(QTest::qWaitFor([&] { return playlistRowsSettled(providerList); }, 800),
          "the NetEase liked model completes its first presentation");
    const auto clickProvider = [&](QQuickItem* tab) {
        QTest::mouseClick(pagesWindow, Qt::LeftButton, Qt::NoModifier,
            tab->mapToScene(QPointF(tab->width()/2,tab->height()/2)).toPoint());
        QCoreApplication::processEvents();
        check(QTest::qWaitFor([&] {
            return terminal->property("presentedProvider") == providerTabs->property("currentIndex") &&
                   terminal->property("presentationReady").toBool();
        }, 2000), "provider activation waits for asynchronous page and texture preparation");
        // isActive 的 callLater 在实际交接后提交，等待这次显式入场也完成。
        QTest::qWait(20);
        check(QTest::qWaitFor([&] {
            auto* page = terminal->property("presentedProvider").toInt() == 0
                ? cloudPage : find(qqLoader, "musicTerminalQQPage");
            auto* viewport = page ? find(page, "playlistListView") : nullptr;
            return terminal->property("presentationReady").toBool() && viewport && playlistRowsSettled(viewport);
        }, 1000),
              "provider activation finishes its deferred row entry fades");
    };
    const auto hasRowFadeRequest = [](const QSignalSpy& changes) {
        for (const auto& change : changes) {
            if (change.at(2).value<QList<int>>().contains(Oran7TrackListModel::NeedsAnimateInRole))
                return true;
        }
        return false;
    };
    clickProvider(qqTab);
    auto* terminalQQ=find(qqLoader,"musicTerminalQQPage");
    check(terminalQQ && terminalQQ->property("isActive").toBool() && !cloudPage->isVisible() &&
              !cloudPage->property("isActive").toBool(), "QQ tab activates only the QQ provider");
    check(QTest::qWaitFor([&]{ return pagesWindow->property("qqImplicitRefreshes").toInt()==1; },500),
          "first QQ activation requests its own favorites after the page is created");
    auto* terminalQQList=find(terminalQQ,"qqMusicPlaylist");
    check(terminalQQList->property("listModel").value<QObject*>()==library.qqLiked(),
          "terminal QQ page uses the independent QQ liked model");
    auto* terminalQQHint = find(terminalQQ, "qqMusicEmptyState");
    check(!neteaseLoginHint->isVisible() && QTest::qWaitFor([&] {
              return terminalQQHint->isVisible() && terminalQQHint->opacity() == 1;
          }, 800), "QQ signed-out hint completes its fade on provider entry");
    auto* qqSearchBar = find(terminalQQ, "qqMusicSearchTopBar");
    check(sharesSearchRow(qqSearchBar, terminalQQList), "the QQ search row aligns with the same tabs");
    auto* terminalQQSearch = find(terminalQQ, "qqMusicSearchField");
    auto* terminalQQSearchButton = find(terminalQQ, "qqMusicSearchButton");
    check(terminalQQSearchButton && terminalQQSearchButton->position() == searchButton->position(),
          "both providers place the search button at the same offset inside the search box");
    checkSearchMotion(terminalQQSearch, terminalQQSearchButton, find(terminalQQ, "qqMusicAccountButton"),
                      find(terminalQQ, "qqMusicAccountNickname"));
    auto* qqViewport = find(terminalQQList, "playlistListView");
    pagesWindow->setWidth(620);
    QTest::qWait(50);
    check(sharesSearchRow(qqSearchBar, terminalQQList), "the QQ search row keeps its gap at a narrow width");
    clickProvider(neteaseTab);
    check(!terminalQQHint->isVisible() && QTest::qWaitFor([&] {
              return neteaseLoginHint->isVisible() && neteaseLoginHint->opacity() == 1;
          }, 800), "NetEase signed-out hint completes its fade on provider entry");
    QTest::qWait(50);
    check(sharesSearchRow(searchBar, cloudList), "the NetEase search row keeps its gap at a narrow width");
    pagesWindow->setWidth(1000);
    QTest::qWait(50);
    clickProvider(qqTab);
    terminalQQSearch->setProperty("text","qq fixture");
    QMetaObject::invokeMethod(terminalQQList,"switchToPage",Q_ARG(QVariant,1));
    check(QTest::qWaitFor([&] { return playlistRowsSettled(qqViewport); }, 800),
          "the QQ search model completes its first presentation");
    clickProvider(neteaseTab);
    check(cloudPage->isVisible() && !terminalQQ->isVisible() &&
              cloudList->property("listModel").value<QObject*>()==library.liked(),
          "switching back restores the independent NetEase tab and model");
    check(providerList->opacity() == 1, "returning to NetEase retains its rendered viewport");
    const QSignalSpy viewportOpacityChanges(providerList, &QQuickItem::opacityChanged);
    const QSignalSpy likedRoleChanges(library.liked(), &QAbstractItemModel::dataChanged);
    library.replaceLikedTracks({songs[1], songs[3]});
    emit cloud.likedFetchFinished(library.liked()->count());
    QTest::qWait(350);
    const auto* refreshedRow = find(providerList, "playlistRow");
    check(viewportOpacityChanges.isEmpty() && !hasRowFadeRequest(likedRoleChanges) &&
              refreshedRow && refreshedRow->opacity() == 1,
          "favorites refreshed after page entry cannot restart the viewport or row fade");
    clickProvider(qqTab);
    check(find(qqLoader,"musicTerminalQQPage")==terminalQQ &&
              terminalQQList->property("listModel").value<QObject*>()==library.qqSearch() &&
              terminalQQSearch->property("text").toString()=="qq fixture",
          "switching services preserves the QQ instance, search input and selected list");
    check(qqViewport->opacity() == 1, "returning to QQ retains its rendered viewport");
    library.restoreIntegratedTracks({songs[0]});
    const QSignalSpy integratedRoleChanges(library.integrated(), &QAbstractItemModel::dataChanged);
    QMetaObject::invokeMethod(pagesWindow, "requestThenKeepTerminal");
    check(pagesWindow->property("currentPage").value<QQuickItem*>() == terminal && terminalQQ->isVisible(),
          "starting an uncached route leaves the previous page interactive");
    QMetaObject::invokeMethod(pagesWindow,"coverTerminal");
    check(QTest::qWaitFor([&] { return pagesWindow->property("currentPage").value<QQuickItem*>() != terminal; }, 2000)
              && pagesWindow->property("staleNavigationCallbacks").toInt() == 0,
          "the cancelled callback is discarded and a newer request can still activate the page");
    check(!terminalQQ->property("isActive").toBool(),"leaving the terminal deactivates the selected provider");
    auto* integratedPage=pagesWindow->property("currentPage").value<QQuickItem*>();
    check(integratedPage && integratedPage->property("__stack__").toString()=="IntegratedMusicStack" &&
              integratedPage->property("isActive").toBool(), "named navigation activates the requested music library");
    check(find(integratedPage, "playlistListView")->opacity() == 1 && !hasRowFadeRequest(integratedRoleChanges),
          "main stack entry uses delegate fades without changing viewport opacity or model animation roles");
    QMetaObject::invokeMethod(pagesWindow,"coverTerminal");
    QMetaObject::invokeMethod(pagesWindow,"tryUnknownRoute");
    check(pagesWindow->property("stackDepth").toInt()==2 &&
              pagesWindow->property("currentPage").value<QQuickItem*>()==integratedPage,
          "repeat and unknown routes keep the existing active page and stack depth");
    pagesWindow->setWidth(619);
    QTest::qWait(50);
    QMetaObject::invokeMethod(pagesWindow,"uncoverTerminal");
    check(pagesWindow->property("currentPage").value<QQuickItem*>() == integratedPage && integratedPage->isVisible(),
          "returning retains the outgoing page until cached-page frame preparation finishes");
    check(QTest::qWaitFor([&] { return pagesWindow->property("currentPage").value<QQuickItem*>() == terminal; }, 2000)
              && terminalQQ->property("isActive").toBool() && !integratedPage->isVisible() &&
              !integratedPage->property("isActive").toBool(), "returning deactivates the cached page and preserves the provider");
    check(qqViewport->opacity() == 1, "returning through the main stack retains the cached provider viewport");
    const auto returnedFrame = pagesWindow->grabWindow();
    const auto dpr = returnedFrame.devicePixelRatio();
    const auto returnedSlant = providerTabs->property("slant").toDouble();
    check(qAbs(rightEdge(neteaseTab) - qqTab->mapToScene(QPointF()).x() - returnedSlant) < 0.01,
          "the diagonal edges still meet after resizing and reopening the terminal");
    for (const auto fraction : {0.2, 0.5, 0.8}) {
        const auto join = qqTab->mapToScene(QPointF(returnedSlant * (1 - fraction), qqTab->height() * fraction));
        const auto pixel = (join * dpr).toPoint();
        for (int offset = -2; offset <= 2; ++offset) {
            const auto sample = pixel + QPoint(offset, 0);
            check(returnedFrame.valid(sample) && returnedFrame.pixelColor(sample).lightness() >= 100,
                  "the rendered join does not expose the dark page background");
        }
    }
    pagesWindow->setWidth(1000);
    QTest::qWait(50);
    QMetaObject::invokeMethod(pagesWindow,"coverTerminal");
    check(pagesWindow->property("currentPage").value<QQuickItem*>()==integratedPage,
          "reopening a popped route reuses the cached page instance");
    auto* networkMonitor = engine.singletonInstance<QObject*>(networkMonitorId);
    networkMonitor->setProperty("online", true);
    QMetaObject::invokeMethod(pagesWindow,"requestLogin");
    auto* neteaseLogin=cloudPage->findChild<QObject*>("neteaseMusicLoginPopup");
    check(neteaseLogin && neteaseLogin->property("visible").toBool() && cloudPage->isVisible() && !terminalQQ->isVisible(),
          "NetEase login route selects its provider before opening the popup");
    const auto loginIsFading = [](QObject* popup) {
        const auto opacity = popup->property("opacity").toDouble();
        return popup->property("visible").toBool() && opacity > 0.01 && opacity < 0.99;
    };
    check(QTest::qWaitFor([&] { return loginIsFading(neteaseLogin); }, 220) && QTest::qWaitFor([&] {
        return neteaseLogin->property("opened").toBool() && neteaseLogin->property("opacity").toDouble() == 1;
    }, 500), "the login popup fades in before becoming fully open");
    const auto loginFrame = pagesWindow->grabWindow();
    auto* loginContent = neteaseLogin->property("contentItem").value<QQuickItem*>();
    check(loginContent && !loginFrame.isNull(), "NetEase login renders its content on the overlay");
    auto* neteaseLoginStart = find(loginContent, "musicLoginStart");
    check(neteaseLoginStart && neteaseLoginStart->isVisible(), "NetEase login shows the shared browser button");
    const auto neteaseStartPosition = neteaseLoginStart->mapToItem(loginContent, QPointF());
    const QSizeF neteaseStartSize(neteaseLoginStart->width(), neteaseLoginStart->height());
    const auto surfacePoint = (loginContent->mapToScene(QPointF(24, 88)) * loginFrame.devicePixelRatio()).toPoint();
    check(loginFrame.pixelColor(surfacePoint) == QColor("#fff5ef"),
          "the warm popup surface remains opaque without GPU shadow support");
    loginFrame.save(QStringLiteral(ORAN7_TEST_ARTIFACT_DIR) + "/netease-login-popup.png");
    auto* neteaseClose = find(pagesWindow->contentItem(), "neteaseMusicLoginClose");
    check(neteaseClose && neteaseClose->isVisible(), "NetEase popup close control is visible");
    auto* closeBackground = neteaseClose->property("background").value<QQuickItem*>();
    QTest::mouseMove(pagesWindow, centerOf(neteaseClose));
    check(closeBackground && neteaseClose->property("hovered").toBool()
        && closeBackground->property("color").value<QColor>() == neteaseLogin->property("closeHoverColor").value<QColor>(),
        "popup close hover shows the final tint immediately without an intermediate animation");
    QTest::mouseClick(pagesWindow, Qt::LeftButton, Qt::NoModifier, centerOf(neteaseClose));
    check(QTest::qWaitFor([&] { return loginIsFading(neteaseLogin); }, 170) && QTest::qWaitFor([&] {
        return !neteaseLogin->property("visible").toBool();
    }, 500), "the close control fades the NetEase login popup out before hiding it");
    auto* loginFromFavorites = find(neteaseLoginHint, "neteaseMusicEmptyLogin");
    check(loginFromFavorites && loginFromFavorites->isVisible(), "the favorites hint restores its login action");
    QTest::mouseClick(pagesWindow, Qt::LeftButton, Qt::NoModifier, centerOf(loginFromFavorites));
    check(neteaseLogin->property("visible").toBool(), "the favorites hint opens the existing NetEase account popup");
    QMetaObject::invokeMethod(neteaseLogin, "close");
    check(QTest::qWaitFor([&] { return !neteaseLogin->property("visible").toBool(); }, 500), "the account popup closes normally");
    networkMonitor->setProperty("online", false);
    clickProvider(qqTab);
    // 加载真实导航栏，验证选中/悬停双滑块独立移动、快速改目标与折叠布局。
    const auto navigationFolder=QUrl::fromLocalFile(QStringLiteral(APP_ROOT)+"/src/qml/LeftPage").toString();
    auto navigationSource=QString(R"(
import QtQuick
import "%1"
Window {
    width:360;height:650;visible:true;color:"#20262e"
    property int integratedPageRequests: 0
    property int musicTerminalRequests: 0
    property string currentStackName: "VideoPlayerStack"
    function focusNavigation(name) { currentStackName = name }
    LeftPage {
        width:simpleMode ? simpleModeWidth : defaultWidth;height:parent.height;color:"transparent"
        activeStackName: currentStackName
        onStackRequested: function(name) {
            if (name === "IntegratedMusicStack") integratedPageRequests++
            if (name === "MusicTerminalStack") musicTerminalRequests++
            currentStackName = name
        }
    }
})").arg(navigationFolder);
    engine.loadData(navigationSource.toUtf8(),QUrl("qrc:/NavigationFixture.qml"));
    check(engine.rootObjects().size()==3,"production navigation loads in an isolated window");
    auto* navigationWindow=qobject_cast<QQuickWindow*>(engine.rootObjects().last());
    auto* navigation=find(navigationWindow->contentItem(),"__CaptionBar__");
    auto* settings = engine.singletonInstance<QObject*>(settingsId);
    auto* settingsIcon = find(navigation, "oran7MainUiSetting_openImage");
    check(settings && settingsIcon, "the navigation settings icon can access the registered singleton");
    QSignalSpy settingsRequests(settings, SIGNAL(callOpenSettingWindow()));
    QTest::mouseClick(navigationWindow, Qt::LeftButton, Qt::NoModifier,
        settingsIcon->mapToScene(QPointF(settingsIcon->width() / 2, settingsIcon->height() / 2)).toPoint());
    check(settingsRequests.count() == 1, "clicking the settings icon emits the existing window toggle signal");
    auto* highlight=find(navigation,"navigationSelectedHighlight");
    auto* hoverHighlight=find(navigation,"navigationHoverHighlight");
    auto* firstNavigation=find(navigation,"navigationItem0");
    auto* localNavigation=find(navigation,"navigationItem4");
    auto* searchNavigation=find(navigation,"navigationItem5");
    QTest::mouseMove(navigationWindow,QPoint(300,600));
    QTest::qWait(400);
    const auto navigationY=[&](QQuickItem* item) { return item->mapToItem(navigation,QPointF()).y(); };
    check(highlight && hoverHighlight && highlight!=hoverHighlight &&
              qAbs(highlight->y()-navigationY(firstNavigation))<0.5 && hoverHighlight->opacity()<0.01 &&
              highlight->property("accentColor").value<QColor>().lightnessF()<
                  hoverHighlight->property("accentColor").value<QColor>().lightnessF(),
          "independent selected slider is darker and hover slider starts hidden");
    const auto localCenter=localNavigation->mapToScene(QPointF(80,21)).toPoint();
    QTest::mouseMove(navigationWindow,localCenter);
    QTest::qWait(80);
    check(hoverHighlight->y()>navigationY(firstNavigation) && hoverHighlight->y()<navigationY(localNavigation) &&
              hoverHighlight->opacity()>0 && qAbs(highlight->y()-navigationY(firstNavigation))<0.5 &&
              navigation->property("itemSelected_index").toInt()==0,
          "hover slider animates across groups while the selected slider stays on the current page");
    QTest::mouseMove(navigationWindow,searchNavigation->mapToScene(QPointF(80,21)).toPoint());
    QTest::qWait(400);
    check(qAbs(hoverHighlight->y()-navigationY(searchNavigation))<0.5 &&
              hoverHighlight==find(navigation,"navigationHoverHighlight") &&
              qAbs(highlight->y()-navigationY(firstNavigation))<0.5,
          "rapid hover retargets only the shared hover slider");
    navigationWindow->grabWindow().save(QStringLiteral(ORAN7_TEST_ARTIFACT_DIR)+"/navigation-two-sliders.png");
    QTest::mouseMove(navigationWindow,QPoint(300,600));
    QTest::qWait(400);
    check(navigation->property("itemHovered_index").toInt()==-1 &&
              qAbs(highlight->y()-navigationY(firstNavigation))<0.5 && hoverHighlight->opacity()<0.01 &&
              qAbs(hoverHighlight->y()-navigationY(searchNavigation))<0.5,
          "leaving navigation fades hover at its last position without moving selection");
    QTest::mouseMove(navigationWindow,localCenter);
    QTest::mouseClick(navigationWindow,Qt::LeftButton,Qt::NoModifier,localCenter);
    QTest::qWait(400);
    check(navigationWindow->property("integratedPageRequests").toInt()==1 &&
              navigation->property("itemSelected_index").toInt()==4 &&
              qAbs(highlight->y()-navigationY(localNavigation))<0.5 && hoverHighlight->opacity()<0.01,
          "click moves selected slider and suppresses overlapping hover without changing the page command");
    QTest::mouseMove(navigationWindow,QPoint(300,600));
    const auto terminalStackName = terminal->property("__stack__");
    check(terminalStackName.toString()=="MusicTerminalStack" &&
              QMetaObject::invokeMethod(navigationWindow,"focusNavigation",Q_ARG(QVariant,terminalStackName)),
          "external stack state reaches production navigation");
    QTest::qWait(400);
    check(navigation->property("itemSelected_index").toInt()==5 &&
              qAbs(highlight->y()-navigationY(searchNavigation))<0.5,
          "page changes outside navigation also move the selected slider");
    navigationWindow->grabWindow().save(QStringLiteral(ORAN7_TEST_ARTIFACT_DIR)+"/navigation-expanded.png");
    navigation->setProperty("simpleMode",true);
    QTest::qWait(400);
    check(qAbs(highlight->width()-42)<0.5 &&
              qAbs(highlight->x()-searchNavigation->mapToItem(navigation,QPointF()).x())<0.5 &&
              qAbs(highlight->y()-navigationY(searchNavigation))<0.5,
          "compact icon mode keeps the selected slider aligned during width changes");
    QTest::mouseMove(navigationWindow,firstNavigation->mapToScene(QPointF(21,21)).toPoint());
    QTest::qWait(400);
    check(navigation->property("itemHovered_index").toInt()==0 &&
              qAbs(hoverHighlight->width()-42)<0.5 &&
              qAbs(hoverHighlight->y()-navigationY(firstNavigation))<0.5 &&
              qAbs(highlight->y()-navigationY(searchNavigation))<0.5,
          "compact navigation independently aligns both hover and selected sliders");
    navigationWindow->hide();
    QTest::qWait(220);
    check(navigation->property("itemHovered_index").toInt()==-1 &&
              navigation->property("itemSelected_index").toInt()==5 && hoverHighlight->opacity()<0.01,
          "hiding navigation clears transient hover and preserves page selection");
    library.replaceRecommendations({songs[3],songs[7]});
    state.selectTrack(*Oran7Track::fromVariantMap(songs[7].toMap()));
    auto* drawer = find(pagesWindow->contentItem(), "recommendationDrawer");
    auto* queueButton = find(pagesWindow->contentItem(), "recommendationQueueButton");
    check(drawer && queueButton && !drawer->isVisible() && !find(cloudList, "playlistTabLabel2"),
          "the queue starts closed and is no longer a NetEase playlist tab");
    auto* drawerPanel = find(drawer, "recommendationDrawerPanel");
    auto* drawerPlaylist = find(drawer, "recommendationDrawerPlaylist");
    check(drawerPanel && drawerPlaylist && drawerPlaylist->property("listModel").value<QObject*>()==library.recommendations(),
          "the drawer borrows the production recommendation queue model");
    const auto clickQueueButton = [&] {
        QTest::mouseClick(pagesWindow, Qt::LeftButton, Qt::NoModifier,
            queueButton->mapToScene(QPointF(queueButton->width() / 2, queueButton->height() / 2)).toPoint());
    };
    // Animator 的中间位置只在场景图生效，GUI 属性在结束时才提交。
    const auto drawerInMotion = [&] { return drawer->property("transitioning").toBool(); };
    clickQueueButton();
    check(drawer->property("opened").toBool() && QTest::qWaitFor(drawerInMotion, 250) &&
              QTest::qWaitFor([&] { return drawerPanel->x() == 0; }, 600),
          "the bottom right button slides the queue in from the right");
    QTest::mouseClick(pagesWindow, Qt::LeftButton, Qt::NoModifier,
                      centerOf(find(drawer, "recommendationDrawerTab1")));
    check(QTest::qWaitFor([&] { return drawerPlaylist->property("curSelectingIndex").toInt() == 1; }),
          "the drawer highlights playback through the shared playlist view");
    clickQueueButton();
    check(!drawer->property("opened").toBool() && QTest::qWaitFor(drawerInMotion, 250) &&
              QTest::qWaitFor([&] { return !drawer->isVisible() && drawerPanel->x() == drawerPanel->width(); }, 600),
          "the same button slides the panel back to the right");
    emit queue.recommendationActivated();
    check(QTest::qWaitFor([&] { return drawerPanel->x() == 0; }, 600) && terminalQQ->isVisible() &&
              pagesWindow->property("currentPage").value<QQuickItem*>()==terminal &&
              cloudList->property("listModel").value<QObject*>()==library.liked(),
          "activating a recommendation opens the drawer without replacing the current provider or model");
    pagesWindow->grabWindow().save(QStringLiteral(ORAN7_TEST_ARTIFACT_DIR)+"/recommendation-drawer.png");
    pagesWindow->setProperty("recommendationDrawerAvailable", false);
    check(QTest::qWaitFor([&] { return !drawer->isVisible(); }, 600) && !queueButton->isVisible(),
          "leaving the music area closes the drawer and hides the button");
    const auto choiceSource=QString(R"(
import QtQuick
import Client 1.0
import "%1"
Window { width:500;height:500;visible:true;color:"#20262e"
    Oran7RecommendationButton { x:340;y:450;queue:Client.musicQueue;mode:Client.playback.mode }
})").arg(folder);
    engine.loadData(choiceSource.toUtf8(),QUrl("qrc:/RecommendationFixture.qml"));
    check(engine.rootObjects().size()==4,"production recommendation selector loads outside settings GUI");
    auto* choiceWindow=qobject_cast<QQuickWindow*>(engine.rootObjects().last());
    auto* choice=find(choiceWindow->contentItem(),"recommendationButton");
    QTest::mouseClick(choiceWindow,Qt::LeftButton,Qt::NoModifier,QPoint(380,466));
    QTest::qWait(260);
    auto* menu=choice->findChild<QObject*>("recommendationPopup");
    auto* fmOption=find(choiceWindow->contentItem(),"recommendationOption4");
    check(menu && menu->property("visible").toBool() && fmOption,"recommendation menu opens with a personal FM option");
    choiceWindow->grabWindow().save(QStringLiteral(ORAN7_TEST_ARTIFACT_DIR)+"/recommendation-menu.png");
    QTest::mouseClick(choiceWindow,Qt::LeftButton,Qt::NoModifier,fmOption->mapToScene(QPointF(70,25)).toPoint());
    QTest::qWait(30);
    check(menu->property("visible").toBool() && !queue.recommendationError().isEmpty(),
          "unauthenticated recommendation shows feedback without changing mode or closing menu");
    QTest::keyClick(choiceWindow,Qt::Key_Escape);
    QTest::qWait(160);
    check(!menu->property("visible").toBool(),"recommendation menu respects Escape dismissal");
    // QQ 页面先接通界面；空服务不得触发网易云请求或伪造账号/曲库。
    const auto neteaseSearchBeforeQQ=library.search()->serializedTracks();
    const auto neteaseLikedBeforeQQ=library.liked()->serializedTracks();
    const auto qqSource=QString(R"(
import QtQuick
import "%1"
import "%2"
Window {
    width:1000;height:680;visible:true;color:"#303038"
    property int searchRequests: 0
    property int loginRequests: 0
    property string lastQuery: ""
    readonly property var activeAccountPopup: BasicConfig.activeMusicAccountPopup
    Rectangle { objectName: "qqFixtureBackdrop"; anchors.fill: parent; color: "#303038" }
    QtObject {
        id: qqAccountFixture; objectName:"qqAccountFixture"
        property bool loggedIn: false
        property bool loginBusy: false
        property string userName: ""
        property string statusText: ""
        property int starts: 0
        property int cancels: 0
        property int logouts: 0
        function startLogin() { starts++; loginBusy=true }
        function cancelLogin() { cancels++; loginBusy=false }
        function logout() { logouts++; loggedIn=false }
    }
    QtObject {
        id: qqMusicBackendFixture; objectName:"qqMusicBackendFixture"
        property bool searchBusy: false
        property bool likedBusy: false
        property bool likedLoaded: true
        property string errorMessage: ""
        property int searches: 0
        property int refreshes: 0
        property int likes: 0
        function search(keywords) { searches++ }
        function fetchLiked(force) { refreshes++ }
        function toggleLike(track) { likes++ }
    }
    Oran7QQMusicStack {
        objectName:"qqMusicPage"; anchors.fill:parent
        onSearchRequested: function(keywords) { searchRequests++; lastQuery=keywords }
        onLoginRequested: loginRequests++
    }
})").arg(pages,basicFolder);
    engine.loadData(qqSource.toUtf8(),QUrl("qrc:/QQMusicUiFixture.qml"));
    check(engine.rootObjects().size()==5,"QQ music page loads without a QQ backend or extra QML module");
    auto* qqWindow=qobject_cast<QQuickWindow*>(engine.rootObjects().last());
    auto* qqPage=find(qqWindow->contentItem(),"qqMusicPage");
    auto* qqList=find(qqPage,"qqMusicPlaylist");
    auto* qqSearch=find(qqPage,"qqMusicSearchField");
    auto* qqAccount=find(qqPage,"qqMusicAccountButton");
    auto* qqPopup=qqPage->findChild<QObject*>("qqMusicLoginPopup");
    QTest::qWait(180);
    check(qqList && qqSearch && qqAccount && qqPopup
        && !qqList->property("listModel").value<QObject*>()
        && qqList->property("currentPageIndex").toInt()==0,
        "QQ page starts on its own empty liked tab without borrowing NetEase data");
    auto* qqEmptyCard = find(qqPage, "qqMusicEmptyState");
    auto* qqEmptyBlur = find(qqPage, "qqMusicEmptyStateBlur");
    auto* qqBackdrop = find(qqWindow->contentItem(), "qqFixtureBackdrop");
    check(qqEmptyCard && qqEmptyBlur && qqBackdrop && qqEmptyCard->isVisible()
        && qqEmptyCard->width() > qqEmptyCard->height() * 1.5, "QQ empty state opens as a landscape card");
    qqList->setProperty("blurSource", QVariant::fromValue(qqBackdrop));
    auto* qqBlurSlice = qqEmptyBlur->property("item").value<QQuickItem*>();
    auto* qqBlurTexture = qqList->property("backdropBlurTexture").value<QQuickItem*>();
    const auto qqBlurMatchesCard = [&] {
        return qqBlurSlice->property("source").value<QQuickItem*>() == qqBlurTexture
            && QLineF(qqBlurSlice->property("sourcePosition").toPointF(), qqEmptyCard->mapToItem(qqBackdrop, QPointF())).length() < 0.1;
    };
    check(qqBlurSlice && qqBlurTexture && !qqList->property("playlistBlurTexture").value<QQuickItem*>()
        && qqBlurMatchesCard(), "the card samples the playlist backdrop while row blur remains optional");
    colors.insert("rowBlurEnabled", true);
    theme.insert("Oran7MusicPlaylistView", colors);
    check(qqList->property("playlistBlurTexture").value<QQuickItem*>() == qqBlurTexture,
          "the card and playlist rows use the same blur texture when enabled together");
    colors.remove("rowBlurEnabled");
    theme.insert("Oran7MusicPlaylistView", colors);
    qqWindow->grabWindow().save(QStringLiteral(ORAN7_TEST_ARTIFACT_DIR) + "/qq-music-empty-card.png");
    const auto cardHeight = qqEmptyCard->height();
    // 400px 高仍能完整容纳204px卡片；使用真正受限的视口验证压缩，而非要求正常布局强行缩小。
    qqWindow->resize(620, 300);
    QCoreApplication::processEvents();
    const bool compactCardReady = QTest::qWaitFor([&] { return qqEmptyCard->height() < cardHeight &&
        qqEmptyCard->width() > qqEmptyCard->height() && qqBlurMatchesCard(); }, 1000);
    if (!compactCardReady) {
        const auto sampled = qqBlurSlice->property("sourcePosition").toPointF();
        const auto actual = qqEmptyCard->mapToItem(qqBackdrop, QPointF());
        std::fprintf(stderr, "QQ_CARD_RESIZE: oldHeight=%g size=%gx%g sample=%g,%g actual=%g,%g sameTexture=%d\n",
            cardHeight, qqEmptyCard->width(), qqEmptyCard->height(), sampled.x(), sampled.y(), actual.x(), actual.y(),
            qqBlurSlice->property("source").value<QQuickItem*>() == qqBlurTexture);
    }
    check(compactCardReady,
        "the landscape card fits and resamples the aligned backdrop in a shorter viewport");
    qqWindow->resize(1000, 680);
    QTest::qWait(50);
    check(!find(qqPage,"qqMusicRefreshButton")->isEnabled(),"unconnected service cannot submit a refresh");
    qqSearch->setProperty("text",QString::fromUtf8("  测试歌曲  "));
    QMetaObject::invokeMethod(qqPage,"submitSearch");
    check(qqList->property("currentPageIndex").toInt()==1
        && qqWindow->property("searchRequests").toInt()==0
        && !qqPage->property("_feedback").toString().isEmpty(),
        "search switches tabs and gives honest feedback while the service is disconnected");
    qqPage->setProperty("serviceConnected",true);
    QMetaObject::invokeMethod(qqPage,"submitSearch");
    check(qqWindow->property("searchRequests").toInt()==1
        && qqWindow->property("lastQuery").toString()==QString::fromUtf8("测试歌曲"),
        "connected UI emits a trimmed search intent through its own boundary");
    qqPage->setProperty("searchBusy",true);
    QMetaObject::invokeMethod(qqPage,"submitSearch");
    check(qqWindow->property("searchRequests").toInt()==1,"busy search ignores duplicate submission");
    qqPage->setProperty("searchBusy",false);
    qqPage->setProperty("serviceConnected",false);
    qqWindow->grabWindow().save(QStringLiteral(ORAN7_TEST_ARTIFACT_DIR)+"/qq-music-page.png");
    networkMonitor->setProperty("online", true);
    QTest::mouseClick(qqWindow,Qt::LeftButton,Qt::NoModifier,qqAccount->mapToScene(QPointF(20,19)).toPoint());
    check(QTest::qWaitFor([&] { return loginIsFading(qqPopup); }, 220) && QTest::qWaitFor([&] {
        return qqPopup->property("opened").toBool() && qqPopup->property("opacity").toDouble() == 1;
    }, 500), "QQ login uses the shared fade-in transition");
    auto* qqLoginStart=find(qqWindow->contentItem(),"musicLoginStart");
    check(qqPopup->property("visible").toBool() && qqLoginStart && !qqLoginStart->isEnabled()
        && qqWindow->property("activeAccountPopup").value<QObject*>()==qqPopup
        && qqWindow->property("loginRequests").toInt()==0,
        "account button opens official-scan instructions without pretending login is available");
    auto* qqLoginContent = qqPopup->property("contentItem").value<QQuickItem*>();
    auto* qqLoginTitle = find(qqLoginContent, "musicLoginTitle");
    check(qqLoginTitle && qqLoginTitle->property("text").toString() == QStringLiteral("QQ 音乐登录")
        && QSizeF(qqLoginStart->width(), qqLoginStart->height()) == neteaseStartSize
        && QLineF(qqLoginStart->mapToItem(qqLoginContent, QPointF()), neteaseStartPosition).length() < 1,
        "QQ and NetEase use the same primary-action layout with provider-specific copy");
    auto* offlineLogin = find(qqLoginContent, "musicLoginOffline");
    networkMonitor->setProperty("online", false);
    check(offlineLogin && offlineLogin->isVisible() && !qqLoginStart->isVisible(),
          "QQ login switches to the shared offline state");
    networkMonitor->setProperty("online", true);
    auto* qqAccountFixture=qqWindow->findChild<QObject*>("qqAccountFixture");
    check(qqAccountFixture,"independent QQ account fixture exists");
    qqPage->setProperty("accountSession",QVariant::fromValue(qqAccountFixture));
    const auto qqLoginFrame = qqWindow->grabWindow();
    check(qqLoginContent && !qqLoginFrame.isNull(), "QQ login renders its content on the overlay");
    const auto qqSurfacePoint = (qqLoginContent->mapToScene(QPointF(24, 12)) * qqLoginFrame.devicePixelRatio()).toPoint();
    check(qqLoginFrame.pixelColor(qqSurfacePoint) == QColor("#f5faf6"), "QQ login uses its own pale green popup surface");
    const auto loginGradientAt = [&](qreal fraction) {
        const QPointF point(qqLoginStart->width() * fraction, qqLoginStart->height() / 2);
        return qqLoginFrame.pixelColor((qqLoginStart->mapToScene(point) * qqLoginFrame.devicePixelRatio()).toPoint());
    };
    const auto greenStart = loginGradientAt(0.1);
    const auto greenEnd = loginGradientAt(0.9);
    check(greenStart != greenEnd && greenStart.green() > qMax(greenStart.red(), greenStart.blue())
        && greenEnd.green() > qMax(greenEnd.red(), greenEnd.blue())
        && greenStart.green() >= 185 && greenEnd.green() >= 185,
        "QQ login paints a bright green gradient close to its brand icon");
    qqLoginFrame.save(QStringLiteral(ORAN7_TEST_ARTIFACT_DIR)+"/qq-music-login.png");
    QTest::mouseClick(qqWindow,Qt::LeftButton,Qt::NoModifier,qqLoginStart->mapToScene(QPointF(40,20)).toPoint());
    check(qqWindow->property("loginRequests").toInt()==1 && qqAccountFixture->property("starts").toInt()==1
        && qqPage->property("loginBusy").toBool(),"login click reaches injected QQ backend and reflects busy state");
    auto* qqLoginCancel = find(qqLoginContent, "musicLoginCancel");
    check(qqLoginCancel && qqLoginCancel->isVisible() && !qqLoginStart->isVisible(),
          "QQ login switches from the primary button to the shared progress and cancel state");
    QTest::keyClick(qqWindow,Qt::Key_Escape);
    check(QTest::qWaitFor([&] { return loginIsFading(qqPopup); }, 170) && QTest::qWaitFor([&] {
        return !qqPopup->property("visible").toBool();
    }, 500)
        && !qqWindow->property("activeAccountPopup").value<QObject*>()
        && qqAccountFixture->property("cancels").toInt()==1 && !qqPage->property("loginBusy").toBool(),
        "QQ login popup closes on Escape, releases its borrowed handle and cancels backend login");
    qqAccountFixture->setProperty("userName",QString::fromUtf8("QQ 测试用户"));
    qqAccountFixture->setProperty("loggedIn",true);
    auto* qqNickname = find(qqAccount, "qqMusicAccountNickname");
    check(qqPage->property("loggedIn").toBool()
        && qqNickname && qqNickname->property("text").toString().startsWith(QStringLiteral("QQ 测试用户"))
        && qqNickname->property("font").value<QFont>() == nickname->property("font").value<QFont>(),
        "QQ backend account notifications update a nickname styled identically to NetEase");
    QMetaObject::invokeMethod(qqPopup,"open"); QTest::qWait(280);
    auto* qqLoginLogout = find(qqLoginContent, "musicLoginLogout");
    check(qqLoginLogout && qqLoginLogout->isVisible() && !qqLoginStart->isVisible(),
          "QQ login uses the shared signed-in view and its separate logout button");
    QTest::mouseClick(qqWindow,Qt::LeftButton,Qt::NoModifier,centerOf(qqLoginLogout));
    check(qqAccountFixture->property("logouts").toInt()==1 && !qqPage->property("loggedIn").toBool(),
        "QQ account logout button reaches its own backend");
    auto* qqClose = find(qqWindow->contentItem(), "qqMusicLoginClose");
    check(qqClose && qqClose->isVisible(), "QQ login exposes the shared close button above the body");
    QTest::mouseClick(qqWindow, Qt::LeftButton, Qt::NoModifier, centerOf(qqClose));
    check(QTest::qWaitFor([&] { return !qqPopup->property("visible").toBool(); }, 500),
          "the shared close button dismisses QQ login");
    qqWindow->setWidth(420);
    QTest::qWait(50);
    check(qqSearch->width()>60 && qqAccount->width()>=40
        && qqAccount->mapToScene(QPointF(qqAccount->width(),0)).x()<=qqWindow->width(),
        "QQ search and compact login control stay inside a narrow page");
    qqWindow->grabWindow().save(QStringLiteral(ORAN7_TEST_ARTIFACT_DIR)+"/qq-music-narrow.png");
    Oran7TrackListModel qqFixtureLiked,qqFixtureSearch;
    qqFixtureSearch.replaceTracks({QVariantMap{{"path","qqmusic://song/fixture"},{"title","fixture"}}});
    qqPage->setProperty("likedModel",QVariant::fromValue(&qqFixtureLiked));
    qqPage->setProperty("searchModel",QVariant::fromValue(&qqFixtureSearch));
    QTest::qWait(50);
    check(qqList->property("listModel").value<QObject*>()==&qqFixtureSearch,
        "late-injected QQ search model updates the active tab");
    check(!qqEmptyCard->isVisible() && !qqList->property("backdropBlurTexture").value<QQuickItem*>(),
          "populating QQ search releases the blur that was requested by the empty state alone");
    QMetaObject::invokeMethod(qqList,"switchToPage",Q_ARG(QVariant,0));
    check(qqList->property("listModel").value<QObject*>()==&qqFixtureLiked
        && library.search()->serializedTracks()==neteaseSearchBeforeQQ
        && library.liked()->serializedTracks()==neteaseLikedBeforeQQ,
        "switching QQ tabs keeps independent source bindings and preserves NetEase models");
    navigationWindow->show();
    check(!find(navigation,"navigationItem6"),"provider pages share one entry in the sidebar");
    QTest::mouseClick(navigationWindow,Qt::LeftButton,Qt::NoModifier,
        searchNavigation->mapToScene(QPointF(21,21)).toPoint());
    QTest::qWait(400);
    check(navigationWindow->property("musicTerminalRequests").toInt()==1
        && navigation->property("itemSelected_index").toInt()==5,
        "shared sidebar entry opens the terminal and keeps the selected slider aligned");
    auto* qqBackendFixture=qqWindow->findChild<QObject*>("qqMusicBackendFixture");
    qqPage->setProperty("musicService",QVariant::fromValue(qqBackendFixture));
    qqPage->setProperty("serviceConnected",true);
    QMetaObject::invokeMethod(qqPage,"submitSearch");
    QMetaObject::invokeMethod(qqPage,"likedRefreshRequested");
    check(qqBackendFixture->property("searches").toInt()==1 && qqBackendFixture->property("refreshes").toInt()==1,
        "QQ page search and refresh intents reach its independent injected business service");
    library.qqSearch()->replaceTracks({QVariantMap{{"path","qqmusic://song/fixture"},{"title","QQ fixture"},
        {"provider","qqmusic"},{"providerId","fixture"},{"nativeId","17"}}});
    QMetaObject::invokeMethod(qqPage,"trackPlayRequested",Q_ARG(QVariant,QVariant::fromValue(library.qqSearch())),Q_ARG(int,0));
    check(state.currentTrack().provider=="qqmusic" && state.currentTrack().providerId=="fixture" && queue.owner()=="qqmusic",
        "QQ page playback intent uses the shared music queue with independent provider identity");
    QMetaObject::invokeMethod(qqPage,"trackLikeRequested",Q_ARG(QVariant,library.qqSearch()->get(0)));
    check(qqBackendFixture->property("likes").toInt()==1,"QQ page favorite intent reaches QQ service");
    // 页面应先于被借用的模型释放。
    qqPage->setProperty("likedModel",QVariant::fromValue<QObject*>(nullptr));
    qqPage->setProperty("searchModel",QVariant::fromValue<QObject*>(nullptr));
    library.replaceSearchResults(songs);
    checkSearchModelSwitch();
    colors.insert("rowBlurEnabled", true);
    theme.insert("Oran7MusicPlaylistView", colors);
    check(QTest::qWaitFor([&] { return find(list, "playlistRowBlur") != nullptr; }, 500),
          "the exit fixture has a populated playlist");
    auto* exitingRowBlur = find(list, "playlistRowBlur");
    check(QTest::qWaitFor([&] {
              return exitingRowBlur && exitingRowBlur->property("item").value<QQuickItem*>() &&
                  root->property("playlistBlurTexture").value<QQuickItem*>();
          }, 1500),
          "shutting down with a live shared blur and row sampler");
    QTimer::singleShot(0, &app, &QCoreApplication::quit);
    app.exec();
    check(!root->property("playlistBlurTexture").value<QQuickItem*>() &&
              !exitingRowBlur->property("item").value<QQuickItem*>(),
          "aboutToQuit unloads the texture and row sampler before engine teardown");
    check(warnings.isEmpty(),"no undefined roles/anchors/binding loops");
    std::printf("PASS: %d production QML checks\n",count);
}
#include "qml.moc"
