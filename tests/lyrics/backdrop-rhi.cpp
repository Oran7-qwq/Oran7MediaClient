#include <QGuiApplication>
#include <QQuickRenderControl>
#include <QQuickWindow>
#include <QQuickGraphicsDevice>
#include <QQuickRenderTarget>
#include <QQuickItem>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QTest>
#include <rhi/qrhi.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <memory>
#include <cstdio>

using Microsoft::WRL::ComPtr;
static int checks = 0;
static void check(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
    ++checks;
}

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "rhi");
    qputenv("QSG_RHI_BACKEND", "d3d11");
    QQuickWindow::setSceneGraphBackend("rhi");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Direct3D11);
    QGuiApplication app(argc, argv);
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    check(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                    nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)), "create isolated WARP device");
    QQuickRenderControl control;
    QQuickWindow window(&control);
    window.setGraphicsDevice(QQuickGraphicsDevice::fromDeviceAndContext(device.Get(), context.Get()));
    const QSize targetSize(360, 240);
    window.setGeometry(QRect(QPoint(), targetSize));
    window.setColor(Qt::red);
    check(control.initialize(), "initialize offscreen D3D11 scene graph");
    auto* rhi = control.rhi();
    std::unique_ptr<QRhiTexture> output(rhi->newTexture(QRhiTexture::RGBA8, targetSize, 1,
        QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
    check(output->create(), "create readback target");
    std::unique_ptr<QRhiRenderBuffer> depth(rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, targetSize, 1));
    check(depth->create(), "create stencil target");
    QRhiTextureRenderTargetDescription description{QRhiColorAttachment(output.get())};
    description.setDepthStencilBuffer(depth.get());
    std::unique_ptr<QRhiTextureRenderTarget> target(rhi->newTextureRenderTarget(description));
    std::unique_ptr<QRhiRenderPassDescriptor> pass(target->newCompatibleRenderPassDescriptor());
    target->setRenderPassDescriptor(pass.get());
    check(target->create(), "create render target");
    window.setRenderTarget(QQuickRenderTarget::fromRhiRenderTarget(target.get()));

    QQmlEngine engine;
    QStringList warnings;
    QObject::connect(&engine, &QQmlEngine::warnings, [&](const QList<QQmlError>& errors) {
        for (const auto& error : errors) { warnings.append(error.toString()); std::fprintf(stderr, "%s\n", qPrintable(error.toString())); }
    });
    QQmlComponent fixture(&engine);
    const auto folder = QUrl::fromLocalFile(QStringLiteral(APP_ROOT) + "/src/qml/Components/Oran7GlobalComponents").toString();
    fixture.setData(QString(R"qml(
import QtQuick
import "%1"
Item {
    id: root
    width: 320; height: 180
    property alias backdrop: backdrop
    Rectangle { id: background; x: 1000; width: root.width; height: root.height; color: "#284fbc" }
    Oran7LyricsBackdrop {
        id: backdrop
        anchors.fill: parent
        backgroundSource: background
        themeColor: "transparent"
        saturation: 0; brightness: 0; contrast: 0
    }
})qml").arg(folder).toUtf8(), QUrl());
    std::unique_ptr<QObject> object(fixture.create());
    if (!object) for (const auto& error : fixture.errors()) std::fprintf(stderr, "%s\n", qPrintable(error.toString()));
    check(bool(object), "load actual production backdrop");
    auto* root = qobject_cast<QQuickItem*>(object.get());
    root->setParentItem(window.contentItem());
    auto* backdrop = object->property("backdrop").value<QObject*>();
    check(backdrop, "access real sampling state");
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
        check(readback.pixelSize == targetSize && !readback.data.isEmpty(), "read actual D3D11 frame");
        return QImage(reinterpret_cast<const uchar*>(readback.data.constData()), targetSize.width(), targetSize.height(), QImage::Format_RGBA8888).copy();
    };
    const auto covered = [&](const QImage& frame) {
        // 红色为背后的主 GUI，蓝色为合成背景；每帧检查中心和四个内角。
        for (const auto point : {QPoint(12, 12), QPoint(int(root->width())-12, 12),
                                QPoint(12, int(root->height())-12), QPoint(int(root->width())-12, int(root->height())-12),
                                QPoint(int(root->width())/2, int(root->height())/2)}) {
            const auto color = frame.pixelColor(point);
            if (color.red() > 180 && color.green() < 60) {
                std::fprintf(stderr, "transparent backdrop at (%d,%d), frame color=%s\n", point.x(), point.y(), qPrintable(color.name()));
                check(false, "resize frame must never expose the underlying GUI");
            }
            check(color.alpha() == 255, "backdrop remains opaque");
        }
    };
    QImage frame;
    for (int i = 0; i < 4; ++i) frame = render();
    check(frame.pixelColor(160,90).blue() > 130, "real blur pipeline displays the synthetic source");
    const auto allocation = backdrop->property("sampleSize").toSize();
    // 最大化还原时，源已缩小，之前排队的采样仍可能在几何防抖结束前执行。
    // 检查背景内容铺满，不能只检查不透明度（实色底板会掩盖旧采样矩形的错误）。
    auto* capture = object->findChild<QQuickItem*>("lyricsBackdropCapture");
    check(capture, "access actual shader capture");
    backdrop->setProperty("transitionActive", true);
    root->setSize(QSizeF(120, 80));
    check(QMetaObject::invokeMethod(capture, "scheduleUpdate"), "simulate an already queued capture during restore");
    for (int i = 0; i < 3; ++i) {
        frame = render();
        covered(frame);
        check(frame.pixelColor(100,60).blue() > 130,
              "pending restore capture still samples the entire resized source, not an old oversized rectangle");
    }
    backdrop->setProperty("transitionActive", false);
    root->setSize(QSizeF(320, 180));
    QTest::qWait(150);
    for (int i = 0; i < 3; ++i) frame = render();
    for (const auto size : {QSizeF(340, 205), QSizeF(280, 220), QSizeF(335, 160), QSizeF(210, 225)}) {
        root->setSize(size);
        frame = render();
        covered(frame);
        QTest::qWait(150);
        for (int i = 0; i < 4; ++i) { frame = render(); covered(frame); }
        check(backdrop->property("sampleSize").toSize() == allocation, "resizing never reallocates capture or blur textures");
        check(frame.pixelColor(100,90).blue() > 130, "blur stays enabled after sampling updates");
    }
    auto* source = backdrop->property("backgroundSource").value<QQuickItem*>();
    check(source, "synthetic background source is available");
    backdrop->setProperty("backgroundSource", QVariant::fromValue<QQuickItem*>(nullptr));
    for (int i = 0; i < 3; ++i) { frame = render(); covered(frame); }
    check(frame.pixelColor(100,90) == QColor("#201e29"), "missing source keeps the opaque lyric surface rather than the main GUI");
    backdrop->setProperty("backgroundSource", QVariant::fromValue(source));
    QTest::qWait(150);
    for (int i = 0; i < 3; ++i) { frame = render(); covered(frame); }
    check(frame.pixelColor(100,90).blue() > 130, "restored background replaces the fallback");
    check(backdrop->property("samplingLive").toBool(), "opening-compatible mode samples continuously");
    // 模拟打开期间主背景持续变化：不手工 scheduleUpdate，不等待动画结束。
    // 每步必须显示当前源，不能一直保留点击时的那一帧。
    for (int i = 0; i < 5; ++i) {
        const QColor color(40 + i * 9, 90 + i * 8, 210 - i * 7);
        source->setProperty("color", color);
        frame = render();
        const auto actual = frame.pixelColor(100,90);
        check(qAbs(actual.red() - color.red()) <= 2 && qAbs(actual.green() - color.green()) <= 2
                  && qAbs(actual.blue() - color.blue()) <= 2,
              "live backdrop follows every source update before transition completion");
        check(backdrop->property("sampleSize").toSize() == allocation,
              "live opening updates reuse the existing capture and blur texture dimensions");
    }
    check(warnings.isEmpty(), "D3D11 backdrop has no QML warnings");
    object.reset();
    control.invalidate();
    std::printf("PASS: %d D3D11 backdrop checks\n", checks);
}
