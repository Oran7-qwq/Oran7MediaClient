#include "Oran7DisplayColorQuery.h"
#include "Oran7Async.h"
#include <QCoreApplication>
#include <QThread>
#include <QTimer>
#include <QTest>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <memory>
#include <cstdio>

static int checks = 0;
static void check(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
    ++checks;
}
struct Oran7QueryFixture {
    std::mutex mutex;
    std::condition_variable changed;
    bool blocked = true;
    std::atomic<int> calls{0};
    std::atomic<int> completed{0};
    std::atomic<bool> wrongThread{false};
    Qt::HANDLE guiThread = QThread::currentThreadId();
    Oran7DisplayColor query(const QString& name) {
        wrongThread.store(wrongThread.load() || QThread::currentThreadId() == guiThread);
        ++calls;
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait(lock, [&] { return !blocked; });
        ++completed;
        return {true, name == "C", name == "C" ? 240.f : 80.f};
    }
    void release() {
        { std::lock_guard<std::mutex> lock(mutex); blocked = false; }
        changed.notify_all();
    }
    void block() {
        std::lock_guard<std::mutex> lock(mutex);
        blocked = true;
    }
};

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    auto backend = std::make_shared<Oran7QueryFixture>();
    auto service = std::make_unique<Oran7DisplayColorQuery>([backend](const QString& key) { return backend->query(key); });
    int replies = 0;
    bool hdr = false;
    float white = 0;
    QObject::connect(service.get(), &Oran7DisplayColorQuery::colorReady, &app, [&](bool value, float nits) {
        check(QThread::currentThread() == app.thread(), "display result is committed only on GUI thread");
        ++replies;
        hdr = value;
        white = nits;
    });
    int guiTicks = 0;
    QTimer heartbeat;
    heartbeat.setInterval(1);
    QObject::connect(&heartbeat, &QTimer::timeout, &app, [&] { ++guiTicks; });
    heartbeat.start();
    service->request("A");
    check(QTest::qWaitFor([&] { return backend->calls == 1 && guiTicks > 5; }, 1000),
          "GUI event processing continues while a display driver query is blocked");
    for (int i = 0; i < 50; ++i) service->request("A");
    check(backend->calls == 1, "repeated restore and movement requests share the in-flight query");
    service->request("B");
    service->request("C");
    backend->release();
    check(QTest::qWaitFor([&] { return replies == 1; }, 1000),
          "latest monitor is eventually applied");
    check(backend->calls == 2 && hdr && white == 240,
          "intermediate monitors are coalesced and obsolete display results cannot update the window");
    for (int i = 0; i < 50; ++i) service->request("C");
    QTest::qWait(30);
    check(backend->calls == 2 && replies == 1, "restoring on the cached monitor performs no driver query");
    service->request("C", true);
    check(QTest::qWaitFor([&] { return replies == 2; }, 1000) && backend->calls == 3,
          "actual OS display setting changes bypass the monitor cache");
    backend->block();
    service->request("A");
    check(QTest::qWaitFor([&] { return backend->calls == 4; }, 1000), "begin window replacement query");
    service->invalidate();
    service->request("C");
    backend->release();
    check(QTest::qWaitFor([&] { return replies == 3; }, 1000) && backend->calls == 5 && hdr,
          "window replacement ignores the old generation and completes the new query");
    backend->block();
    service->request("A");
    check(QTest::qWaitFor([&] { return backend->calls == 6; }, 1000), "begin destruction query");
    service.reset();
    const auto before = guiTicks;
    check(QTest::qWaitFor([&] { return guiTicks > before + 5; }, 1000),
          "destroying the service never waits for a blocked display driver");
    backend->release();
    check(QTest::qWaitFor([&] { return backend->completed == 6; }, 1000),
          "retired query can finish without holding window objects");
    QTest::qWait(20);
    check(replies == 3 && !backend->wrongThread,
          "late results are discarded and every driver query ran off the GUI thread");
    Oran7Async::beginShutdown();
    Oran7Async::waitForDone();
    std::printf("PASS: %d asynchronous display query checks\n", checks);
}
