#include "../../src/cpp/Oran7MediaPlayer/Oran7MediaPlayer.h"
#include "../../src/cpp/Oran7MediaPlayer/ffmsg.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <QtEndian>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <cmath>

static void check(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr,"FAIL: %s\n",message); std::exit(1); }
}
template<class Predicate> static void until(Predicate predicate, const char* message) {
    QElapsedTimer timer; timer.start();
    while (!predicate() && timer.elapsed()<8000) {
        QCoreApplication::processEvents(); QThread::msleep(1);
    }
    check(predicate(),message);
}

static QByteArray wavPrefix(int dataSize, int initialBytes)
{
    QByteArray wav(44 + initialBytes, '\0');
    wav.replace(0,4,"RIFF"); wav.replace(8,8,"WAVEfmt "); wav.replace(36,4,"data");
    const auto put16 = [&](int at, quint16 n) { qToLittleEndian(n, wav.data() + at); };
    const auto put32 = [&](int at, quint32 n) { qToLittleEndian(n, wav.data() + at); };
    put32(4,dataSize + 36); put32(16,16); put16(20,1); put16(22,2);
    put32(24,48000); put32(28,192000); put16(32,4); put16(34,16); put32(40,dataSize);
    return wav;
}

struct Oran7BufferProbe {
    std::atomic<int> buffered{0}, resumed{0}, finished{0}, errors{0};
    int receive(void* raw)
    {
        auto* native = static_cast<Oran7MediaPlayer*>(raw);
        AVMessage message;
        while (native->oran7mp_get_msg(&message, 1) >= 0) {
            switch (message.value) {
            case FFP_MSG_PREPARED: native->oran7mp_start(); break;
            case FFP_MSG_BUFFERING_START: ++buffered; break;
            case FFP_MSG_BUFFERING_END: ++resumed; break;
            case FFP_MSG_PLAY_FNISH: ++finished; break;
            case FFP_MSG_ERROR: ++errors; break;
            }
            msg_free_obj_res(&message);
        }
        return 0;
    }
};

int main(int argc, char** argv) {
    QCoreApplication app(argc,argv);
    SDL_SetMainReady();
    SDL_setenv("SDL_AUDIODRIVER","dummy",1);
    SDL_setenv("SDL_VIDEODRIVER","dummy",1);
    QTcpServer server;
    check(server.listen(QHostAddress::LocalHost),"listen on loopback only");
    int responses=0;
    constexpr int bytesPerSecond = 192000;
    constexpr int firstBurst = 6 * bytesPerSecond;
    constexpr int trickle = bytesPerSecond / 10;
    constexpr int refill = 2 * bytesPerSecond;
    constexpr int tail = bytesPerSecond / 4;
    constexpr int jitterBytes = firstBurst + trickle + refill + tail;
    const QByteArray videoHeader = "YUV4MPEG2 W64 H48 F25:1 Ip A1:1 C420jpeg\n";
    const QByteArray videoFrame = QByteArray("FRAME\n") + QByteArray(64 * 48 * 3 / 2, char(128));
    QPointer<QTcpSocket> jitterSocket;
    QPointer<QTcpSocket> videoSocket;
    QObject::connect(&server,&QTcpServer::newConnection,&server,[&] {
        while (server.hasPendingConnections()) {
            auto* socket=server.nextPendingConnection();
            QObject::connect(socket,&QTcpSocket::disconnected,socket,&QObject::deleteLater);
            QObject::connect(socket,&QTcpSocket::readyRead,socket,[&,socket] {
                if (socket->property("sent").toBool()) { socket->readAll(); return; }
                const auto request = socket->readAll();
                if (!request.contains("GET")) return;
                socket->setProperty("sent",true);
                // 大尺寸 WAV 只交付少量数据，故意阻塞 FFmpeg open/probe 的后续网络读取。
                const bool jitter = request.contains("/jitter.wav");
                if (request.contains("/jitter.y4m")) {
                    socket->write("HTTP/1.1 200 OK\r\nContent-Length: "
                                  + QByteArray::number(videoHeader.size() + videoFrame.size() * 125) + "\r\n\r\n");
                    socket->write(videoHeader + videoFrame.repeated(85));
                    socket->flush();
                    videoSocket = socket;
                    return;
                }
                const int dataSize = jitter ? jitterBytes : 4000000;
                socket->write("HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\nContent-Length: "
                              + QByteArray::number(dataSize + 44) + "\r\n\r\n");
                socket->write(wavPrefix(dataSize, jitter ? firstBurst : 65536));
                socket->flush();
                if (jitter) jitterSocket = socket;
                ++responses;
            });
        }
    });
    for (int iteration=0;iteration<8;++iteration) {
        std::atomic<bool> probing{false};
        auto player=std::make_unique<Oran7MediaPlayer>();
        check(player->oran7mp_create([&probing](void* raw) {
            auto* native=static_cast<Oran7MediaPlayer*>(raw);
            AVMessage message;
            while (native->oran7mp_get_msg(&message,1)>=0) {
                if (message.value==FFP_MSG_OPEN_INPUT) probing=true;
                msg_free_obj_res(&message);
            }
            return 0;
        })==0,"create real native player");
        const auto url=QString("http://127.0.0.1:%1/slow.wav").arg(server.serverPort()).toUtf8();
        player->oran7mp_set_data_source(url.constData());
        check(player->oran7mp_prepare_async()==0,"prepare real FFmpeg reader");
        const auto previous=responses;
        until([&]{return responses>previous;},"serve partial synthetic input");
        until([&]{return probing.load();},"reader enters stream probing before cancellation");
        auto retired=std::async(std::launch::async,[player=std::move(player)]() mutable {player.reset();});
        int guiTurns=0;
        until([&]{++guiTurns; return retired.wait_for(std::chrono::milliseconds(0))==std::future_status::ready;},
            "interrupt and join native reader without freeing its active I/O");
        retired.get();
        check(guiTurns>1,"event loop progresses while native teardown waits for cancellation");
    }
    Oran7BufferProbe audio;
    auto player = std::make_unique<Oran7MediaPlayer>();
    check(player->oran7mp_create([&](void* raw) { return audio.receive(raw); }) == 0, "create network playout fixture");
    const auto jitterUrl = QString("http://127.0.0.1:%1/jitter.wav").arg(server.serverPort()).toUtf8();
    player->oran7mp_set_data_source(jitterUrl.constData());
    check(player->oran7mp_prepare_async() == 0, "start staged network input");
    until([&] { return audio.buffered >= 2; }, "audio starvation re-enters buffering after initial playout");
    check(audio.resumed == 1 && jitterSocket, "initial burst played and the connection is still open");
    const double frozen = player->oran7mp_get_current_position_double();
    check(frozen > 1.0, "first audio burst advanced playback");
    jitterSocket->write(QByteArray(trickle, '\0'));
    jitterSocket->flush();
    QThread::msleep(230);
    check(audio.resumed == 1 && std::abs(player->oran7mp_get_current_position_double() - frozen) < 0.035,
          "a trickle cannot resume output or move the playback clock");
    player->oran7mp_pause();
    until([&] { return player->oran7mp_get_state() == MP_STATE_PAUSED; }, "manual pause during buffering");
    jitterSocket->write(QByteArray(refill, '\0'));
    jitterSocket->flush();
    QThread::msleep(230);
    check(audio.resumed == 1 && player->oran7mp_get_state() == MP_STATE_PAUSED, "refill respects manual pause");
    player->oran7mp_start();
    until([&] { return audio.resumed >= 2 && player->oran7mp_get_current_position_double() > frozen + 0.2; },
          "explicit resume drains the replenished audio");
    until([&] { return audio.buffered >= 3; }, "second interruption starts buffering");
    jitterSocket->write(QByteArray(tail, '\0'));
    jitterSocket->disconnectFromHost();
    until([&] { return audio.finished == 1; }, "EOF drains the short tail instead of waiting for the high watermark");
    check(audio.resumed == 3 && audio.errors == 0, "each buffering cycle closes and playback finishes cleanly");
    player.reset();

    Oran7BufferProbe video;
    std::atomic<int> presented{0};
    player = std::make_unique<Oran7MediaPlayer>();
    check(player->oran7mp_create([&](void* raw) { return video.receive(raw); }) == 0, "create video-only playout fixture");
    player->AddVideoRefreshCallback([&](const Frame*, AVFrame* frame) {
        ++presented;
        av_frame_free(&frame);
        return 0;
    });
    const auto videoUrl = QString("http://127.0.0.1:%1/jitter.y4m").arg(server.serverPort()).toUtf8();
    player->oran7mp_set_data_source(videoUrl.constData());
    check(player->oran7mp_prepare_async() == 0, "start staged video input");
    until([&] { return video.buffered >= 2; }, "video-only starvation enters buffering");
    const int firstPresented = presented.load();
    check(video.resumed == 1 && firstPresented >= 80 && videoSocket, "video starts before the network stall");
    videoSocket->write(videoFrame.repeated(4));
    videoSocket->flush();
    QThread::msleep(230);
    check(presented == firstPresented && video.resumed == 1, "the last frame stays visible through a short trickle");
    videoSocket->write(videoFrame.repeated(36));
    videoSocket->disconnectFromHost();
    until([&] { return video.finished == 1; }, "video recovers and drains to EOF");
    check(presented >= 120 && video.resumed == 2 && video.errors == 0, "video clock resumes without dropping the refill");
    player.reset();
    std::puts("PASS: slow-input cancellation and staged FFmpeg audio/video buffering (dummy SDL, loopback)");
}
