#include "Oran7PointerParallax.h"
#include <QGuiApplication>
#include <QCursor>
#include <QQuickWindow>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QPointer>
#include <QTest>
#include <QSignalSpy>
#include <QFile>
#include <QTemporaryDir>
#include <functional>
#include <memory>
#include <cstdio>

static int checks = 0;
static void check(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
    ++checks;
}
static QQuickItem* find(QQuickItem* root, const QString& name) {
    if (root->objectName() == name) return root;
    for (auto* child : root->childItems()) if (auto* found = find(child, name)) return found;
    return nullptr;
}
static void invoke(QObject* target, const char* method, double timestamp) {
    check(QMetaObject::invokeMethod(target, method, Q_ARG(QVariant, timestamp)), "invoke real frame measurement");
}

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "software");
    QGuiApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QQmlEngine engine;
    QStringList warnings;
    QObject::connect(&engine, &QQmlEngine::warnings, [&](const QList<QQmlError>& errors) {
        for (const auto& error : errors) { warnings.append(error.toString()); std::fprintf(stderr, "%s\n", qPrintable(error.toString())); }
    });
    const auto folder = QStringLiteral(APP_ROOT) + "/src/qml/Components/Oran7GlobalComponents/";
    QQmlComponent fakeWindowComponent(&engine);
    fakeWindowComponent.setData("import QtQml\nimport QtQuick.Window\nQtObject { property bool visible:true; property int visibility:Window.Windowed; signal frameSwapped() }", QUrl());
    std::unique_ptr<QObject> fakeWindow(fakeWindowComponent.create());
    QQmlComponent monitorComponent(&engine, QUrl::fromLocalFile(folder + "Oran7FrameRateMonitor.qml"));
    std::unique_ptr<QObject> monitor(monitorComponent.create());
    if (!monitor) for (const auto& error : monitorComponent.errors()) std::fprintf(stderr, "%s\n", qPrintable(error.toString()));
    check(fakeWindow && monitor, "load isolated host state and real FPS monitor");
    monitor->setProperty("targetWindow", QVariant::fromValue(fakeWindow.get()));
    invoke(monitor.get(), "recordFrame", 0);
    invoke(monitor.get(), "publish", 1);
    check(!monitor->property("hasSample").toBool(), "an old timer tick cannot publish a one-millisecond zero-FPS sample");
    check(QMetaObject::invokeMethod(monitor.get(), "reset"), "reset partial sample");
    const auto measure = [&](double start, int frames) {
        invoke(monitor.get(), "recordFrame", start);
        for (int i = 1; i <= frames; ++i) invoke(monitor.get(), "recordFrame", start + i * 1000.0 / frames);
        invoke(monitor.get(), "publish", start + 1000);
    };
    measure(1000, 60);
    check(qAbs(monitor->property("framesPerSecond").toReal() - 60) < 0.001, "actual 60 Hz presentation is measured correctly");
    check(QMetaObject::invokeMethod(monitor.get(), "reset"), "reset quarter-second sample");
    invoke(monitor.get(), "recordFrame", 2000);
    for (int i = 1; i <= 50; ++i) invoke(monitor.get(), "recordFrame", 2000 + i * 5);
    invoke(monitor.get(), "publish", 2250);
    check(qAbs(monitor->property("framesPerSecond").toReal() - 200) < .001,
          "quarter-second measurement reports actual 200 FPS without a ramp from zero");
    fakeWindow->setProperty("visible", false);
    check(!monitor->property("samplingActive").toBool() && !monitor->property("hasSample").toBool(), "hiding clears the previous measurement interval");
    invoke(monitor.get(), "recordFrame", 500000);
    check(monitor->property("frameCount").toInt() == 0, "background frames cannot enter the foreground interval");
    fakeWindow->setProperty("visible", true);
    invoke(monitor.get(), "publish", 900000);
    check(!monitor->property("hasSample").toBool(), "restored monitor waits for an actual presented frame");
    measure(1000000, 30);
    check(qAbs(monitor->property("framesPerSecond").toReal() - 30) < 0.001, "real slow rendering remains visible instead of being replaced by a target FPS");
    fakeWindow->setProperty("visibility", int(QWindow::Minimized));
    check(!monitor->property("samplingActive").toBool(), "minimized-but-visible window is excluded");
    fakeWindow->setProperty("visibility", int(QWindow::Windowed));
    measure(2000000, 60);
    check(qAbs(monitor->property("framesPerSecond").toReal() - 60) < 0.001, "long background pause does not depress the restored foreground FPS");
    monitor->setProperty("enabled", false);

    QQuickWindow host;
    host.resize(300, 200);
    host.setPosition(QCursor::pos() + QPoint(500, 500));
    Oran7PointerParallax pointer;
    pointer.setParentItem(host.contentItem());
    pointer.setSize(QSizeF(300, 200));
    host.show(); QTest::qWait(50);
    check(pointer.tracking() && pointer.offset() != QPointF(), "real parallax tracker samples a noncentral pointer without moving it");
    const auto beforeSuspend = pointer.offset();
    pointer.setSuspended(true); QTest::qWait(60);
    check(!pointer.tracking() && pointer.offset() == beforeSuspend, "background suspension preserves the last offset and stops polling");
    pointer.setSuspended(false);
    check(pointer.tracking(), "foreground resumes pointer tracking");
    const auto beforeHide = pointer.offset();
    host.hide(); QTest::qWait(50);
    check(!pointer.tracking() && pointer.offset() == beforeHide, "native hide does not start a pan back to the center");
    host.setPosition(QCursor::pos() - QPoint(500, 500));
    host.show();
    check(pointer.tracking(), "showing the host restores tracking");
    check(pointer.offset() == beforeHide, "restore holds the previous picture until actual pointer movement even if relative cursor location changed");
    pointer.setActive(false);
    check(!pointer.tracking() && pointer.offset() == QPointF(), "user disabling parallax still resets its offset");

    // 局部磨砂隐藏时应保留同一套离屏对象，而非恢复时逐张重新创建。
    QQuickItem background(host.contentItem());
    background.setSize(QSizeF(1280, 720));
    QQmlComponent cardComponent(&engine, QUrl::fromLocalFile(folder + "Oran7BlurCard.qml"));
    std::unique_ptr<QObject> card(cardComponent.create());
    check(bool(card), "load production local blur card");
    auto* item = qobject_cast<QQuickItem*>(card.get());
    item->setParentItem(host.contentItem()); item->setSize(QSizeF(140, 80));
    item->setProperty("blurSource", QVariant::fromValue(&background));
    QTest::qWait(30);
    QPointer<QQuickItem> capture = find(item, "blurCardSource");
    check(capture, "local capture exists");
    check(capture->width() * capture->height() < background.width() * background.height() / 4,
          "a small card processes its padded local area rather than an entire screen");
    item->setVisible(false); QTest::qWait(30);
    check(capture && !capture->property("live").toBool(), "hiding suspends sampling but retains allocated effects");
    item->setVisible(true); QTest::qWait(30);
    check(capture && find(item, "blurCardSource") == capture && capture->property("live").toBool(), "showing reuses the original capture and blur objects");
    item->setProperty("renderingActive", false); QTest::qWait(20);
    check(item->isVisible() && capture && !capture->property("live").toBool(),
          "occluded but logically visible page stops blur sampling without changing visibility");
    item->setProperty("renderingActive", true); QTest::qWait(20);
    check(capture && find(item, "blurCardSource") == capture && capture->property("live").toBool(),
          "render resume preserves the same capture resources");
    item->setProperty("blurEnabled", false); QTest::qWait(20);
    check(!capture, "explicitly disabling blur still releases its resources");
    item->setProperty("blurEnabled", true); QTest::qWait(20);
    check(find(item, "blurCardSource"), "explicitly re-enabling blur builds a valid effect");
    QQmlComponent warmupComponent(&engine, QUrl::fromLocalFile(folder + "Oran7PageWarmup.qml"));
    std::unique_ptr<QObject> warmup(warmupComponent.create());
    check(bool(warmup), "load page frame warmup helper");
    auto* warmupItem = qobject_cast<QQuickItem*>(warmup.get());
    warmupItem->setParentItem(host.contentItem());
    QSignalSpy ready(warmup.get(), SIGNAL(ready(QQuickItem*)));
    QSignalSpy frames(&host, &QQuickWindow::frameSwapped);
    check(QMetaObject::invokeMethod(warmup.get(), "prepare", Q_ARG(QVariant, QVariant::fromValue(item))), "prepare retained page");
    check(ready.isEmpty() && warmup->property("warming").toBool(), "page is not exposed before its warm frames");
    check(QTest::qWaitFor([&] { return ready.count() == 1; }, 1200) && frames.count() >= 2,
          "warmup completes only after real presentation frames");
    check(!warmup->property("warming").toBool() && !warmup->property("sourceItem").value<QObject*>(),
          "active pages render directly after the temporary warmup releases its source");
    QMetaObject::invokeMethod(warmup.get(), "prepare", Q_ARG(QVariant, QVariant::fromValue(item)));
    QMetaObject::invokeMethod(warmup.get(), "cancel");
    QTest::qWait(60);
    check(ready.count() == 1 && !warmup->property("warming").toBool(), "cancelled warmup cannot expose a stale page");

    // 用真实导航组件和虚构轻量页面验证交接，不加载业务服务或用户配置。
    QTemporaryDir routes;
    const auto writeFixture = [&](const QString& name, const QByteArray& data) {
        QFile file(routes.filePath(name));
        check(file.open(QIODevice::WriteOnly) && file.write(data) == data.size(), "write isolated navigation fixture");
    };
    QFile stackSource(QStringLiteral(APP_ROOT) + "/src/qml/RightPage/MainStackView/MainStackView.qml");
    check(stackSource.open(QIODevice::ReadOnly), "read production navigation lifecycle");
    auto stackData = stackSource.readAll();
    stackData.replace("../../Components/Oran7GlobalComponents", QUrl::fromLocalFile(folder).toString().toUtf8());
    writeFixture("MainStackView.qml", stackData);
    for (const auto* route : {"VideoPlayerStack", "IntegratedMusicStack", "MusicTerminalStack"}) {
        const auto filename = QString::fromLatin1(route) == "VideoPlayerStack" ? QString::fromLatin1(route) : "Oran7" + QString::fromLatin1(route);
        writeFixture(filename + ".qml", QByteArray("import QtQuick\nRectangle { property string __stack__: \"")
            + route + "\"; property bool presentationReady: true; color: \"#58658d\" }");
    }
    writeFixture("ScreenCaptureStack.qml", QByteArray(
        "import QtQuick\nRectangle { property string __stack__: \"ScreenCaptureStack\"; property bool presentationReady: true; color: \"#58658d\" }"));
    QQmlComponent stackComponent(&engine, QUrl::fromLocalFile(routes.filePath("MainStackView.qml")));
    std::unique_ptr<QObject> stackObject(stackComponent.create());
    if (!stackObject) for (const auto& error : stackComponent.errors()) std::fprintf(stderr, "%s\n", qPrintable(error.toString()));
    check(bool(stackObject), "create production stack with isolated pages");
    auto* stack = qobject_cast<QQuickItem*>(stackObject.get());
    stack->setParentItem(host.contentItem()); stack->setSize(host.size());
    const auto currentPage = [&] { return stack->property("currentItem").value<QQuickItem*>(); };
    const auto navigate = [&](const char* route) {
        check(QMetaObject::invokeMethod(stack, "navigateTo", Q_ARG(QVariant, QString::fromLatin1(route)), Q_ARG(QVariant, QVariant())),
              "request a production route");
    };
    check(QTest::qWaitFor([&] { return currentPage() != nullptr; }, 1500), "initial route activates without a pre-existing rendered page");
    QPointer<QQuickItem> firstPage = currentPage();
    navigate("IntegratedMusicStack");
    check(currentPage() == firstPage && firstPage->isVisible(), "old page remains visible while the target is prepared");
    check(QTest::qWaitFor([&] { return currentPage() != firstPage; }, 1500), "prepared target becomes active");
    QPointer<QQuickItem> secondPage = currentPage();
    check(firstPage && !firstPage->isVisible(), "inactive page instance is retained but hidden");
    navigate("VideoPlayerStack");
    check(currentPage() == secondPage && secondPage->isEnabled() && !firstPage->isEnabled(),
          "cached page preparation keeps old-page input active and disables the hidden target");
    navigate("IntegratedMusicStack");
    QTest::qWait(80);
    check(currentPage() == secondPage && !firstPage->isVisible() && firstPage->isEnabled(),
          "a cancelled switch restores target input state and cannot appear late");
    stack->setProperty("renderingActive", false);
    navigate("VideoPlayerStack");
    QTest::qWait(50);
    check(currentPage() == secondPage, "an occluded stack queues navigation without rendering hidden pages");
    firstPage->setProperty("presentationReady", false);
    stack->setProperty("renderingActive", true);
    QTest::qWait(80);
    check(currentPage() == secondPage && secondPage->isVisible(), "unfinished viewport content cannot replace the current page even after presentation frames");
    firstPage->setProperty("presentationReady", true);
    check(QTest::qWaitFor([&] { return currentPage() == firstPage; }, 1500), "resume prepares and returns the original cached instance");
    navigate("IntegratedMusicStack");
    stack->setProperty("renderingActive", false);
    QTest::qWait(50);
    check(currentPage() == firstPage && !secondPage->isVisible(), "suspending during warmup keeps the current page and hides the cancelled target");
    navigate("MusicTerminalStack");
    stack->setProperty("renderingActive", true);
    check(QTest::qWaitFor([&] { return currentPage() && currentPage()->property("__stack__") == "MusicTerminalStack"; }, 1500),
          "only the latest queued route wins after suspension");
    const auto pageForStack = [&](const QString& stackName) -> QQuickItem* {
        std::function<QQuickItem*(QQuickItem*)> visit = [&](QQuickItem* item) -> QQuickItem* {
            if (item->property("__stack__").toString() == stackName) return item;
            for (auto* child : item->childItems()) if (auto* found = visit(child)) return found;
            return nullptr;
        };
        return visit(stack);
    };
    QPointer<QQuickItem> currentBeforePreload(currentPage());
    check(QMetaObject::invokeMethod(stack, "preloadStack", Q_ARG(QVariant, QStringLiteral("ScreenCaptureStack"))),
          "preload a cold route from idle navigation");
    QQuickItem* preloaded = nullptr;
    check(QTest::qWaitFor([&] {
              preloaded = pageForStack("ScreenCaptureStack");
              return preloaded && !preloaded->isVisible();
          }, 1500), "cold route is created and pre-warmed without switching pages");
    check(currentPage() == currentBeforePreload, "preload never disturbs the current page");
    check(preloaded->isEnabled(), "preload restores input state before caching the page");
    QPointer<QQuickItem> preloadedPage(preloaded);
    navigate("ScreenCaptureStack");
    check(QTest::qWaitFor([&] { return currentPage() == preloadedPage; }, 1000),
          "clicking a preloaded route reuses the warmed instance");
    check(preloadedPage->isVisible() && preloadedPage->isEnabled(),
          "preloaded route becomes interactive without recreation");
    check(warnings.isEmpty(), "resume paths have no QML warnings");
    stackObject.reset();
    card.reset();
    std::printf("PASS: %d UI resume checks\n", checks);
}
