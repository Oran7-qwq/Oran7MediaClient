#pragma once
#include <QQuickItem>
#include <QQuickWindow>
#include <QPointer>
#include <QMutex>
#include <QMutexLocker>
#include <functional>
#include <memory>
#include <utility>
#include <QDebug>
#include <d3d11.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
extern "C" {
#include <libavutil/frame.h>
#include <libavutil/buffer.h>
}
#define INFO_LOG qDebug()
#define WARNING_LOG qWarning()
struct Oran7VideoInfo { QString fillModeName, sourceTag; };
inline QVariantMap Oran7VideoInfo_To_QVariantMap(const Oran7VideoInfo& i) { return {{"sourceTag",i.sourceTag}}; }
class D3D11DeviceProvider : public QObject {
 Q_OBJECT
public:
 static D3D11DeviceProvider* instance() { static D3D11DeviceProvider p; return &p; }
 void attachWindow(QQuickWindow*) {}
 ID3D11Device* acquireDevice() { return nullptr; }
signals:
 void deviceReady();
};
class D3D11VideoItem : public QQuickItem {
 Q_OBJECT
public:
 explicit D3D11VideoItem(QQuickItem* parent = nullptr) : QQuickItem(parent) { mailbox->receiver = this; }
 ~D3D11VideoItem() override {
   QMutexLocker lock(&mailbox->mutex);
   mailbox->receiver = nullptr;
   av_frame_free(&mailbox->latest);
 }
 std::function<void(AVFrame*)> frameSubmitter() const {
   const auto state = mailbox;
   return [state](AVFrame* frame) {
     QMutexLocker lock(&state->mutex);
     if (!state->receiver) { av_frame_free(&frame); return; }
     av_frame_free(&state->latest);
     state->latest = frame;
     if (!state->scheduled) {
       state->scheduled = true;
       QMetaObject::invokeMethod(state->receiver, [state] {
         QMutexLocker guard(&state->mutex);
         state->scheduled = false;
         if (state->receiver && state->latest)
           state->receiver->submitFrame(std::exchange(state->latest, nullptr));
       }, Qt::QueuedConnection);
     }
   };
 }
 std::function<void()> frameDiscarder() const {
   const auto state = mailbox;
   return [state] { QMutexLocker lock(&state->mutex); av_frame_free(&state->latest); };
 }
 int pendingWidth() const {
   QMutexLocker lock(&mailbox->mutex);
   return mailbox->latest ? mailbox->latest->width : 0;
 }
 int received=0, lastWidth=0;
 QRectF rect;
 void submitFrame(AVFrame* frame) { ++received; lastWidth=frame->width; av_frame_free(&frame); }
 void renderBlackFrame() {}
 void setContentRect(const QRectF& r) { rect=r; }
private:
 struct Oran7FixtureMailbox {
   QMutex mutex;
   D3D11VideoItem* receiver = nullptr;
   AVFrame* latest = nullptr;
   bool scheduled = false;
   ~Oran7FixtureMailbox() { av_frame_free(&latest); }
 };
 std::shared_ptr<Oran7FixtureMailbox> mailbox = std::make_shared<Oran7FixtureMailbox>();
signals:
 void sourceSizeChanged(int,int);
 void sendVideoFrameInfo(Oran7VideoInfo);
};
