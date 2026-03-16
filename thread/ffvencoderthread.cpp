#include "ffvencoderthread.h"

#include "encoder/ffvencoder.h"
#include "filter/ffvfilter.h"
#include "muxer/ffmuxer.h"
#include "opengl/ffglitem.h"
#include "queue/recordersyncqueue.h"
#include "queue/ffvframequeue.h"

FFVEncoderThread::FFVEncoderThread() {}

FFVEncoderThread::~FFVEncoderThread() {}

void FFVEncoderThread::init(FFVFilter *vFilter_,
                            FFVEncoder *vEncoder_,
                            FFMuxer *muxer_,
                            FFVFrameQueue *frmQueue_,
                            RecorderSyncQueue *syncQueue_)
{
    vFilter = vFilter_;
    vEncoder = vEncoder_;
    muxer = muxer_;
    frmQueue = frmQueue_;
    syncQueue = syncQueue_;
}

void FFVEncoderThread::wakeAllThread()
{
    requestAbort();
}

void FFVEncoderThread::requestDrainStop()
{
    qDebug() << "[FFVEncoderThread] requestDrainStop";
    if (vEncoder) {
        vEncoder->requestDrainStop();
    }
}

void FFVEncoderThread::requestAbort()
{
    qDebug() << "[FFVEncoderThread] requestAbort enter";
    m_stop.store(true, std::memory_order_release);
    if (frmQueue) {
        qDebug() << "[FFVEncoderThread] close frame queue for abort";
        frmQueue->close(MediaQueueCloseReason::RequestedStop);
    }
    if (vEncoder) {
        qDebug() << "[FFVEncoderThread] abort encoder";
        vEncoder->requestAbort();
    }
    qDebug() << "[FFVEncoderThread] requestAbort leave";
}

void FFVEncoderThread::close()
{
    if (vEncoder)
        vEncoder->close();
    streamIndex = -1;
}

void FFVEncoderThread::onPauseChanged(bool pausedFlag, int64_t ts_us)
{
    std::lock_guard<std::mutex> lk(pause_mutex);
    if (pausedFlag) {
        paused.store(true, std::memory_order_release);
    } else {
        first_after_resume.store(true, std::memory_order_release);
        paused.store(false, std::memory_order_release);
    }
}

void FFVEncoderThread::run()
{
    while (!m_stop) {
        if (!frmQueue)
            break;

        auto received = frmQueue->receive();
        if (received.result == MediaQueueResult::Eof) {
            if (vEncoder) {
                qDebug() << "[FFVEncoderThread] frame queue finished, draining encoder";
                vEncoder->finish(streamIndex);
            }
            break;
        }
        if (received.result != MediaQueueResult::Ok || received.item == nullptr)
            break;
        AVFrame *frame = received.item;
        if (AVFrameTraits::isNull(frame)) {
            AVFrameTraits::release(frame);
            break;
        }

        if (streamIndex == -1) {
            if (!vFilter || !vEncoder || !muxer) {
                AVFrameTraits::release(frame);
                break;
            }
            initEncoder(frame);
        }

        if (paused.load(std::memory_order_acquire)) {
            AVFrameTraits::release(frame);
            continue;
        }

        if (first_after_resume.exchange(false, std::memory_order_acquire))
            frame->pict_type = AV_PICTURE_TYPE_I;

        int64_t vpts = 0;
        if (syncQueue) {
            const auto decision = syncQueue->reserveVideoFrame();
            if (decision.drop) {
                AVFrameTraits::release(frame);
                continue;
            }
            vpts = decision.pts;
        }

        sendPreviewData(frame);
        vEncoder->encode(frame, streamIndex, vpts, timeBase);
        AVFrameTraits::release(frame);
    }
}

void FFVEncoderThread::sendPreviewData(AVFrame *frame)
{
    PreviewBridge::instance().submitFrame(frame);
}

void FFVEncoderThread::initEncoder(AVFrame *frame)
{
    frameRate = vFilter->getFrameRate();

    vEncoder->initVideo(frame, frameRate);
    timeBase = vEncoder->getCodecCtx()->time_base;

    muxer->addStream(vEncoder->getCodecCtx());
    streamIndex = muxer->getVStreamIndex();

    if (syncQueue) {
        syncQueue->configureVideo(frameRate, timeBase);
    }
}
