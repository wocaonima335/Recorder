#include "ffvencoder.h"
#include "queue/ffvpacketqueue.h"

#include <QCryptographicHash>
#include <QtGlobal>
#include <iostream>
#include <thread>


namespace {
QByteArray framePlaneMd5(const AVFrame *frame)
{
    if (!frame || frame->format != AV_PIX_FMT_YUV420P || frame->width <= 0 || frame->height <= 0) {
        return {};
    }

    QCryptographicHash md5(QCryptographicHash::Md5);
    for (int row = 0; row < frame->height; ++row) {
        md5.addData(reinterpret_cast<const char *>(frame->data[0] + row * frame->linesize[0]), frame->width);
    }
    for (int row = 0; row < frame->height / 2; ++row) {
        md5.addData(reinterpret_cast<const char *>(frame->data[1] + row * frame->linesize[1]), frame->width / 2);
    }
    for (int row = 0; row < frame->height / 2; ++row) {
        md5.addData(reinterpret_cast<const char *>(frame->data[2] + row * frame->linesize[2]), frame->width / 2);
    }
    return md5.result().toHex();
}
}
FFVEncoder::FFVEncoder() {}

FFVEncoder::~FFVEncoder()
{
    close();
}

void FFVEncoder::init(FFVPacketQueue *pktQueue_)
{
    pktQueue = pktQueue_;
}

void FFVEncoder::close()
{
    std::lock_guard<std::mutex> lock(mutex);
    if (codecCtx)
    {
        avcodec_free_context(&codecCtx);
        codecCtx = nullptr;
    }

    if (vPars)
    {
        delete vPars;
        vPars = nullptr;
    }

    lastPts = -1;
}

void FFVEncoder::wakeAllThread()
{
    requestAbort();
}

void FFVEncoder::requestDrainStop()
{
    qDebug() << "[FFVEncoder] requestDrainStop";
}

void FFVEncoder::requestAbort()
{
    qDebug() << "[FFVEncoder] requestAbort";
    if (pktQueue)
    {
        pktQueue->close(MediaQueueCloseReason::RequestedStop);
    }
}

int FFVEncoder::encode(AVFrame *frame, int streamIndex, int64_t pts, AVRational timeBase)
{
    Q_UNUSED(timeBase);

    if (codecCtx == nullptr)
    {
        std::cout << "nullptr" << std::endl;
        return 0;
    }

    if (frame == nullptr)
    {
        int ret = avcodec_send_frame(codecCtx, nullptr);
        if (ret < 0 && ret != AVERROR_EOF)
        {
            printError(ret);
            return -1;
        }

        AVPacket *pkt = av_packet_alloc();
        if (!pkt)
        {
            return -1;
        }

        while (true)
        {
            ret = avcodec_receive_packet(codecCtx, pkt);
            if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF)
            {
                break;
            }
            if (ret < 0)
            {
                printError(ret);
                av_packet_free(&pkt);
                return -1;
            }

            pkt->stream_index = streamIndex;
            pktQueue->enqueue(pkt);
            av_packet_unref(pkt);
        }

        av_packet_free(&pkt);
        return 0;
    }

    // // 鎬ц兘鐩戞帶寮€濮?
    // auto encodeStart = std::chrono::steady_clock::now();

    static qint64 s_lastInputMd5LogMs = 0;
    frame->pts = pts; // 灏嗚绠楀ソ鐨?PTS 鍐欏埌 AVFrame 涓婏紝浜ょ粰缂栫爜鍣?
    qDebug() << "[FFVEncoder]:encode pts :" << pts;
    const qint64 nowMs = av_gettime_relative() / 1000;
    if (nowMs - s_lastInputMd5LogMs >= 500) {
        s_lastInputMd5LogMs = nowMs;
        qDebug().noquote() << "[EncoderInputMd5]" << "pts=" << pts << "md5=" << framePlaneMd5(frame);
    }
    qDebug() << "[VEnc] before send_frame";

    int ret = avcodec_send_frame(codecCtx, frame);
    qDebug() << "[VEnc] after send_frame ret=" << ret;
    if (ret < 0)
    {
        printError(ret);
        return -1;
    }

    AVPacket *pkt = av_packet_alloc();
    if (!pkt)
    {
        return -1;
    }

    while (true)
    {
        ret = avcodec_receive_packet(codecCtx, pkt);
        qDebug() << "[VEnc] receive_packet ret=" << ret;
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF)
        {
            break;
        }
        if (ret < 0)
        {
            printError(ret);
            av_packet_free(&pkt);
            return -1;
        }

        pkt->stream_index = streamIndex;
        pktQueue->enqueue(pkt);
        av_packet_unref(pkt);
    }

    av_packet_free(&pkt);

    return 0;
}

void FFVEncoder::finish(int streamIndex)
{
    encode(nullptr, streamIndex, AV_NOPTS_VALUE, codecCtx ? codecCtx->time_base : AVRational{0, 1});
    if (pktQueue) {
        pktQueue->sendFinish();
    }
}

AVCodecContext *FFVEncoder::getCodecCtx()
{
    return codecCtx;
}

FFVEncoderPars *FFVEncoder::getEncoderPars()
{
    return vPars;
}

void FFVEncoder::printError(int ret)
{
    char errorBuffer[AV_ERROR_MAX_STRING_SIZE];
    int res = av_strerror(ret, errorBuffer, sizeof errorBuffer);
    if (res < 0)
    {
        qDebug() << "Unknow Error!";
    }
    else
    {
        qDebug() << "Error:" << errorBuffer;
    }
}

void FFVEncoder::initVideo(AVFrame *frame, AVRational fps)
{
    std::lock_guard<std::mutex> lock(mutex);
    resetPtsClock();

    // 鍙傛暟楠岃瘉
    if (!frame || frame->width <= 0 || frame->height <= 0)
    {
        std::cerr << "Invalid frame parameters!" << std::endl;
        return;
    }

    // 娓呯悊鏃у弬鏁帮紙闃叉鍐呭瓨娉勬紡锛?
    if (vPars)
    {
        delete vPars;
        vPars = nullptr;
    }

    // 鍒濆鍖栫紪鐮佸弬鏁?
    vPars = new FFVEncoderPars();
    vPars->width = frame->width;
    vPars->height = frame->height;
    vPars->videoFmt = AV_PIX_FMT_YUV420P;
    vPars->frameRate = fps;

    // 鏍规嵁鍒嗚鲸鐜囨櫤鑳借缃爜鐜?
    int pixelCount = vPars->width * vPars->height;
    if (pixelCount > 1920 * 1080)
    {                                      // 1080p浠ヤ笂
        vPars->biteRate = 4 * 1024 * 1024; // 4Mbps
    }
    else if (pixelCount > 1280 * 720)
    {                                      // 720p浠ヤ笂
        vPars->biteRate = 2 * 1024 * 1024; // 2Mbps
    }
    else
    {
        vPars->biteRate = 1 * 1024 * 1024; // 1Mbps
    }

    // 缂栫爜鍣ㄩ€夋嫨锛堜紭鍏堢‖浠剁紪鐮佸櫒锛屼絾娣诲姞鍙敤鎬ф祴璇曪級
    const AVCodec *codec = nullptr;
    std::string encoderName;
    bool useHardwareEncoder = false;

    // 瀹氫箟缂栫爜鍣ㄥ€欓€夊垪琛紙鎸変紭鍏堢骇鎺掑簭锛?
    struct EncoderCandidate
    {
        const char *name;
        const char *description;
        bool isHardware;
    };

    EncoderCandidate candidates[] = {
        {"libx264", "Software H264", false},
        {"h264_nvenc", "NVIDIA NVENC", true},
        {"h264_amf", "AMD AMF", true},
        {"h264_qsv", "Intel QSV", true},
        {nullptr, nullptr, false}};

    // 閫愪釜娴嬭瘯缂栫爜鍣ㄥ彲鐢ㄦ€?
    for (int i = 0; candidates[i].name != nullptr; i++)
    {
        codec = avcodec_find_encoder_by_name(candidates[i].name);
        if (codec)
        {
            // 鍒涘缓涓存椂缂栫爜鍣ㄤ笂涓嬫枃鏉ユ祴璇曞彲鐢ㄦ€?
            AVCodecContext *testCtx = avcodec_alloc_context3(codec);
            if (testCtx)
            {
                // 璁剧疆鍩烘湰鍙傛暟杩涜娴嬭瘯
                testCtx->width = 1280;
                testCtx->height = 720;
                testCtx->pix_fmt = AV_PIX_FMT_YUV420P;
                testCtx->time_base = {1, 30};
                testCtx->framerate = {30, 1};
                testCtx->bit_rate = 1000000;

                // 灏濊瘯鎵撳紑缂栫爜鍣紙涓嶄娇鐢ㄥ鏉傞€夐」锛?
                int testRet = avcodec_open2(testCtx, codec, nullptr);
                avcodec_free_context(&testCtx);

                if (testRet >= 0)
                {
                    encoderName = candidates[i].description;
                    useHardwareEncoder = candidates[i].isHardware;
                    std::cout << "Selected encoder: " << encoderName
                              << " (" << candidates[i].name << ")" << std::endl;
                    qDebug() << "[VEnc] selected encoder" << candidates[i].name
                             << "hardware=" << candidates[i].isHardware;
                    break;
                }
                else
                {
                    std::cout << "Encoder " << candidates[i].name
                              << " found but failed to initialize, trying next..." << std::endl;
                    codec = nullptr;
                }
            }
            else
            {
                std::cout << "Failed to allocate context for " << candidates[i].name << std::endl;
                codec = nullptr;
            }
        }
        else
        {
            std::cout << "Encoder " << candidates[i].name << " not found" << std::endl;
        }
    }

    if (!codec)
    {
        std::cerr << "Find H264 Codec Fail !" << std::endl;
        delete vPars;
        vPars = nullptr;
        return;
    }

    // 娓呯悊鏃х紪鐮佸櫒涓婁笅鏂?
    if (codecCtx)
    {
        avcodec_free_context(&codecCtx);
    }

    codecCtx = avcodec_alloc_context3(codec);
    if (!codecCtx)
    {
        std::cerr << "Alloc CodecCtx Fail !" << std::endl;
        delete vPars;
        vPars = nullptr;
        return;
    }

    // 缁熶竴鐨勭紪鐮佸櫒鍙傛暟閰嶇疆
    codecCtx->width = vPars->width;
    codecCtx->height = vPars->height;
    codecCtx->bit_rate = vPars->biteRate;
    codecCtx->rc_max_rate = vPars->biteRate * 1.2; // 鍏佽20%鐨勭爜鐜囨尝鍔?
    codecCtx->rc_buffer_size = vPars->biteRate;    // 鍑忓皬缂撳啿鍖轰互闄嶄綆寤惰繜
    codecCtx->framerate = vPars->frameRate;
    codecCtx->time_base = av_inv_q(vPars->frameRate); // 绛夊悓浜?{fps.den, fps.num}
    codecCtx->pix_fmt = vPars->videoFmt;
    codecCtx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

    // 鏍规嵁缂栫爜鍣ㄧ被鍨嬩紭鍖栭厤缃?
    if (useHardwareEncoder)
    {
        // 纭欢缂栫爜鍣ㄤ紭鍖栭厤缃?
        codecCtx->gop_size = 60;    // 纭欢缂栫爜鍣ㄥ彲浠ュ鐞嗘洿澶х殑GOP
        codecCtx->max_b_frames = 0; // 绠€鍖栭厤缃紝涓嶄娇鐢˙甯?

        // 纭欢缂栫爜鍣ㄩ€氬父涓嶉渶瑕佸绾跨▼
        codecCtx->thread_count = 1;
        codecCtx->thread_type = 0;
    }
    else
    {
        // 杞欢缂栫爜鍣ㄤ綆寤惰繜閰嶇疆
        codecCtx->gop_size = 30;    // 鍑忓皬GOP浠ラ檷浣庡欢杩?
        codecCtx->max_b_frames = 0; // 鏃燘甯т互鍑忓皯寤惰繜
        codecCtx->flags |= AV_CODEC_FLAG_LOW_DELAY;

        // 杞欢缂栫爜鍣ㄥ绾跨▼浼樺寲 - 浣跨敤鏇村绾跨▼
        int thread_count = std::thread::hardware_concurrency();
        codecCtx->thread_count = std::max(1, std::min(thread_count, 16)); // 鏈€澶?6绾跨▼
        codecCtx->thread_type = FF_THREAD_FRAME;                          // 鍙娇鐢ㄥ抚绾у苟琛岋紝閬垮厤slice骞惰鐨勫紑閿€

        // 璁剧疆缂栫爜鍣ㄧ壒瀹氱殑绾跨▼鍙傛暟
        codecCtx->slices = codecCtx->thread_count; // 姣忎釜绾跨▼涓€涓猻lice
    }

    // 閫氱敤鎬ц兘浼樺寲
    codecCtx->keyint_min = codecCtx->gop_size;

    // 璐ㄩ噺涓庨€熷害骞宠　 - 涓鸿蒋浠剁紪鐮佸櫒浼樺寲
    if (useHardwareEncoder)
    {
        codecCtx->qmin = 10;
        codecCtx->qmax = 40;
        codecCtx->max_qdiff = 4;
    }
    else
    {
        // 杞欢缂栫爜鍣細鏀惧璐ㄩ噺闄愬埗浠ユ彁鍗囬€熷害
        codecCtx->qmin = 18; // 鎻愰珮鏈€灏忚川閲忓€?
        codecCtx->qmax = 45; // 鎻愰珮鏈€澶ц川閲忓€?
    }

    AVDictionary *codec_options = nullptr;

    // 鏍规嵁缂栫爜鍣ㄧ被鍨嬭缃笓鐢ㄩ€夐」锛堢畝鍖栫増鏈級
    if (useHardwareEncoder)
    {
        if (strstr(codec->name, "nvenc"))
        {
            // NVENC 鍩虹閫夐」
            av_dict_set(&codec_options, "preset", "fast", 0); // 浣跨敤鏇村吋瀹圭殑棰勮
            av_dict_set(&codec_options, "rc", "cbr", 0);      // 鎭掑畾鐮佺巼
        }
        else if (strstr(codec->name, "amf"))
        {
            // AMD AMF 鍩虹閫夐」
            av_dict_set(&codec_options, "quality", "speed", 0); // 閫熷害浼樺厛
            av_dict_set(&codec_options, "rc", "cbr", 0);        // 鎭掑畾鐮佺巼
        }
        else if (strstr(codec->name, "qsv"))
        {
            // Intel QSV 鍩虹閫夐」
            av_dict_set(&codec_options, "preset", "fast", 0); // 蹇€熼璁?
        }
    }
    else
    {
        // 杞欢缂栫爜鍣ㄩ珮閫熼€夐」
        av_dict_set(&codec_options, "preset", "ultrafast", 0); // 鏈€蹇璁?
        av_dict_set(&codec_options, "tune", "zerolatency", 0); // 闆跺欢杩熻皟浼?
        av_dict_set(&codec_options, "x264-params", "no-cabac:ref=1:deblock=0:me=dia:subme=0:rc-lookahead=0:weightp=0:mixed-refs=0:8x8dct=0:trellis=0", 0);
    }

    int ret = avcodec_open2(codecCtx, codec, &codec_options);
    if (ret < 0)
    {
        std::cerr << "Open codec failed: ";
        printError(ret);
        avcodec_free_context(&codecCtx);
        delete vPars;
        vPars = nullptr;
        av_dict_free(&codec_options);
        return;
    }

    // 妫€鏌ユ湭浣跨敤鐨勯€夐」
    if (codec_options)
    {
        AVDictionaryEntry *t = nullptr;
        std::cout << "Unused codec options:" << std::endl;
        while ((t = av_dict_get(codec_options, "", t, AV_DICT_IGNORE_SUFFIX)))
        {
            std::cout << "  " << t->key << " = " << t->value << std::endl;
        }
        av_dict_free(&codec_options);
    }

    std::cout << "Encoder initialized successfully: " << vPars->width << "x" << vPars->height
              << " @" << av_q2d(vPars->frameRate) << "fps"
              << " bitrate: " << (vPars->biteRate / 1024 / 1024) << "Mbps" << std::endl;
}

void FFVEncoder::resetPtsClock()
{
    lastPts = -1;
}
