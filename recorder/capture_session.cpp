#include "capture_session.h"

#include "event/ffclosesourceevent.h"
#include "event/ffopensourceevent.h"
#include "recorder/ffrecorder.h"
#include "thread/ffmuxerthread.h"
#include "thread/wincomscope.h"

#include <QDebug>
#include <memory>

using namespace FFRecordContextType;

CaptureSession::CaptureSession(FFRecorder &recorder)
    : m_recorder(recorder)
{}

bool CaptureSession::create()
{
    if (m_created) {
        return true;
    }

    qDebug() << "[CaptureSession] create";
    m_recorder.initialize();
    m_created = true;
    return true;
}

bool CaptureSession::start(const CaptureConfig &config,
                           std::function<void(bool)> onStarted)
{
    if (!create()) {
        return false;
    }

    if (m_started.load(std::memory_order_acquire)
        || m_starting.load(std::memory_order_acquire)) {
        qDebug() << "[CaptureSession] start ignored: already started or starting";
        return true;
    }

    m_config = config;
    m_stopRequested.store(false, std::memory_order_release);

    qDebug() << "[CaptureSession] start"
             << "videoSource=" << (m_config.useScreen ? "screen" : "camera")
             << "audioSource="
             << (m_config.useSystemAudio ? "system" : "microphone")
             << "outputPath=" << m_config.outputPath
             << "outputFileName=" << m_config.outputFileName;

    qDebug() << "[CaptureSession] calling FFRecorder::startRecord";
    m_recorder.startRecord(m_config);
    qDebug() << "[CaptureSession] FFRecorder::startRecord returned";

    m_starting.store(true, std::memory_order_release);
    if (m_openThread.joinable()) {
        m_openThread.join();
    }

    const CaptureConfig startConfig = m_config;
    qDebug() << "[CaptureSession] launching dedicated open thread";
    m_openThread = std::thread([this, startConfig, onStarted = std::move(onStarted)]() mutable {
        ScopedWinComInitializer comInit("CaptureSession::openThread");
        qDebug() << "[CaptureSession] open thread COM"
                 << "tried=" << comInit.tried()
                 << "ready=" << comInit.ready()
                 << "hr=0x" << QString::number(static_cast<qulonglong>(static_cast<unsigned long>(comInit.result())), 16);
        qDebug() << "[CaptureSession] open task begin";
        const demuxerType videoSource = startConfig.useScreen
                                            ? demuxerType::SCREEN
                                            : demuxerType::CAMERA;
        const std::string videoUrl = startConfig.useScreen
                                         ? FFRecordURLS::SCREEN_URL
                                         : FFRecordURLS::CAMERA_URL;

        const demuxerType audioSource = startConfig.useSystemAudio
                                            ? demuxerType::AUDIO
                                            : demuxerType::MICROPHONE;
        const std::string audioUrl = startConfig.useSystemAudio
                                         ? FFRecordURLS::AUDIO_URL
                                         : FFRecordURLS::MICROPHONE_URL;

        auto openEvent = std::make_unique<FFOpenSourceEvent>(
            &m_recorder, videoSource, videoUrl, audioSource, audioUrl,
            startConfig.format.toStdString());
        const bool ok = openEvent->openAndStart([this]() {
            return !m_stopRequested.load(std::memory_order_acquire);
        });
        qDebug() << "[CaptureSession] open task finished, ok=" << ok;

        m_started.store(ok, std::memory_order_release);
        m_starting.store(false, std::memory_order_release);

        if (m_stopRequested.load(std::memory_order_acquire)) {
            qDebug() << "[CaptureSession] open finished after stop request";
            return;
        }

        if (onStarted) {
            onStarted(ok);
        }
    });
    qDebug() << "[CaptureSession] open thread launched";

    return true;
}

void CaptureSession::requestStop()
{
    if (!m_created || m_stopRequested.load(std::memory_order_acquire)) {
        return;
    }

    qDebug() << "[CaptureSession] requestStop";
    m_stopRequested.store(true, std::memory_order_release);

    qDebug() << "[CaptureSession] joining open thread before stop";
    join();
    qDebug() << "[CaptureSession] open thread joined before stop";

    if (m_recorder.isRecording()) {
        qDebug() << "[CaptureSession] calling FFRecorder::stopRecord";
        m_recorder.stopRecord();
        qDebug() << "[CaptureSession] FFRecorder::stopRecord returned";
    }

    qDebug() << "[CaptureSession] closing video source";
    closeVideoSource();
    qDebug() << "[CaptureSession] video source closed";
    qDebug() << "[CaptureSession] closing audio source";
    closeAudioSource();
    qDebug() << "[CaptureSession] audio source closed";
    qDebug() << "[CaptureSession] finalizing muxer";
    finalizeMuxer();
    qDebug() << "[CaptureSession] muxer finalized";
    m_started.store(false, std::memory_order_release);
    m_starting.store(false, std::memory_order_release);
}

void CaptureSession::join()
{
    qDebug() << "[CaptureSession] join";
    if (m_openThread.joinable()) {
        m_openThread.join();
    }
}

void CaptureSession::release()
{
    qDebug() << "[CaptureSession] release";
    if (m_openThread.joinable()) {
        m_openThread.join();
    }
    m_started.store(false, std::memory_order_release);
    m_starting.store(false, std::memory_order_release);
    m_stopRequested.store(false, std::memory_order_release);
    m_created = false;
}

bool CaptureSession::isCreated() const
{
    return m_created;
}

bool CaptureSession::isStarted() const
{
    return m_started.load(std::memory_order_acquire);
}

const CaptureConfig &CaptureSession::config() const
{
    return m_config;
}

void CaptureSession::closeVideoSource()
{
    auto closeVideoEvent = std::make_unique<FFCloseSourceEvent>(
        &m_recorder, m_config.useScreen ? demuxerType::SCREEN
                                        : demuxerType::CAMERA);
    closeVideoEvent->work();
}

void CaptureSession::closeAudioSource()
{
    auto closeAudioEvent = std::make_unique<FFCloseSourceEvent>(
        &m_recorder, m_config.useSystemAudio ? demuxerType::AUDIO
                                             : demuxerType::MICROPHONE);
    closeAudioEvent->work();
}

void CaptureSession::finalizeMuxer()
{
    auto *muxerThread = m_recorder.getMuxerThread();
    if (!muxerThread) {
        return;
    }

    qDebug() << "[CaptureSession] muxer wait";
    muxerThread->wait();
    qDebug() << "[CaptureSession] muxer close";
    muxerThread->close();
}
