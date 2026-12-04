#include "Oran7CloudMusicService.h"
#include "Oran7PlaybackViewModel.h"
#include "Oran7TrackLibrary.h"
#include "Oran7PlaybackState.h"
#include "Oran7Async.h"
#include <QCoreApplication>
#include <QTest>
#include <QSemaphore>
#include <QTimer>
#include <algorithm>
#include <cstdio>
#include <cstdlib>

static int count = 0;
static void check(bool ok, const char* name) { if (!ok) { std::fprintf(stderr,"FAIL: %s\n",name); std::fflush(stderr); std::_Exit(1); } ++count; }
template<class F> static void until(F condition) { QElapsedTimer t; t.start(); while(!condition() && t.elapsed()<4000) QTest::qWait(5); check(condition(),"async completion"); }
static QVariantMap song(qint64 id) { return {{"songId",id},{"title",QString::number(id)},{"path",QString()},{"timesize","123"}}; }
static void checkRoamFiltering() {
    {
        Oran7TrackLibrary large; Oran7PlaybackState state;
        QVariantList likes;
        for (int id=1; id<=10000; ++id) likes.append(song(id));
        auto batchGate=std::make_shared<QSemaphore>();
        auto batchMode=std::make_shared<std::atomic_int>(0);
        auto batches=std::make_shared<std::atomic_int>(0);
        Oran7CloudMusicService service(large, {
            [] { return QVariantMap{{"isLoggedIn",true},{"cookie","fixture-large"}}; },
            [likes,batchGate,batchMode,batches](const QString& operation,const QVariantMap&) -> QVariant {
                if (operation=="fetchLikedSongs") return QVariantMap{{"playlistId",88},{"songs",likes}};
                ++*batches; if (!batchGate->tryAcquire(1, 1500)) return {};
                if (*batchMode==1) return QVariantList{song(1),song(10000)};
                if (*batchMode==2) return QVariantList{song(1),song(qint64(1)<<40),song(10000)};
                return QVariantList{song(50001),song(1),song(50002),song(50003)};
            }, [](qint64){}, [](qint64,bool){} });
        Oran7PlaybackViewModel roam(large,state,service);
        QVariantMap current; int emitted=0,ended=0;
        QObject::connect(&roam,&Oran7PlaybackViewModel::trackRequested,[&](const QVariantMap& fields,bool) {
            current=fields; ++emitted; state.selectTrack(*Oran7Track::fromVariantMap(fields));
        });
        QObject::connect(&roam,&Oran7PlaybackViewModel::stopRequested,[&]{++ended;});
        check(service.fetchLiked(),"large liked snapshot requested");
        until([&]{return service.likedLoaded();});
        check(large.liked()->count()==10000 && large.isLiked(10000) && !large.isLiked(qint64(1)<<40),
              "large liked model exposes hashed 64-bit membership without a duplicate cache");
        check(!roam.roamFilterLiked(),"default strategy preserves existing recommendation behavior");
        large.replaceSearchResults({song(1)}); roam.activate(large.search(),0); state.setMode(3);
        roam.advance(1); batchGate->release(); until([&]{return current.value("songId").toLongLong()==50001;});
        const int playing=emitted;
        roam.setRoamFilterLiked(true);
        large.addLikedTrack(song(50001));
        check(emitted==playing,"enabling filter and liking current song never interrupts playback");
        roam.advance(1);
        check(current.value("songId").toLongLong()==50002,"strategy removes liked songs already in pending cache");
        large.addLikedTrack(song(50003));
        *batchMode=1;
        roam.advance(1); batchGate->release(3);
        until([&]{return ended==1;});
        check(*batches==4 && current.value("songId").toLongLong()==50002,
              "liked changes prune pending cache and three fully rejected batches stop bounded refill");
        const int exhausted=batches->load(); roam.advance(1); QTest::qWait(30);
        check(*batches==exhausted,"exhausted filter cannot create an unbounded recommendation retry loop");
        roam.setRoamFilterLiked(false); *batchMode=0;
        roam.advance(1); batchGate->release(); until([&]{return emitted>playing+1;});
        check(current.value("songId").toLongLong()==1,"disabling the liked filter accepts a liked song while avoiding queued duplicates");
        roam.cancel(); roam.setRoamFilterLiked(true); *batchMode=2;
        // 取消是协作式；同时释放仍可能运行的旧预取与新请求，旧结果必须被代际丢弃。
        roam.advance(1); batchGate->release(2);
        until([&]{return current.value("songId").toLongLong()==(qint64(1)<<40);});
        check(!large.isLiked(current.value("songId").toLongLong()),"new batches are filtered while preserving 64-bit song IDs");
        roam.shutdown(); service.shutdown(); batchGate->release(10); Oran7Async::waitForDone();
    }
}
static void checkRoamLikedReadiness() {
    for (const bool fail : {false, true}) {
        Oran7TrackLibrary tracks; Oran7PlaybackState state;
        auto gate = std::make_shared<QSemaphore>();
        auto requests = std::make_shared<std::atomic_int>(0);
        Oran7CloudMusicService service(tracks, {
            [] { return QVariantMap{{"isLoggedIn",true},{"cookie","fixture-loading"}}; },
            [gate,requests,fail](const QString& operation,const QVariantMap&) -> QVariant {
                if (operation=="fetchLikedSongs") {
                    if (!gate->tryAcquire(1,1500) || fail) return {};
                    return QVariantMap{{"playlistId",88},{"songs",QVariantList{song(1)}}};
                }
                const int batch = ++*requests;
                if (batch == 1) return QVariantList{song(1),song(2),song(4),song(5),song(6),song(7)};
                return QVariantList{song(8)};
            }, [](qint64){}, [](qint64,bool){} });
        check(service.fetchLiked(),"liked preload accepted before roam");
        Oran7PlaybackViewModel queue(tracks,state,service);
        int stops=0; qint64 played=0;
        QObject::connect(&queue,&Oran7PlaybackViewModel::stopRequested,[&]{++stops;});
        QObject::connect(&queue,&Oran7PlaybackViewModel::trackRequested,[&](const QVariantMap& fields,bool){
            played=fields.value("songId").toLongLong(); state.selectTrack(*Oran7Track::fromVariantMap(fields));
        });
        queue.setRoamFilterLiked(true); tracks.replaceSearchResults({song(3)});
        queue.activate(tracks.search(),0); state.setMode(3); queue.advance(1);
        check(*requests==0 && played==3 && stops==0,"filtered roam awaits liked snapshot without stopping current song");
        gate->release();
        if (fail) {
            until([&]{return stops==1;});
            check(service.likedLoadFailed() && !service.likedFetching(), "failed cloud list stays refreshable");
            check(*requests==0 && played==3,"failed liked preload never treats unknown membership as an empty liked list");
        } else {
            until([&]{return played==2 && !queue.recommendationBusy();});
            check(*requests==2 && tracks.recommendations()->count()==6,
                  "liked completion resumes filtered playback and replenishes five pending recommendations");
        }
        queue.shutdown(); service.shutdown(); gate->release(); Oran7Async::waitForDone();
    }
}
static void checkRecommendationModes() {
    Oran7TrackLibrary tracks; Oran7PlaybackState state;
    tracks.replaceSearchResults({song(8)});
    auto gate=std::make_shared<QSemaphore>();
    auto modeSeen=std::make_shared<std::atomic_int>(0);
    Oran7CloudMusicService cloud(tracks,{
        [] { return QVariantMap{{"isLoggedIn",true},{"cookie","fixture-fm"}}; },
        [gate,modeSeen](const QString& operation,const QVariantMap& args)->QVariant {
            if (operation=="fetchLikedSongs") return QVariantMap{{"playlistId",99},{"songs",QVariantList{song(9)}}};
            const int mode=args.value("recommendationMode").toInt();
            *modeSeen=mode;
            if (!gate->tryAcquire(1,1500)) return {};
            return QVariantList{song(mode*100+1),song(mode*100+1),song(mode*100+2),song(mode*100+3)};
        },[](qint64){},[](qint64,bool){} });
    Oran7PlaybackViewModel queue(tracks,state,cloud);
    int plays=0;
    QObject::connect(&queue,&Oran7PlaybackViewModel::trackRequested,[&](const QVariantMap& fields,bool) {
        ++plays; state.selectTrack(*Oran7Track::fromVariantMap(fields));
    });
    check(!queue.selectRecommendation(3),"heart mode rejects a missing seed without starting a request");
    check(queue.selectRecommendation(4),"private FM starts without a current song or liked playlist seed");
    until([&]{return *modeSeen==4;});
    gate->release(); until([&]{return plays==1;});
    check(state.currentTrack().songId==401 && tracks.recommendations()->count()==3 && tracks.search()->get(0).value("songId")==8,
          "recommendations deduplicate into their own model without overwriting search");
    queue.advance(1); check(state.currentTrack().songId==402,"FM next consumes the shared recommendation queue");
    queue.advance(-1); check(state.currentTrack().songId==401,"FM previous replays queue history");
    check(queue.activate(tracks.recommendations(),2) && state.currentTrack().songId==403,"direct recommendation selection follows the queue index");
    check(queue.selectRecommendation(5),"familiar mode switches providers");
    check(queue.selectRecommendation(6),"exploration supersedes an in-flight recommendation");
    gate->release(4); until([&]{return state.currentTrack().songId==601;});
    check(state.mode()==6 && queue.owner()=="recommendation","only the latest mode can publish and play its batch");
    check(queue.activate(tracks.search(),0) && state.mode()==0 && state.currentTrack().songId==8,
          "manual search selection exits recommendation and restores ordinary order");
    const auto stoppedPlays=plays; gate->release(4); QTest::qWait(40);
    check(plays==stoppedPlays && tracks.recommendations()->count()==0,"canceled prefetch cannot steal focus or revive a cleared queue");
    queue.shutdown(); cloud.shutdown(); gate->release(8); Oran7Async::waitForDone();
}
static void checkSlowRecommendationResponsiveness() {
    for(int mode : {3,4,5,6}) {
        Oran7TrackLibrary tracks;Oran7PlaybackState state;
        state.selectTrack(*Oran7Track::fromVariantMap(song(100)));
        auto gate=std::make_shared<QSemaphore>();
        auto entered=std::make_shared<std::atomic_bool>(false);
        Oran7CloudMusicService cloud(tracks,{
            []{return QVariantMap{{"isLoggedIn",true},{"cookie","FICTIONAL"}};},
            [gate,entered,mode](const QString& operation,const QVariantMap& args)->QVariant {
                if(operation=="fetchLikedSongs")return QVariantMap{{"playlistId",99},{"songs",QVariantList{song(90)}}};
                if(args.value("recommendationMode").toInt()!=mode)return {};
                *entered=true;
                if(!gate->tryAcquire(1,2000))return {};
                return QVariantList{song(1000+mode*10),song(1001+mode*10),song(1002+mode*10)};
            },[](qint64){},[](qint64,bool){} });
        cloud.fetchLiked();until([&]{return cloud.likedLoaded();});
        Oran7PlaybackViewModel queue(tracks,state,cloud);int ticks=0,plays=0;
        QObject::connect(&queue,&Oran7PlaybackViewModel::trackRequested,[&](const auto&,bool){++plays;});
        QTimer heartbeat;heartbeat.setInterval(2);QObject::connect(&heartbeat,&QTimer::timeout,[&]{++ticks;});heartbeat.start();
        check(queue.selectRecommendation(mode),"all recommendation providers accept slow asynchronous fetches");
        until([&]{return entered->load();});QTest::qWait(100);
        check(ticks>=3 && plays==0,"GUI keeps processing while recommendation network work is deliberately held");
        gate->release();until([&]{return plays==1;});
        check(queue.selectRecommendation(0),"ordinary mode cancels recommendation after slow result");
        queue.shutdown();cloud.shutdown();gate->release(8);Oran7Async::waitForDone();
    }
}
static void checkRecommendationWindow() {
    Oran7TrackLibrary tracks;
    Oran7PlaybackState state;
    auto batch = std::make_shared<std::atomic_int>(0);
    Oran7CloudMusicService cloud(tracks, {
        [] { return QVariantMap{{"isLoggedIn", true}, {"cookie", "window-fixture"}}; },
        [batch](const QString& operation, const QVariantMap&) -> QVariant {
            if (operation == "fetchLikedSongs")
                return QVariantMap{{"playlistId", 1}, {"songs", QVariantList{}}};
            QVariantList result;
            const int first = 1000 + batch->fetch_add(1) * 20;
            for (int i = 0; i < 20; ++i) result.append(song(first + i));
            return result;
        }, [](qint64) {}, [](qint64, bool) {} });
    Oran7PlaybackViewModel queue(tracks, state, cloud);
    QObject::connect(&queue, &Oran7PlaybackViewModel::trackRequested, [&](const QVariantMap& fields, bool) {
        state.selectTrack(*Oran7Track::fromVariantMap(fields));
    });
    QObject::connect(tracks.recommendations(), &Oran7TrackListModel::countChanged, [&] {
        check(tracks.recommendations()->count() <= 100, "recommendation publication never exceeds 100 rows");
    });
    check(queue.selectRecommendation(4), "bounded recommendation mode starts");
    until([&] { return !queue.recommendationBusy() && tracks.recommendations()->count() == 20; });
    QList<qint64> played{state.currentTrack().songId};
    int maxCount = tracks.recommendations()->count();
    for (int step = 0; step < 100; ++step) {
        queue.advance(1);
        played.append(state.currentTrack().songId);
        until([&] { return !queue.recommendationBusy(); });
        maxCount = std::max(maxCount, tracks.recommendations()->count());
        const int current = tracks.recommendations()->indexOfSongId(state.currentTrack().songId);
        check(current == std::min(74, step + 1) && tracks.recommendations()->count() <= 100,
              "forward playback keeps a 75-row history and a replenished recommendation window");
    }
    check(maxCount >= 75 && tracks.recommendations()->count() == 94,
          "the full recommendation window stays within the new hundred-row ceiling");
    for (int i = 0; i < 75; ++i)
        check(tracks.recommendations()->get(i).value("songId").toLongLong() == played[played.size() - 75 + i],
              "the history window contains the latest seventy-five consumed songs in order");
    const int fullCount = tracks.recommendations()->count();
    for (int i = 1; i <= 3; ++i) {
        queue.advance(-1);
        check(state.currentTrack().songId == played[played.size() - 1 - i]
                  && tracks.recommendations()->count() == fullCount,
              "previous song replays history without dropping newer history or pending recommendations");
    }
    tracks.addLikedTrack(tracks.recommendations()->get(2));
    queue.setRoamFilterLiked(true);
    check(tracks.recommendations()->count() == fullCount, "filtering while replaying history preserves all consumed songs");
    const int pendingIndex = tracks.recommendations()->count() - 1;
    check(queue.activate(tracks.recommendations(), pendingIndex), "direct selection of a pending song succeeds");
    until([&] { return !queue.recommendationBusy(); });
    check(tracks.recommendations()->indexOfSongId(state.currentTrack().songId) == 74
              && tracks.recommendations()->count() == 95,
          "direct selection trims history safely and replenishes a full twenty-song batch");
    queue.shutdown();
    cloud.shutdown();
    Oran7Async::waitForDone();
}

int main(int argc,char**argv) {
    QCoreApplication app(argc,argv);
    Oran7TrackLibrary tracks; Oran7PlaybackState playback;
    QVariantMap credentials{{"cookie","account-a"},{"csrf","fixture"},{"isLoggedIn",true}};
    int writes=0; qint64 playlist=0;
    auto gate=std::make_shared<QSemaphore>();
    auto requested=std::make_shared<std::atomic_int>(0);
    Oran7CloudMusicService cloud(tracks, {
        [&]{return credentials;},
        [gate,requested](const QString& operation,const QVariantMap&) -> QVariant {
            ++*requested; gate->acquire();
            if(operation=="fetchLikedSongs") return QVariantMap{{"playlistId",44},{"songs",QVariantList{song(1),song(2),song(3)}}};
            return QVariantList{song(11),song(12),song(13)};
        }, [&](qint64 id){playlist=id;}, [&](qint64,bool){++writes;}});
    Oran7PlaybackViewModel queue(tracks,playback,cloud);
    QVariantMap played; int plays=0,stops=0; bool restart=false;
    QObject::connect(&queue,&Oran7PlaybackViewModel::trackRequested,[&](const QVariantMap& fields,bool force){ played=fields; restart=force; ++plays; playback.selectTrack(*Oran7Track::fromVariantMap(fields)); });
    QObject::connect(&queue,&Oran7PlaybackViewModel::stopRequested,[&]{++stops;});
    check(cloud.fetchLiked(),"initial fetch accepted");
    check(!cloud.fetchLiked() && cloud.likedFetching(),"deduplicate concurrent preload/page fetch");
    gate->release(); until([&]{return cloud.likedLoaded();});
    check(playlist==44 && tracks.liked()->count()==3 && !cloud.likedDirty(),"publish liked snapshot");
    check(!cloud.fetchLiked(),"TTL avoids duplicate first page load");
    check(cloud.toggleLike(song(2)) && !tracks.isLiked(2) && writes==1,"optimistic unlike");
    check(!cloud.toggleLike(song(1)) && writes==1,"shared like cooldown");
    check(cloud.fetchLiked(),"dirty fetch");
    cloud.markLikedDirty(); gate->release(); until([&]{return !cloud.likedFetching();});
    check(!tracks.isLiked(2) && cloud.likedDirty(),"inflight snapshot does not overwrite optimistic edit");
    tracks.replaceSearchResults({song(1),song(2),song(3)});
    check(!queue.activate(tracks.search(),-1),"invalid row ignored");
    auto reorderOnActivate = QObject::connect(&queue, &Oran7PlaybackViewModel::musicActivated,
        [&] { tracks.search()->moveTrack(0, 1); });
    check(queue.activate(tracks.search(), 0) && played.value("songId") == 1,
          "a row change during activation keeps the clicked song");
    QObject::disconnect(reorderOnActivate);
    tracks.search()->moveTrack(1, 0);
    check(queue.activate(tracks.search(),1) && !restart && played.value("songId")==2 && queue.owner()=="search","single click path");
    tracks.search()->moveTrack(1,0); queue.advance(1);
    check(played.value("songId")==1 && restart,"next uses stable track identity after reorder");
    playback.setMode(1); queue.advance(1);
    check(played.value("songId")==1 && restart,"repeat forces replay");
    playback.setMode(2); queue.advance(-1);
    check(played.value("songId")!=1,"random avoids current track");
    auto interrupt=QObject::connect(&queue,&Oran7PlaybackViewModel::musicActivated,[&]{queue.cancel(true);});
    const int beforeInterrupt=plays;
    check(!queue.activate(tracks.search(),0) && plays==beforeInterrupt,"synchronous navigation cancels superseded click");
    QObject::disconnect(interrupt);
    playback.setMode(0); queue.activate(tracks.search(),0); const auto first=playback.currentTrack().songId;
    const int before=plays; queue.resolveFailed(9999);
    check(plays==before,"stale failure ignored");
    queue.resolveFailed(first);
    check(plays==before && playback.currentTrack().songId==first,"failure keeps a manually selected song");
    queue.advance(1);
    queue.resolveFailed(playback.currentTrack().songId); queue.resolveFailed(playback.currentTrack().songId); queue.resolveFailed(playback.currentTrack().songId);
    check(stops==1,"full round of failures stops");
    queue.activate(tracks.search(),0); playback.setMode(3); queue.advance(1);
    const int waitingPlays=plays; gate->release(); until([&]{return plays>waitingPlays;});
    check(played.value("songId")==11 && restart,"roam exhaustion waits then starts batch");
    queue.advance(-1); check(played.value("songId")==11 && restart,"roam head previous replays without timer");
    queue.advance(1); check(played.value("songId")==12,"roam next");
    queue.cancel(true); const auto canceledPlays=plays; gate->release(); QTest::qWait(80);
    check(plays==canceledPlays && queue.owner().isEmpty(),"late prefetch ignored after video/stop");
    queue.advance(1); check(plays==canceledPlays,"video suppresses automatic music adoption");
    playback.setMode(0); playback.selectTrack(*Oran7Track::fromVariantMap(song(1)));
    queue.toggleCurrent(); check(plays==canceledPlays+1 && !restart,"bottom play resumes music intent after video");
    queue.advance(1); check(played.value("songId")==3,"bottom resume restores next-song ownership");
    {
        Oran7PlaybackViewModel restored(tracks,playback,cloud);
        int restoredId=0;
        playback.setMode(0); playback.selectTrack(*Oran7Track::fromVariantMap(song(1)));
        QObject::connect(&restored,&Oran7PlaybackViewModel::trackRequested,[&](const QVariantMap& fields,bool){restoredId=fields.value("songId").toInt();});
        restored.advance(1);
        check(restoredId==3,"restored music adopts model ownership before next");
    }
    check(cloud.fetchLiked(true),"forced fetch accepted");
    credentials.insert("cookie","account-b"); cloud.syncSession();
    gate->release(4); until([&]{return cloud.likedLoaded();});
    check(tracks.liked()->count()==3 && !cloud.likedFetching(),"account switch invalidates old request");
    credentials.insert("isLoggedIn",false); cloud.syncSession();
    check(tracks.liked()->count()==0 && !cloud.likedLoaded() && playlist==0,"logout clears cache and playlist");
    queue.shutdown(); check(!queue.activate(tracks.search(),0),"shutdown refuses queued UI activation");
    cloud.shutdown(); gate->release(8); Oran7Async::waitForDone();
    checkRoamFiltering();
    checkRoamLikedReadiness();
    checkRecommendationModes();
    checkSlowRecommendationResponsiveness();
    checkRecommendationWindow();
    std::printf("PASS: %d policy checks\n",count);
}
