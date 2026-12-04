#ifndef FFPLAYER_H
#define FFPLAYER_H

#include "FFMsgQueue.h"
#include "FFPlay_Def.h"
#include "Oran7FFmpegDecoderCore.h"        // Oran7FFmpegDecoderCore 已独立成文件
#include "Oran7SdlAudioDevice.h"
#include "Audio/Oran7AudioVolumeRamp.h"
#include "Audio/Oran7AudioTransition.h"

#include <thread>
#include <functional>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>

// 前向声明：仅指针成员引用，避免把平台头/第三方头泄漏进公共头
struct ID3D11Device;
struct sonicStreamStruct;
class Oran7AudioProcessor;
class Oran7AudioParameterQueue;
class Oran7AudioSpectrumTap;

/**
 * @brief Oran7FFplayerCore  播放器核心（ffplay 系移植）：解封装读取线程、播放控制、音视频同步、
 *                   音频输出、seek、变速、消息队列与视频帧刷新编排。
 *                   内部实现细节收进 private 并按领域分组；
 *                   对外只暴露 Oran7MediaPlayer 门面真正使用的 14 个方法 + 消息队列访问器。
 */
class Oran7FFplayerCore
{
public:
    explicit Oran7FFplayerCore();
    ~Oran7FFplayerCore();

    //================= PUBLIC 接口 =================
    int ffp_create();                                               /*! @brief 创建FFPlayer*/
    void ffp_destroy();                                          //销毁FFPlayer
    int ffp_prepare_async_l(char *file_name);      // 获取播放链接，启动总入口stream_open

    int       ffp_start_l();                                          // 开始播放
    int       ffp_pause_l();                                        // 暂停播放
    int       ffp_stop_l();                                           // 终止all stream
    void ffp_fade_out_l(int durationMs = 35); // 仅消息/退役线程调用；停止解码前让实际输出淡出。

    long   ffp_get_duration_l();                              //媒体文件总时长
    long   ffp_get_current_position_l();                 //当前播放位置（整数秒，向下取整）
    double ffp_get_current_position_d();              //当前播放位置（浮点秒，保留小数精度）

    int  ffp_seek_to_l(long msec);                           // seek 接口 - ms
    void ffp_set_playback_rate(float rate);            // 设置倍数rate
    void ffp_update_reqVolum(int value);             // 设置音量

    // =========渲染/设备注入 =========//
    void AddVideoRefreshCallback(std::function<int(const Frame *,AVFrame *)> callback);
    void setD3D11Device(ID3D11Device *dev);                       //外部定义D3D11设备-接口

    // =========音效参数通道 =========//
    // 必须在 ffp_prepare_async_l 之前注入；空队列表示整体旁路。
    void setAudioParameterQueue(std::shared_ptr<Oran7AudioParameterQueue> queue);
    void setAudioSpectrumTap(std::shared_ptr<Oran7AudioSpectrumTap> tap) { audio_spectrum_tap_ = std::move(tap); }

    //================= 消息队列访问器 =================//
    // msg_queue_ 的唯一外部出口（Oran7MediaPlayer 经它收发播放状态消息）
    MessageQueue* ffp_msg_queue() { return &msg_queue_; }

    //================= 变速内部辅助（暂未调用） =================//
    float ffp_get_play_backrate();
    float ffp_get_playback_rate();
    bool  is_normal_playback_rate();
    int   ffp_get_playback_rate_change();
    void  ffp_set_playback_rate_change(int change);

private:
    friend class Oran7FFmpegDecoderCore;   // Oran7FFmpegDecoderCore::audio_thread/video_thread 需访问内部队列与流状态

    // ================== PRIVATE 接口==================//

    int  read_thread();                                    //数据读取线程函数
    static int decode_interrupt_cb(void *ctx)//avformat_open_input read中断回调，避免网络堵塞无法退出
    {
        Oran7FFplayerCore *p = static_cast<Oran7FFplayerCore*>(ctx);
        return p->abort_request.load() ? 1 : 0;
    }
    int  stream_open(const char *file_name);                                // 启动ffplayer总核心入口
    void stream_close();                                                                  // 控制ffplayer All stream close
    int  stream_component_open(int stream_index);                   //打开解码器、创建解码线程、初始化输出
    void stream_component_close(int stream_index);                 //关闭解码线程，释放解码器资源
    int  video_refresh_thread();                                                      // video frame刷新线程启动入口
    void video_refresh(double *remaining_time);                         // video frame 刷新线程函数对象,由入口调用
    void check_play_finished();                                                       // 判断播放结束
    void updateNetworkBuffering();
    void setNetworkBufferingLocked(bool enabled);
    void updateOutputPauseLocked();
    void stream_seek(int64_t pos, int64_t rel, int seek_by_bytes); // seek 请求 由公共接口 ffp_seek_to_l处理调用

    //==== 音视频同步 ====
    int    get_master_sync_type();
    double get_master_clock();                                  //获取主时钟的当前时间戳

    /*计算上一帧需要持续的duration,校正算法，用于音视频同步，在video_refresh中*/
    double vp_duration(Frame *vp, Frame *nextvp)
    {
        if (vp->serial == nextvp->serial)                       // 同一播放序列，序列连续的情况下
        {
            double duration = nextvp->pts - vp->pts;
            if (isnan(duration)                                         // duration 数值异常
                || duration <= 0                                         // pts值没有递增时
                || duration > max_frame_duration             // 超过了最大帧范围
                )
                return vp->duration / pf_playback_rate;	 /* 异常时以帧时间为基准(1秒/帧率) */
            else
                return duration / pf_playback_rate;          //使用两帧pts差值计算duration，一般情况下也是走的这个分支
        }
        else
            return 0.0;                                                      // 不同播放序列, 序列不连续则直接返回0
    }
    /*计算前一帧应该延迟多少,同步策略*/
    double compute_target_delay(double delay,Frame *last_vp,Frame *vp);
    /*更新视频时钟pts*/
    void update_video_pts(double pts, int64_t pos, int serial);
    int  toggle_pause_(int pause_on);                         //触发一次播放/暂停请求

    //==== 音频输出 ====
    int  audio_open(AVChannelLayout wanted_channel_layout,
                    int wanted_nb_channels, int wanted_sample_rate,
                    struct AudioParams *audio_hw_params);
    void audio_close();
    // 音频重采样/变速处理
    static int  audio_resample_frame(Oran7FFplayerCore *is);
    // SDL 音频回调
    static void sdl_audio_callback(void *opaque, Uint8 *stream, int len);
    // 按当前输出格式应用音量斜坡；source 可为空（静音）。
    void applyVolumeToStream(Uint8 *stream, const Uint8 *source, int bytes) noexcept;

    //==== 硬件加速（D3D11/Qt 设备注入） ====
    bool initialize_hardware_acceleration(const AVCodec* codec);//初始化硬件加速
    bool create_hw_device_ctx_from_qt_device();//兼容qt6的d3d11设备渲染设备创建方案
    // 视频硬件协商回调：供 avctx->get_format 使用（FFmpeg 固定签名回调，故为 static）
    static enum AVPixelFormat get_hw_format(AVCodecContext *ctx, const enum AVPixelFormat *pix_fmts);

    //==== 变速内部 ====
    int get_target_frequency();
    int get_target_channels();

    // ================== PRIVATE Parameters ==================//

    std::mutex outputPauseMutex;
    bool userPaused = true;
    bool buffering = false;
    bool playedNetworkStream = false;
    bool networkInput = false;
    bool liveInput = false;
    std::atomic_bool paused{true};
    std::atomic_bool audioStarved{false};
    std::atomic_bool resetVideoTimer{false};
    std::atomic_bool inputFailed{false};
    int64_t videoEmptySince = 0; // 仅视频刷新线程使用
    double lastVideoFrameDuration = 0;

    int framedrop = -1;
    int frame_drops_late = 0;
    int m_videoDiscardedSerial = 0;
    int m_lastReportedDrops = 0;
    int64_t m_lastVideoReportUs = 0;

    std::atomic_bool eof{false};
    std::atomic_bool Audio_EOF{false};
    std::atomic_bool Video_EOF{false};
    std::atomic_bool All_finished_{false};


    int av_sync_type = AV_SYNC_AUDIO_MASTER;// 音视频同步类型, 默认audio master
    Clock audclk;                               // 音频时钟
    Clock vidclk;                                // 视频时钟
    double audio_clock = NAN;           // 当前音频帧 PTS 加持续时间，单位秒
    int    audio_clock_serial;             // 播放序列，seek可改变此值, 解码后保存
    double last_frame_timer;           // 记录最后一帧视频的播放的时刻
    double max_frame_duration;    // 一帧最大间隔. above this, we consider the jump a timestamp discontinuity
    int64_t audio_callback_time = 0; //用于sdl_audio_callback时钟同步


    FrameQueue pictq;             // 视频Frame队列
    FrameQueue sampq;          // 采样Frame队列
    PacketQueue audioq{};       // 音频 packet 队列
    PacketQueue videoq{};       // 视频 packet 队列
    std::atomic<int> abort_request{0};// 各个数据缓存队列退出请求标志


    AVFormatContext *ic = NULL;              //输入文件AVFormat上下文
    AVStream *audio_st = NULL;              // 音频流
    AVStream *video_st = NULL;              // 视频流
    int audio_stream = -1;                       //AVFormatContext *ic中音频流索引
    int video_stream = -1;                       //AVFormatContext *ic中视频流索引


    Oran7FFmpegDecoderCore auddec;             // 音频解码器
    Oran7FFmpegDecoderCore viddec;              // 视频解码器

    std::thread *read_thread_ = nullptr;                    // 数据读取线程
    std::thread *video_refresh_thread_ = NULL; //视频刷新线程，函数对象
    std::thread *network_tick_thread_ = nullptr; // 纯音频网络流的缓冲状态 tick

    char *input_filename_ = nullptr;                       // 播放文件资源


    bool sureHaveVideo=false;                          // 是否启用video stream（music player for false）
    std::function<int(const Frame * , AVFrame *)> video_refresh_callback_ = NULL; // 外部视频刷新线程回调函数对象，由外部约定


    std::atomic_bool seek_req{false};
    int64_t seek_rel = 10;
    int64_t seek_flags = 0;
    int64_t seek_pos = 0;  // seek的位置


    float pf_playback_rate = 1.0;               // 播放速率
    int   pf_playback_rate_changed = 0;   // 播放速率改变
    sonicStreamStruct *audio_speed_convert = nullptr;


    Oran7SdlAudioDevice m_audioDevice; // 独占设备，暂停/关闭串行；未打开时无效，销毁自动关闭。
    struct AudioParams audio_src{};           // 音频解码后的frame参数
    struct AudioParams audio_tgt{};           // SDL支持的音频参数，重采样转换：audio_src->audio_tgt
    struct SwrContext *swr_ctx  = NULL;  // 音频重采样context
    int   audio_hw_buf_size = 0;              // SDL音频缓冲区的大小(字节为单位)
    int   audio_write_buf_size;                //向SDL音频缓冲区实际写入的数据大小
    uint8_t *audio_buf = NULL;               // 指向待播放的一帧音频数据，指向的数据区将被拷入SDL音频缓冲区
    uint8_t *audio_buf1 = NULL;             // 指向重采样后的稳定数据（A0：不再借用解码帧）
    uint8_t *audio_sonic_buf = NULL;        // 变速输出缓冲，与输入 audio_buf 完全分离
    uint8_t *audio_dsp_buf = NULL;          // 音效处理输出，避免与 Sonic/输入缓冲复用
    unsigned int audio_buf_size = 0;      // 待播放的一帧音频数据(audio_buf指向)的大小
    unsigned int audio_buf1_size = 0;    // 申请到的音频缓冲区audio_buf1的实际尺寸
    unsigned int audio_sonic_buf_size = 0; // 申请到的音频缓冲区audio_sonic_buf的实际尺寸
    unsigned int audio_dsp_buf_size = 0;   // 申请到的音频缓冲区audio_dsp_buf的实际尺寸
    int audio_buf_index = 0;                  // 当前音频帧中已拷入 SDL 音频缓冲区的字节数

    // A0-3：浮点/整数音量斜坡；目标来自 audio_volume（0…SDL_MIX_MAXVOLUME）。
    Oran7AudioVolumeRamp audio_volume_ramp_;
    Oran7AudioTransition audio_transition_;
    std::atomic_bool audio_output_ready_{false};

    // A0：每播放器独立的参数通道与处理器；seek 用代际号清理旧 PCM/滤波历史。
    std::shared_ptr<Oran7AudioParameterQueue> audio_parameter_queue_;
    std::shared_ptr<Oran7AudioSpectrumTap> audio_spectrum_tap_;
    std::unique_ptr<Oran7AudioProcessor> audio_processor_;
    std::atomic<std::uint32_t> audio_discontinuity_{0};
    std::uint32_t audio_seen_discontinuity_ = 0;

    std::atomic<int> audio_volume=DEFAULT_VOLUM_SIZE; //音量
    int startup_volume = DEFAULT_VOLUM_SIZE; // 起始音量


    MessageQueue msg_queue_;                           //消息队列实例，由FFPlayer管理


    enum AVHWDeviceType hw_type=AV_HWDEVICE_TYPE_NONE;
    bool Use_Hardware=false;                                       //是否启用硬件加速
    AVBufferRef *hw_device_ctx_buffer_ref=nullptr;     //硬件设备上下文
    ID3D11Device* m_qtDevice = nullptr;                      //D3D11设备存储


    Oran7FFplayerCore(Oran7FFplayerCore&)=delete;
    Oran7FFplayerCore& operator=(Oran7FFplayerCore&)=delete;
};

//=================FFPlayer操作消息队列方法================//
inline static void ffp_notify_msg(Oran7FFplayerCore *ffp, int what) {
    msg_queue_put_simple(ffp->ffp_msg_queue(), what, 0, 0);
}

inline static void ffp_notify_msg(Oran7FFplayerCore *ffp, int what, int arg1) {
    msg_queue_put_simple(ffp->ffp_msg_queue(), what, arg1, 0);
}

inline static void ffp_notify_msg(Oran7FFplayerCore *ffp, int what, int arg1, int arg2) {
    msg_queue_put_simple(ffp->ffp_msg_queue(), what, arg1, arg2);
}

inline static void ffp_notify_msg(Oran7FFplayerCore *ffp, int what, int arg1, int arg2, void *obj, int obj_len) {
    msg_queue_put_simple(ffp->ffp_msg_queue(), what, arg1, arg2, obj, obj_len);
}

inline static void ffp_remove_msg(Oran7FFplayerCore *ffp, int what) {
    msg_queue_remove(ffp->ffp_msg_queue(), what);
}

#endif // FFPLAYER_H
