#include "Oran7CoverPngProvider.h"

#include <QGuiApplication>
#include <QQuickRenderControl>
#include <QQuickWindow>
#include <QQuickGraphicsDevice>
#include <QQuickRenderTarget>
#include <QQuickItem>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlContext>
#include <QTemporaryDir>
#include <QFontDatabase>
#include <QPainter>
#include <QTest>
#include <QSignalSpy>
#include <QPointer>
#include <rhi/qrhi.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <memory>
#include <cstdio>

using Microsoft::WRL::ComPtr;
static int checks = 0;
static QStringList teardownWarnings;
static QStringList textureWarnings;
static void captureTextureWarning(QtMsgType, const QMessageLogContext&, const QString& message) {
    if (message.contains("not assigned a valid texture provider")) textureWarnings.append(message);
    std::fprintf(stderr, "%s\n", qUtf8Printable(message));
}
static QtMessageHandler previousMessageHandler = nullptr;
static void captureTeardownWarning(QtMsgType type, const QMessageLogContext& context, const QString& message) {
    if (message.contains("Cannot find member data")) teardownWarnings.append(message);
    if (previousMessageHandler) previousMessageHandler(type, context, message);
    else std::fprintf(stderr, "%s\n", qPrintable(message));
}
static void check(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
    ++checks;
}

int main(int argc, char** argv) {
    qInstallMessageHandler(captureTextureWarning);
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "rhi");
    QQuickWindow::setSceneGraphBackend("rhi");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
    QGuiApplication app(argc, argv);
    check(QFontDatabase::addApplicationFont("C:/Windows/Fonts/msyh.ttc") >= 0, "load fixture font for cover preview");
    app.setFont(QFont("Microsoft YaHei"));
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    check(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)), "create isolated WARP device");
    QQuickRenderControl control;
    QQuickWindow window(&control);
    window.setGraphicsDevice(QQuickGraphicsDevice::fromDeviceAndContext(device.Get(), context.Get()));
    const QSize size(1135, 639);
    window.setGeometry(QRect(QPoint(), size));
    window.setColor(QColor("#203040"));
    check(control.initialize(), "initialize offscreen playlist D3D11 rendering");
    auto* rhi = control.rhi();
    std::unique_ptr<QRhiTexture> output(rhi->newTexture(QRhiTexture::RGBA8, size, 1,
        QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
    check(output->create(), "create readback texture");
    std::unique_ptr<QRhiRenderBuffer> depth(rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, size, 1));
    check(depth->create(), "create stencil buffer");
    QRhiTextureRenderTargetDescription description{QRhiColorAttachment(output.get())};
    description.setDepthStencilBuffer(depth.get());
    std::unique_ptr<QRhiTextureRenderTarget> target(rhi->newTextureRenderTarget(description));
    std::unique_ptr<QRhiRenderPassDescriptor> pass(target->newCompatibleRenderPassDescriptor());
    target->setRenderPassDescriptor(pass.get());
    check(target->create(), "create offscreen target");
    window.setRenderTarget(QQuickRenderTarget::fromRhiRenderTarget(target.get()));

    QTemporaryDir dir;
    check(dir.isValid(), "use temporary synthetic covers");
    QImage wide(160, 80, QImage::Format_RGBA8888);
    for (int y = 0; y < wide.height(); ++y)
        for (int x = 0; x < wide.width(); ++x)
            wide.setPixelColor(x, y, x < 40 ? Qt::red : x >= 120 ? Qt::blue : Qt::green);
    const auto widePath = dir.filePath(QStringLiteral("宽 幅#图.png"));
    check(wide.save(widePath), "write crop test image");
    QImage alpha(40, 40, QImage::Format_RGBA8888);
    alpha.fill(QColor(255, 255, 255, 128));
    check(alpha.save(dir.filePath("alpha.png")), "write alpha test image");
    QQmlEngine engine;
    Oran7CoverPngProvider::install(engine);
    QStringList warnings;
    QObject::connect(&engine, &QQmlEngine::warnings, [&](const QList<QQmlError>& errors) {
        for (const auto& error : errors) {
            warnings.append(error.toString());
            std::fprintf(stderr, "%s\n", qPrintable(error.toString()));
        }
    });
    auto wideUrl = QUrl::fromLocalFile(widePath);
    wideUrl.setQuery(QStringLiteral("cover=wide"));
    engine.rootContext()->setContextProperty("wideUrl", wideUrl);
    engine.rootContext()->setContextProperty("alphaUrl", QUrl::fromLocalFile(dir.filePath("alpha.png")));
    QQmlComponent fixture(&engine);
    const auto folder = QUrl::fromLocalFile(QStringLiteral(APP_ROOT) + "/src/qml/Components/Oran7GlobalComponents").toString();
    fixture.setData(QString(R"qml(
import QtQuick
import "%1"
Item {
    id: root
    width: 400; height: 240
    property alias cover: cover
    property alias icon: icon
    property alias secondSlice: secondSlice
    property alias occlusion: occlusion
    property alias underlay: underlay
    property alias wallCard: wallCard
    property bool decorationResident: true
    property Item normalTexture: cache.item?.normalTexture ?? null
    property Item selectedTexture: cache.item?.selectedTexture ?? null
    QtObject {
        id: fixturePalette
        property color playlistSurface: "#e0dbd0"
        property color playlistSurfaceSelected: "#b0c0d0"
        property color playlistBackgroundInk: "#303030"
        property color playlistAccent: "#22d3ee"
        property color playlistDetail: "#888888"
        property real rowUtilityPanelX: 230
        property real rowTitleGuideEnd: 175
    }
    Oran7PlaylistImage { id: cover; x: 10; y: 10; width: 80; height: 80; radius: 16; crop: true; source: wideUrl }
    Oran7PlaylistImage { id: icon; x: 110; y: 10; width: 80; height: 80; tinted: true; tint: "#80ff0000"; source: alphaUrl }
    Oran7CoverWallCard {
        id: wallCard
        x: 210; y: 10; width: 80; height: 80
        showMetadata: false
        maskOpacity: 0
        track: ({cover: wideUrl, title: "Synthetic cover"})
    }
    Oran7CoverWallCard {
        x: 310; y: 10; width: 80; height: 80
        emptySlot: true; showMetadata: false
        maskOpacity: 0
        track: ({cover: wideUrl, title: "Hidden artwork"})
    }
    Loader {
        id: cache
        active: root.decorationResident
        visible: false
        sourceComponent: Item {
            property alias normalTexture: normalTexture
            property alias selectedTexture: selectedTexture
            Oran7PlaylistRowBackdrop { id: normal; view: fixturePalette; width: 380; height: 56 }
            Oran7PlaylistRowBackdrop { id: selected; view: fixturePalette; highlighted: true; width: 380; height: 56 }
            ShaderEffectSource { id: normalTexture; width: 380; height: 56; sourceItem: normal; hideSource: true; visible: false }
            ShaderEffectSource { id: selectedTexture; width: 380; height: 56; sourceItem: selected; hideSource: true; visible: false }
        }
    }
    Oran7PlaylistBlurSlice { x: 10; y: 110; width: 380; height: 56; source: root.normalTexture }
    Oran7PlaylistBlurSlice { id: secondSlice; x: 10; y: 170; width: 380; height: 56; source: root.normalTexture }
    Rectangle { id: underlay; x: 430; y: 10; width: 80; height: 80; color: "#c04020" }
    Oran7RenderOcclusion { id: occlusion; target: underlay }
    ShaderEffectSource { x: 530; y: 10; width: 80; height: 80; sourceItem: underlay; live: true }
})qml").arg(folder).toUtf8(), QUrl());
    std::unique_ptr<QObject> object(fixture.create());
    if (!object) for (const auto& error : fixture.errors()) std::fprintf(stderr, "%s\n", qPrintable(error.toString()));
    check(bool(object), "load production row images and shared decoration");
    auto* root = qobject_cast<QQuickItem*>(object.get());
    root->setParentItem(window.contentItem());
    auto* wallCard = object->property("wallCard").value<QQuickItem*>();
    QTest::qWait(150);
    check(QTest::qWaitFor([&] { return wallCard->property("artworkOpacity").toReal() == 1; }, 1000),
          "initial wall artwork completes its fade");
    const auto render = [&] {
        QCoreApplication::processEvents();
        control.polishItems();
        control.beginFrame();
        control.sync();
        control.render();
        QRhiReadbackResult readback;
        auto* updates = rhi->nextResourceUpdateBatch();
        updates->readBackTexture(QRhiReadbackDescription(output.get()), &readback);
        control.commandBuffer()->resourceUpdate(updates);
        control.endFrame();
        rhi->finish();
        check(readback.pixelSize == size && !readback.data.isEmpty(), "read actual D3D11 pixels");
        return QImage(reinterpret_cast<const uchar*>(readback.data.constData()), size.width(), size.height(),
                      QImage::Format_RGBA8888).copy();
    };
    QImage frame;
    for (int i = 0; i < 4; ++i) frame = render();
    check(frame.pixelColor(50, 50).green() > 240, "cover texture is visible without an offscreen mask");
    check(frame.pixelColor(12, 50).green() > 240 && frame.pixelColor(87, 50).green() > 240,
          "wide cover crops from the center instead of stretching");
    check(frame.pixelColor(10, 10) == QColor("#203040"), "rounded cover corners remain transparent");
    const int restingGreen = frame.pixelColor(250, 35).green();
    check(restingGreen > 150 && restingGreen < 220, "cover wall dims bright artwork with its resting shade");
    check(frame.pixelColor(212, 35).green() < restingGreen - 35,
          "cover wall draws an inset shadow along its inner edge");
    check(frame.pixelColor(212, 35).green() > 110, "cover wall inset shadow stays soft under the resting shade");
    check(frame.pixelColor(208, 35) == QColor("#203040"), "resting cover wall casts no outer shadow into the gap");
    const auto unmaskedTop = frame.pixelColor(250, 24);
    const auto unmaskedBottom = frame.pixelColor(250, 70);
    const QColor wallTint("#d02b70");
    wallCard->setProperty("maskColor", wallTint);
    wallCard->setProperty("maskOpacity", .65);
    frame = render();
    const auto tintedTop = frame.pixelColor(250, 24);
    const qreal tintAlpha = .65 * (1 - (14.5 / 80) / .58);
    check(qAbs(tintedTop.red() - (wallTint.red() * tintAlpha + unmaskedTop.red() * (1 - tintAlpha))) < 3
              && qAbs(tintedTop.green() - (wallTint.green() * tintAlpha + unmaskedTop.green() * (1 - tintAlpha))) < 3
              && frame.pixelColor(250, 70) == unmaskedBottom,
          "one-pass wall tint blends the theme color and fades out before the bottom of the card");
    wallCard->setProperty("maskOpacity", 0.0);
    auto* wallArtwork = wallCard->findChild<QObject*>("coverWallImage");
    check(wallArtwork && wallArtwork->property("source").toUrl().host() == QStringLiteral("oran7coverpng"),
          "local PNG takes the cover wall worker path with an encoded file name and URL query");
    QSignalSpy hoverImageSources(wallArtwork, wallArtwork->metaObject()->property(wallArtwork->metaObject()->indexOfProperty("source")).notifySignal());
    QSignalSpy hoverImageSizes(wallArtwork, wallArtwork->metaObject()->property(wallArtwork->metaObject()->indexOfProperty("sourceSize")).notifySignal());
    wallCard->setProperty("hoverProgress", 1.0);
    QTest::qWait(220);
    for (int i = 0; i < 3; ++i) frame = render();
    check(frame.pixelColor(250, 35).green() > restingGreen + 25, "hover shade makes actual D3D11 artwork brighter");
    check(frame.pixelColor(205, 50).green() > 80, "hovered artwork fills the original padding outside its layout rectangle");
    check(frame.pixelColor(200, 50).red() < 28 && frame.pixelColor(200, 50).blue() < 55,
          "hover casts a soft black shadow beyond the expanded artwork");
    check(wallCard->width() == 80 && wallCard->height() == 80 && hoverImageSources.isEmpty() && hoverImageSizes.isEmpty(),
          "hover keeps layout dimensions and decoded image resources unchanged");
    wallCard->setProperty("hoverProgress", 0.0);
    check(QTest::qWaitFor([&] { return wallCard->property("hoverProgress").toReal() == 0; }, 1000),
          "hover shading settles before measuring the artwork fade");
    for (int i = 0; i < 2; ++i) frame = render();
    const auto readyPixel = frame.pixelColor(250, 35);
    check(wallCard->setProperty("playbackLayoutReady", false), "simulate playback layout preparation");
    check(render().pixelColor(250, 35) == readyPixel && wallCard->property("artworkOpacity").toReal() == 1,
          "D3D11 keeps the settled cover pixels while playback geometry is preparing");
    wallCard->setProperty("playbackLayoutReady", true);
    check(render().pixelColor(250, 35) == readyPixel, "committing playback geometry does not restart the image fade");
    const auto wallpaperTrack = wallCard->property("track");
    wallCard->setProperty("track", QVariantMap{});
    const auto blankPixel = render().pixelColor(250, 35);
    check(blankPixel == QColor("#282b3b"), "a recycled slot clears the previous picture immediately");
    wallCard->setProperty("track", wallpaperTrack);
    check(QTest::qWaitFor([&] {
        const auto alpha = wallCard->property("artworkOpacity").toReal();
        return alpha > 0.05 && alpha < 0.8;
    }, 1000), "new wall artwork has an intermediate fade value even on an image cache hit");
    const auto fadedPixel = render().pixelColor(250, 35);
    check(fadedPixel.green() > blankPixel.green() && fadedPixel.green() < readyPixel.green(),
          "D3D11 renders the picture gradually over the placeholder");
    check(QTest::qWaitFor([&] { return wallCard->property("artworkOpacity").toReal() == 1; }, 1000),
          "reused artwork finishes fading to its original shade");
    frame = render();
    check(frame.pixelColor(250, 35) == readyPixel, "finished fade matches the settled image exactly");
    wallCard->setProperty("track", QVariantMap{{"cover", QUrl::fromLocalFile(dir.filePath("alpha.png"))}});
    check(QTest::qWaitFor([&] { return wallCard->property("artworkOpacity").toReal() == 1; }, 1000),
          "translucent wall cover finishes fading");
    const auto translucentPixel = render().pixelColor(250, 50);
    check(translucentPixel.alpha() == 255 && translucentPixel.red() > 100 && translucentPixel.red() < 125,
          "translucent artwork reveals the dark card backdrop");
    const QColor playingAccent("#63bbef");
    wallCard->setProperty("playingAccentColor", playingAccent);
    wallCard->setProperty("selected", true);
    auto* wallEffect = wallCard->findChild<QObject*>("coverWallImageEffect");
    check(wallEffect && wallEffect->setProperty("shadowStrength", 0.0),
          "isolate backdrop composition from shadow opacity");
    const auto selectedFrame = render();
    check(selectedFrame.pixelColor(210, 50) == playingAccent,
          "the focus border uses the configured playback color before playback state changes");
    const auto expandedPixel = selectedFrame.pixelColor(250, 50);
    check(qAbs(translucentPixel.red() - expandedPixel.red()) <= 1
              && qAbs(translucentPixel.green() - expandedPixel.green()) <= 1
              && qAbs(translucentPixel.blue() - expandedPixel.blue()) <= 1,
          "the merged backdrop matches the expanded card's separate backdrop");
    frame = render();
    check(frame.pixelColor(350, 50) == QColor("#282b3b"), "empty slot draws its card surface without a stale image or placeholder bars");
    check(frame.pixelColor(310, 50) != frame.pixelColor(350, 50), "empty slot retains its visible rectangular frame");
    auto* occlusion = object->property("occlusion").value<QObject*>();
    auto* underlay = object->property("underlay").value<QQuickItem*>();
    check(frame.pixelColor(470, 50) == QColor("#c04020"), "active underlay renders directly");
    occlusion->setProperty("occluded", true);
    for (int i = 0; i < 2; ++i) frame = render();
    check(underlay->isVisible() && frame.pixelColor(470, 50) == QColor("#203040"),
          "occlusion removes normal drawing without changing page visibility");
    check(frame.pixelColor(570, 50) == QColor("#c04020"), "visible glass can still sample an occluded background");
    occlusion->setProperty("occluded", false);
    for (int i = 0; i < 2; ++i) frame = render();
    check(frame.pixelColor(470, 50) == QColor("#c04020"), "removing occlusion restores the original page draw");
    const auto tinted = frame.pixelColor(150, 50);
    check(qAbs(tinted.red() - 88) < 4 && qAbs(tinted.green() - 36) < 4 && qAbs(tinted.blue() - 48) < 4,
          "tint preserves both image alpha and translucent color alpha");
    auto* icon = object->property("icon").value<QObject*>();
    icon->setProperty("tint", QColor("#0000ff"));
    frame = render();
    check(frame.pixelColor(150, 50).blue() > 150 && frame.pixelColor(150, 50).red() < 20,
          "live icon color updates preserve image alpha");
    int rowMismatch = 0, rowMaxDelta = 0, rowFirstX = -1, rowFirstY = -1;
    QColor rowFirstA, rowFirstB;
    for (int y = 0; y < 56; ++y)
        for (int x = 0; x < 380; ++x) {
            const auto upper = frame.pixelColor(10 + x, 110 + y);
            const auto lower = frame.pixelColor(10 + x, 170 + y);
            const int delta = qMax(qMax(qAbs(upper.red() - lower.red()), qAbs(upper.green() - lower.green())),
                                   qAbs(upper.blue() - lower.blue()));
            if (delta > 1) {
                ++rowMismatch;
                if (delta > rowMaxDelta) rowMaxDelta = delta;
                if (rowFirstX < 0) {
                    rowFirstX = x; rowFirstY = y; rowFirstA = upper; rowFirstB = lower;
                }
            }
        }
    if (rowMismatch)
        std::fprintf(stderr, "row slice mismatch: %d pixels, max delta %d, first (%d,%d) %s vs %s\n",
                     rowMismatch, rowMaxDelta, rowFirstX, rowFirstY,
                     qPrintable(rowFirstA.name()), qPrintable(rowFirstB.name()));
    check(rowMismatch == 0, "rows sharing one texture retain identical background details");
    check(frame.pixelColor(170, 135) != QColor("#203040"), "shared row decoration is actually rendered");
    auto* second = object->property("secondSlice").value<QObject*>();
    second->setProperty("source", object->property("selectedTexture"));
    for (int i = 0; i < 2; ++i) frame = render();
    check(frame.pixelColor(170, 195) != frame.pixelColor(170, 135), "selection samples its distinct shared surface");
    const auto selectedPixel = frame.pixelColor(170, 195);
    second->setProperty("source", QVariant::fromValue<QQuickItem*>(nullptr));
    frame = render();
    check(frame.pixelColor(170, 195) == QColor("#203040"), "retiring a sampler source removes its drawing immediately");
    check(textureWarnings.isEmpty(), "a retired sampler cannot synchronize a null texture provider");
    second->setProperty("source", object->property("selectedTexture"));
    for (int i = 0; i < 2; ++i) frame = render();
    check(frame.pixelColor(170, 195) == selectedPixel, "restoring the sampler keeps the same real texture pixels");
    const auto normalPixel = frame.pixelColor(170, 135);
    for (int cycle = 0; cycle < 3; ++cycle) {
        QPointer<QQuickItem> oldTexture = object->property("normalTexture").value<QQuickItem*>();
        object->setProperty("decorationResident", false);
        // Loader 在真实事件循环中通过 DeferredDelete 释放旧 QObject。
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        frame = render();
        check(!oldTexture && !second->findChild<QObject*>("playlistBlurSliceEffect"),
              "shared texture destruction also unloads samplers while retaining layout items");
        check(frame.pixelColor(170, 135) == QColor("#203040") && textureWarnings.isEmpty(),
              "a retained row with an evicted source has no stale draw or texture warning");
        object->setProperty("decorationResident", true);
        second->setProperty("source", object->property("selectedTexture"));
        for (int i = 0; i < 3; ++i) frame = render();
        check(frame.pixelColor(170, 135) == normalPixel && frame.pixelColor(170, 195) == selectedPixel,
              "shared decoration rebuild restores both ordinary and selected row pixels");
    }
    auto* cover = object->property("cover").value<QQuickItem*>();
    cover->setProperty("source", QUrl::fromLocalFile(dir.filePath("alpha.png")));
    QTest::qWait(100);
    frame = render();
    check(frame.pixelColor(50, 50).red() > 130 && frame.pixelColor(50, 50).green() < 200,
          "reused image replaces the prior cover texture");
    check(warnings.isEmpty(), "production shaders introduce no QML warnings");
    // 使用生产磨砂组件验证实际纹理销毁与冷恢复，不依赖软件后端的纯属性检查。
    QQmlComponent glassFixture(&engine);
    glassFixture.setData(QString(R"qml(
import QtQuick
import "%1"
Item {
    width: 200; height: 100
    property alias glass: glass
    Rectangle { id: backdrop; anchors.fill: parent; color: "blue"
        Rectangle { width: parent.width; height: parent.height / 2; color: "red" }
    }
    Oran7BlurCard {
        id: glass
        anchors.fill: parent
        blurSource: backdrop
        textureIdleTimeout: 40
        themeColor: "transparent"; borderWidth: 0; showTopHighlight: false
        saturation: 0; contrast: 0; brightness: 0; blurAmount: .65
        Rectangle { objectName: "retainedGlassContent"; x: 150; y: 75; width: 10; height: 10; color: "white" }
    }
})qml").arg(folder).toUtf8(), QUrl());
    std::unique_ptr<QObject> glassObject(glassFixture.create());
    check(bool(glassObject), "create production blur card for resource retirement");
    auto* glassRoot = qobject_cast<QQuickItem*>(glassObject.get());
    glassRoot->setParentItem(window.contentItem());
    glassRoot->setZ(100);
    auto* glass = glassObject->property("glass").value<QQuickItem*>();
    const auto presentGlass = [&] {
        auto pixels = render();
        // RenderControl 不执行原生 Present；在真实像素回读完成后模拟窗口的提交边界。
        QMetaObject::invokeMethod(&window, "frameSwapped", Qt::DirectConnection);
        return pixels;
    };
    for (int i = 0; i < 5; ++i) frame = presentGlass();
    check(glass->property("presentationReady").toBool(), "blur card warms on actual D3D11 render passes");
    const auto baselineGlass = frame.pixelColor(90, 50);
    check(baselineGlass.red() > 20 && baselineGlass.blue() > 20,
          "production blur really mixes the sharp red/blue background edge");
    QPointer<QObject> retainedContent = glassObject->findChild<QObject*>("retainedGlassContent");
    QPointer<QObject> oldCapture = glassObject->findChild<QObject*>("blurCardSource");
    check(retainedContent && oldCapture, "observe live blur and independent content objects");
    for (int cycle = 0; cycle < 3; ++cycle)
    {
        oldCapture = glassObject->findChild<QObject*>("blurCardSource");
        glassRoot->setVisible(false);
        QTest::qWait(70);
        check(!oldCapture && retainedContent, "idle deadline destroys texture subtree while retaining content");
        frame = presentGlass();
        glassRoot->setVisible(true);
        check(!glass->property("presentationReady").toBool(), "cold blur restore revokes page readiness");
        for (int i = 0; i < 20 && !glass->property("presentationReady").toBool(); ++i)
        {
            QTest::qWait(2);
            frame = presentGlass();
        }
        check(glass->property("presentationReady").toBool() && retainedContent,
              "asynchronous texture rebuild returns ready without recreating page content");
        const auto restored = frame.pixelColor(90, 50);
        check(qAbs(restored.red() - baselineGlass.red()) <= 2 && qAbs(restored.blue() - baselineGlass.blue()) <= 2,
              "warm return preserves the real blur pixels without a flat or empty fallback");
    }
    glassObject.reset();
    frame = render();
    check(warnings.isEmpty(), "texture idle retirement and rebuild introduce no QML or D3D11 warnings");

    // 校验胶囊大圆角磨砂卡片在 D3D11 下由解析 SDF 渲染平滑外轮廓，不出现二值锯齿台阶。
    QQmlComponent pillFixture(&engine);
    pillFixture.setData(QString(R"qml(
import QtQuick
import "%1"
Item {
    width: 300; height: 120
    property alias pill: pill
    Rectangle { id: bg; anchors.fill: parent; color: "#203040" }
    Oran7BlurCard {
        id: pill
        x: 20; y: 20; width: 260; height: 80
        borderRadius: height / 2
        borderWidth: 0
        borderColor: "#44ffffff"
        themeColor: "#c0e8f4ff"
        showTopHighlight: false
        blurSource: bg
        blurEnabled: true
        saturation: 0; contrast: 0; brightness: 0; blurAmount: 0.65
    }
})qml").arg(folder).toUtf8(), QUrl());
    std::unique_ptr<QObject> pillObject(pillFixture.create());
    check(bool(pillObject), "create capsule blur card for edge anti-aliasing check");
    auto* pillRoot = qobject_cast<QQuickItem*>(pillObject.get());
    pillRoot->setParentItem(window.contentItem());
    pillRoot->setZ(101);
    auto* pill = pillObject->property("pill").value<QQuickItem*>();
    for (int i = 0; i < 4; ++i) frame = presentGlass();
    check(bool(pillObject->findChild<QObject*>("blurCardSurface")), "D3D11 blur card renders through analytic SDF surface");
    const int outsideRed = frame.pixelColor(10, 60).red();
    const int insideRed = frame.pixelColor(100, 60).red();
    check(insideRed - outsideRed > 100, "capsule fixture provides strong inside/outside contrast");
    int smoothArcRows = 0;
    for (int y = 26; y <= 46; ++y)
    {
        bool rowHasPartial = false;
        for (int x = 20; x <= 60; ++x)
        {
            const int r = frame.pixelColor(x, y).red();
            if (r > outsideRed + 12 && r < insideRed - 12) { rowHasPartial = true; break; }
        }
        if (rowHasPartial) ++smoothArcRows;
    }
    check(smoothArcRows >= 15, "capsule curved boundary has smooth sub-pixel anti-aliasing instead of binary staircasing");
    pill->setProperty("borderWidth", 1);
    pill->setProperty("themeColor", QColor(255, 255, 255, 8));
    for (int i = 0; i < 3; ++i) frame = presentGlass();
    const int darkBgRed = frame.pixelColor(10, 60).red();
    const int interiorRed = frame.pixelColor(100, 60).red();
    int maxRimRed = 0;
    for (int x = 22; x <= 40; ++x) maxRimRed = qMax(maxRimRed, frame.pixelColor(x, 35).red());
    check(maxRimRed > qMax(darkBgRed, interiorRed) + 25, "SDF surface renders crisp curved border when borderWidth > 0");
    pillObject.reset();
    frame = render();
    check(warnings.isEmpty() && textureWarnings.isEmpty(), "capsule SDF blur card produces no QML or texture warnings");
    object.reset();
    const QString base = QStringLiteral(APP_ROOT);
    engine.rootContext()->setContextProperty("coverPreviewUrls", QStringList{
        QUrl::fromLocalFile(base + "/image/skins/violet/snowfield.png").toString(),
        QUrl::fromLocalFile(base + "/image/default_background.jpg").toString(),
        QUrl::fromLocalFile(base + "/image/Oran7.jpg").toString(),
        QUrl::fromLocalFile(base + "/image/skins/violet/aurora-snowfield.png").toString()});
    QQmlComponent wallFixture(&engine);
    wallFixture.setData(QString(R"qml(
import QtQuick
import "%1"
Oran7CoverWall {
    width: 1135; height: 639
    sourceModel: previewTracks
    currentTrack: ({songId: 1})
    ListModel { id: previewTracks }
    function useCovers(urls) {
        previewTracks.clear()
        for (let i = 0; i < Math.max(32, urls.length); ++i)
            previewTracks.append({trackId: "preview-" + i, songId: i + 1,
                title: ["Snowfield", "Quiet blue", "Afterglow", "Aurora"][i % 4],
                artist: "Oran7 · Preview", cover: urls[i % urls.length]})
    }
    function countArtwork(propertyName) {
        let count = 0
        for (const card of viewportCards)
            if (card.inViewport && card[propertyName]) ++count
        return count
    }
    property int admittedArtwork: 0
    function observeArtworkAdmissions() {
        for (const card of cardRegistry)
            card.presentedArtworkPathChanged.connect(() => ++admittedArtwork)
    }
    Component.onCompleted: useCovers(coverPreviewUrls)
})qml").arg(folder).toUtf8(), QUrl());
    object.reset(wallFixture.create());
    if (!object) for (const auto& error : wallFixture.errors()) std::fprintf(stderr, "%s\n", qPrintable(error.toString()));
    check(bool(object), "full cover map loads production viewport and cards on D3D11");
    qobject_cast<QQuickItem*>(object.get())->setParentItem(window.contentItem());
    QTest::qWait(250);
    for (int i = 0; i < 12; ++i) { QTest::qWait(50); frame = render(); }
    check(frame.save(QStringLiteral(ORAN7_TEST_ARTIFACT_DIR) + "/cover-wall-preview.png"), "save actual WARP cover map preview");
    QStringList gridCovers;
    for (int i = 0; i < 101; ++i) {
        QImage artwork(256, 256, QImage::Format_RGBA8888);
        QPainter painter(&artwork);
        QLinearGradient gradient(0, 0, 256, 256);
        gradient.setColorAt(0, QColor::fromHsv((i * 43) % 360, 150, 190));
        gradient.setColorAt(1, QColor::fromHsv((i * 43 + 60) % 360, 200, 65));
        painter.fillRect(artwork.rect(), gradient);
        painter.setPen(QPen(QColor(255, 255, 255, 70), 4));
        painter.drawEllipse(QPoint(128, 128), 50 + i % 60, 50 + i % 60);
        painter.end();
        const auto path = dir.filePath(QString("grid-cover-%1.png").arg(i));
        check(artwork.save(path), "prepare distinct synthetic covers for dense grid preview");
        gridCovers.append(QUrl::fromLocalFile(path).toString());
    }
    check(QMetaObject::invokeMethod(object.get(), "useCovers", Q_ARG(QVariant, gridCovers)), "replace fixture artwork with dense unique covers");
    const auto countArtwork = [&](const char* propertyName) {
        QVariant result;
        check(QMetaObject::invokeMethod(object.get(), "countArtwork", Q_RETURN_ARG(QVariant, result),
            Q_ARG(QVariant, QString::fromLatin1(propertyName))), "read fixture artwork count");
        return result.toInt();
    };
    check(QTest::qWaitFor([&] { return countArtwork("artworkDecoded") - countArtwork("artworkReady") >= 6; }, 1500),
          "several covers finish decoding while the render-control window is between frames");
    check(QMetaObject::invokeMethod(object.get(), "observeArtworkAdmissions"), "observe actual texture admissions");
    render();
    const int presentedInFrame = object->property("admittedArtwork").toInt();
    check(presentedInFrame > 0 && presentedInFrame <= 4,
          "one stationary scene-graph frame admits at most four new cover textures from the decoded burst");
    object->setProperty("selectedTile", "0,0,1");
    for (int i = 0; i < 12; ++i) { QTest::qWait(50); frame = render(); }
    check(frame.save(QStringLiteral(ORAN7_TEST_ARTIFACT_DIR) + "/cover-wall-grid-preview.png"), "save dense integer grid reflow preview");
    check(warnings.isEmpty(), "whole cover map introduces no D3D11 or QML warnings");
    object.reset();
    // 模拟异步孵化的主窗：QObject parent 是引擎，但不在 applicationEngine.rootObjects() 内。
    previousMessageHandler = qInstallMessageHandler(captureTeardownWarning);
    auto childEngine = std::make_unique<QQmlEngine>();
    QQmlComponent childComponent(childEngine.get());
    childComponent.setData(QString(R"qml(
import QtQuick
import "%1"
Item {
    width: 400; height: 240
    Rectangle { id: background; anchors.fill: parent; color: "#445566" }
    ShaderEffectSource { id: shared; anchors.fill: parent; sourceItem: background; hideSource: true; visible: false }
    Repeater { model: 12
        Oran7PlaylistBlurSlice { width: 100; height: 20; y: index * 20; source: shared }
    }
})qml").arg(folder).toUtf8(), QUrl());
    auto* childRoot = qobject_cast<QQuickItem*>(childComponent.create());
    check(childRoot, "create engine-parented QML sampler tree");
    childRoot->setParent(childEngine.get());
    QQmlEngine::setObjectOwnership(childRoot, QQmlEngine::CppOwnership);
    childRoot->setParentItem(window.contentItem());
    for (int i = 0; i < 3; ++i) frame = render();
    // 与 main 的退出守卫一致：QML 上下文和属性存储仍有效时先释放异步根对象。
    delete childRoot;
    childEngine.reset();
    qInstallMessageHandler(previousMessageHandler);
    check(teardownWarnings.isEmpty(), "engine-parented sampler tree is released before its QML property storage");
    check(textureWarnings.isEmpty(), "texture retirement and restoration introduce no native ShaderEffect warnings");
    control.invalidate();
    std::printf("PASS: %d playlist D3D11 image checks\n", checks);
}
