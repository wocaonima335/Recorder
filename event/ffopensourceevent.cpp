#include "ffopensourceevent.h"

extern "C" {
#include <libavutil/time.h>
}

using namespace FFRecordContextType;

FFOpenSourceEvent::FFOpenSourceEvent(FFRecorder *recorderCtx,
                                     demuxerType videoSourceType_,
                                     const string &videoUrl_,
                                     demuxerType audioSourceType_,
                                     const string &audioUrl_,
                                     const string &format_)
    : FFEvent(recorderCtx)
{
  videoSourceType = videoSourceType_;
  audioSourceType = audioSourceType_;
  videoUrl = videoUrl_;
  audioUrl = audioUrl_;
  format = format_;
  videoIndex = demuxerIndex[videoSourceType];
  audioIndex = demuxerIndex[audioSourceType];
}

void FFOpenSourceEvent::work()
{
  openAndStart();
}

bool FFOpenSourceEvent::openAndStart(const std::function<bool()> &shouldStart)
{
  bool audioOk = initAudio();

  bool videoOk = initVideo();

  auto unwindPreparedScreenOpen = [this, videoOk]() {
    if (!videoOk || videoSourceType != demuxerType::SCREEN) {
      return;
    }
    if (!vDemuxerThread[videoIndex]) {
      return;
    }

    qDebug() << "[FFOpenSourceEvent] unwind prepared screen demuxer before start";
    vDemuxerThread[videoIndex]->requestAbort();
    vDemuxerThread[videoIndex]->wait();
    vDemuxerThread[videoIndex]->close();
  };

  if (audioOk && videoOk)
  {
    if (shouldStart && !shouldStart())
    {
      qDebug() << "[FFOpenSourceEvent] stop requested before start, skip start";
      unwindPreparedScreenOpen();
      return false;
    }

    if (!recoderContext || !recoderContext->isRecording())
    {
      qDebug() << "[FFOpenSourceEvent] initialization finished after stop, skip start";
      unwindPreparedScreenOpen();
      return false;
    }

    qDebug()
        << "[FFOpenSourceEvent] Both audio and video initialized, starting...";
    const int64_t t0 = av_gettime_relative();
    if (aEncoderThread) {
      aEncoderThread->setStartTimeUs(t0);
    }
    if (vEncoderThread) {
      vEncoderThread->setStartTimeUs(t0);
    }
    qDebug() << "[FFOpenSourceEvent] encoder start time armed at" << t0;
    startAudio();
    startVideo();
  }
  else
  {
    qDebug() << "[FFOpenSourceEvent] Initialization failed, audioOk:" << audioOk
             << "videoOk:" << videoOk;
  }

  return audioOk && videoOk;
}

bool FFOpenSourceEvent::initAudio()
{

  if (!aDemuxerThread[audioIndex] || !aDemuxer[audioIndex] ||
      !aDecoderThread[audioIndex] || !aDecoder[audioIndex] || !aFilterThread ||
      !aFilter || !aEncoderThread || !aEncoder || !muxer ||
      !aPktQueue[audioIndex] || !aFrmQueue[audioIndex] ||
      !aFilterEncoderFrmQueue || !aEncoderPktQueue)
  {
    qDebug() << "[FFOpenSourceEvent] Audio components not initialized";
    return false;
  }

  aFilterThread->stopEncoder();
  aFilterThread->stop();
  aFilterThread->wakeAllThread();
  aFilterThread->wait();
  aFilterThread->closeAudioSource(demuxerType::AUDIO);
  aFilterThread->closeAudioSource(demuxerType::MICROPHONE);

  aDemuxerThread[audioIndex]->requestAbort();
  aDemuxerThread[audioIndex]->wait();
  aDemuxerThread[audioIndex]->close();

  aDecoderThread[audioIndex]->requestAbort();
  aDecoderThread[audioIndex]->wait();
  aDecoderThread[audioIndex]->close();

  aEncoderThread->requestAbort();
  aEncoderThread->wait();
  aEncoderThread->close();

  aDemuxer[audioIndex]->init(audioUrl, format, aPktQueue[audioIndex], nullptr,
                             audioSourceType);
  aDemuxerThread[audioIndex]->init(aDemuxer[audioIndex]);

  aDecoder[audioIndex]->init(aDemuxer[audioIndex]->getAStream(),
                             aFrmQueue[audioIndex]);
  aDecoderThread[audioIndex]->init(aDecoder[audioIndex], aPktQueue[audioIndex]);

  aEncoder->init(aEncoderPktQueue);
  aFilter->initalize(aFilterEncoderFrmQueue,
                     aDecoder[aDecoderType::A_AUDIO],
                     aDecoder[aDecoderType::A_MICROPHONE]);
  aFilterThread->init(aFrmQueue[aDecoderType::A_MICROPHONE],
                      aFrmQueue[aDecoderType::A_AUDIO],
                      aFilter);
  if (audioSourceType == demuxerType::AUDIO) {
    aFilterThread->openAudioSource(demuxerType::AUDIO);
    aFilterThread->closeAudioSource(demuxerType::MICROPHONE);
  } else {
    aFilterThread->closeAudioSource(demuxerType::AUDIO);
    aFilterThread->openAudioSource(demuxerType::MICROPHONE);
  }
  aEncoderThread->init(aFilter,
                       aEncoder,
                       muxer,
                       aFilterEncoderFrmQueue,
                       recoderContext->getSyncQueue());
  return true;
}

bool FFOpenSourceEvent::initVideo()
{

  if (!vDemuxerThread[videoIndex] || !vDemuxer[videoIndex] ||
      !vDecoderThread[videoIndex] || !vDecoder[videoIndex] || !vFilterThread ||
      !vFilter || !vEncoderThread || !vEncoder || !muxer || !muxerThread ||
      !vPktQueue[videoIndex] || !vFrmQueue[videoIndex] ||
      !vFilterEncoderFrmQueue || !vEncoderPktQueue)
  {
    qDebug() << "[FFOpenSourceEvent] Video components not initialized";
    return false;
  }

  vFilterThread->stopEncoder();
  vFilterThread->stop();
  vFilterThread->wakeAllThread();
  vFilterThread->wait();
  vFilterThread->closeVideoSource(demuxerType::SCREEN);
  vFilterThread->closeVideoSource(demuxerType::CAMERA);

  qDebug() << "[initVideo] Step 1: Stopping vDemuxerThread...";
  vDemuxerThread[videoIndex]->requestAbort();
  qDebug() << "[initVideo] Step 2: Abort requested on vDemuxerThread...";
  qDebug() << "[initVideo] Step 3: Waiting vDemuxerThread...";
  vDemuxerThread[videoIndex]->wait();
  qDebug() << "[initVideo] Step 4: Closing vDemuxerThread...";
  vDemuxerThread[videoIndex]->close();
  qDebug() << "[initVideo] Step 5: vPktQueue already closed by wake path";

  qDebug() << "[initVideo] Step 6: Stopping vDecoderThread...";
  vDecoderThread[videoIndex]->requestAbort();
  qDebug() << "[initVideo] Step 7: Abort requested on vDecoderThread...";
  qDebug() << "[initVideo] Step 8: Waiting vDecoderThread...";
  vDecoderThread[videoIndex]->wait();
  qDebug() << "[initVideo] Step 9: Closing vDecoderThread (will call "
              "vDecoder->close())...";
  vDecoderThread[videoIndex]->close();
  qDebug()
      << "[initVideo] Step 10: vDecoderThread closed";

  qDebug() << "[initVideo] Step 11: Stopping vEncoderThread...";
  vEncoderThread->requestAbort();
  qDebug() << "[initVideo] Step 12: Abort requested on vEncoderThread...";
  qDebug() << "[initVideo] Step 13: Waiting vEncoderThread...";
  vEncoderThread->wait();
  qDebug() << "[initVideo] Step 14: Closing vEncoderThread...";
  vEncoderThread->close();
  qDebug() << "[initVideo] Step 14.1: encoder input queue already closed by wake path";

  qDebug() << "[initVideo] Step 15: Stopping muxerThread...";
  muxerThread->stop();
  qDebug() << "[initVideo] Step 16: Waking muxerThread...";
  muxerThread->wakeAllThread();
  qDebug() << "[initVideo] Step 17: Waiting muxerThread...";
  muxerThread->wait();
  qDebug() << "[initVideo] Step 18: Closing muxerThread...";
  muxerThread->close();

  qDebug() << "[initVideo] Step 19: Initializing vDemuxer...";
  const bool threadOwnedScreenOpen = (videoSourceType == demuxerType::SCREEN);
  vDemuxer[videoIndex]->init(videoUrl,
                             format,
                             nullptr,
                             vPktQueue[videoIndex],
                             videoSourceType,
                             !threadOwnedScreenOpen);
  qDebug() << "[initVideo] Step 20: Initializing vDemuxerThread...";
  vDemuxerThread[videoIndex]->init(vDemuxer[videoIndex]);

  if (threadOwnedScreenOpen) {
    qDebug() << "[initVideo] Step 20.1: Preparing screen demuxer on demux thread...";
    if (!vDemuxerThread[videoIndex]->prepareOpenAndWait()) {
      qDebug() << "[initVideo] Step 20.1 failed: screen demuxer prepare open failed";
      vDemuxerThread[videoIndex]->requestAbort();
      vDemuxerThread[videoIndex]->wait();
      return false;
    }
  }

  qDebug() << "[initVideo] Step 21: Initializing vDecoder...";
  vDecoder[videoIndex]->init(vDemuxer[videoIndex]->getVStream(),
                             vFrmQueue[videoIndex]);
  qDebug() << "[initVideo] Step 22: Initializing vDecoderThread...";
  vDecoderThread[videoIndex]->init(vDecoder[videoIndex], vPktQueue[videoIndex]);

  qDebug() << "[initVideo] Step 23: Initializing vEncoder...";
  vEncoder->init(vEncoderPktQueue);
  vFilterThread->init(vFrmQueue[videoIndex], vFilter);
  vFilter->init(vFilterEncoderFrmQueue, vDecoder[videoIndex]);
  vFilterThread->openVideoSource(videoSourceType);
  vFilterThread->closeVideoSource(videoSourceType == demuxerType::SCREEN
                                      ? demuxerType::CAMERA
                                      : demuxerType::SCREEN);
  qDebug() << "[initVideo] Step 24: Initializing vEncoderThread...";
  vEncoderThread->init(vFilter,
                       vEncoder,
                       muxer,
                       vFilterEncoderFrmQueue,
                       recoderContext->getSyncQueue());

  qDebug() << "[initVideo] Step 25: Getting video stream info...";
  AVStream *vStream = vDemuxer[videoIndex]->getVStream();
  if (vStream && vStream->codecpar)
  {
    int width = vStream->codecpar->width;
    int height = vStream->codecpar->height;
    QString resolutionStr = QString("%1 X %2 : Screen").arg(width).arg(height);
    qDebug() << "screen size:" << width << height;
    QMetaObject::invokeMethod(recoderContext, "setVideoResolution",
                              Qt::QueuedConnection,
                              Q_ARG(QString, resolutionStr));
  }

  qDebug() << "[initVideo] Step 26: Initializing muxer...";
  QString fullPath =
      recoderContext->outputPath() + "/" + recoderContext->outputFileName();
  muxer->init(fullPath.toStdString());
  qDebug() << "[initVideo] Step 27: Initializing muxerThread...";
  muxerThread->init(aEncoderPktQueue, vEncoderPktQueue, muxer, aEncoder,
                    vEncoder, recoderContext);
  qDebug() << "[initVideo] Step 28: All done!";
  std::cout << "init opensource" << std::endl;
  return true;
}

void FFOpenSourceEvent::startAudio()
{
  if (!aDemuxerThread[audioIndex] || !aDecoderThread[audioIndex] ||
      !aEncoderThread || !recoderContext)
    return;

  auto *aEncPktQueue = recoderContext->getAEncoderPktQueue();
  if (!aEncPktQueue || !aPktQueue[audioIndex] || !aFrmQueue[audioIndex]
      || !aFilterEncoderFrmQueue || !aFilterThread)
    return;

  aEncPktQueue->start();

  aPktQueue[audioIndex]->start();
  aFrmQueue[audioIndex]->start();
  aFilterEncoderFrmQueue->start();

  aDemuxerThread[audioIndex]->start();

  aDecoderThread[audioIndex]->start();

  aFilterThread->start();
  aFilterThread->startEncoder();
  aEncoderThread->start();
}

void FFOpenSourceEvent::startVideo()
{
  if (!vDemuxerThread[videoIndex] || !vDecoderThread[videoIndex] ||
      !vEncoderThread || !muxerThread || !recoderContext)
    return;

  auto *vEncPktQueue = recoderContext->getVEncoderPktQueue();
  if (!vEncPktQueue || !vPktQueue[videoIndex] || !vFrmQueue[videoIndex]
      || !vFilterEncoderFrmQueue || !vFilterThread)
    return;

  vEncPktQueue->start();
  vPktQueue[videoIndex]->start();
  vFrmQueue[videoIndex]->start();
  vFilterEncoderFrmQueue->start();

  if (videoSourceType == demuxerType::SCREEN) {
    vDemuxerThread[videoIndex]->resumePreparedDemux();
  } else {
    vDemuxerThread[videoIndex]->start();
  }

  vDecoderThread[videoIndex]->start();

  vFilterThread->start();
  vFilterThread->startEncoder();
  vEncoderThread->start();
  muxerThread->start();

  std::cout << "start opensource " << std::endl;
}
