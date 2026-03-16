#include "capture_scheduler.h"

#include "recorder/ffrecorder.h"

extern "C" {
#include <libavutil/time.h>
}

#include <QDebug>

QString captureSchedulerStateName(CaptureSchedulerState state)
{
    switch (state) {
    case CaptureSchedulerState::Idle:
        return "Idle";
    case CaptureSchedulerState::Preparing:
        return "Preparing";
    case CaptureSchedulerState::Running:
        return "Running";
    case CaptureSchedulerState::Paused:
        return "Paused";
    case CaptureSchedulerState::Stopping:
        return "Stopping";
    case CaptureSchedulerState::Failed:
        return "Failed";
    }

    return "Unknown";
}

CaptureScheduler::CaptureScheduler(FFRecorder &recorder)
    : m_recorder(recorder)
{}

CaptureScheduler::~CaptureScheduler()
{
    stop();
}

void CaptureScheduler::initialize()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_recorder.initialize();
    ensureSessionLocked();
    qDebug() << "[CaptureScheduler] initialize finished";
}

bool CaptureScheduler::start()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_state == CaptureSchedulerState::Running
        || m_state == CaptureSchedulerState::Preparing
        || m_state == CaptureSchedulerState::Stopping) {
        qDebug() << "[CaptureScheduler] start ignored in state"
                 << captureSchedulerStateName(m_state);
        return false;
    }

    setStateLocked(CaptureSchedulerState::Preparing, "start requested");
    ensureSessionLocked();

    const CaptureConfig config = buildCurrentConfig();
    if (!m_session->start(config, [this](bool success) {
            onSessionStarted(success);
        })) {
        failLocked("session start failed");
        return false;
    }

    return true;
}

void CaptureScheduler::stop()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_session) {
        if (m_state != CaptureSchedulerState::Idle) {
            setStateLocked(CaptureSchedulerState::Idle, "stop without session");
        }
        return;
    }

    if (m_state == CaptureSchedulerState::Stopping) {
        return;
    }

    setStateLocked(CaptureSchedulerState::Stopping, "stop requested");
    m_session->requestStop();
    m_session->join();
    m_session->release();
    setStateLocked(CaptureSchedulerState::Idle, "session released");
}

void CaptureScheduler::pause()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_state != CaptureSchedulerState::Running) {
        qDebug() << "[CaptureScheduler] pause ignored in state"
                 << captureSchedulerStateName(m_state);
        return;
    }

    m_recorder.applyPauseState(true, av_gettime_relative());

    setStateLocked(CaptureSchedulerState::Paused, "pause requested");
}

void CaptureScheduler::resume()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_state != CaptureSchedulerState::Paused) {
        qDebug() << "[CaptureScheduler] resume ignored in state"
                 << captureSchedulerStateName(m_state);
        return;
    }

    m_recorder.applyPauseState(false, av_gettime_relative());

    setStateLocked(CaptureSchedulerState::Running, "resume requested");
}

bool CaptureScheduler::changeVideoSource(bool useScreen)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_state == CaptureSchedulerState::Preparing
        || m_state == CaptureSchedulerState::Stopping) {
        qDebug() << "[CaptureScheduler] video source change ignored while preparing/stopping";
        return false;
    }
    if (m_recorder.isRecording()) {
        qDebug() << "[CaptureScheduler] video source change ignored while recording";
        return false;
    }

    m_useScreen = useScreen;

    qDebug() << "[CaptureScheduler] video source set to"
             << (useScreen ? "screen" : "camera");
    return true;
}

bool CaptureScheduler::changeAudioSource(bool useSystemAudio)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_state == CaptureSchedulerState::Preparing
        || m_state == CaptureSchedulerState::Stopping) {
        qDebug() << "[CaptureScheduler] audio source change ignored while preparing/stopping";
        return false;
    }
    if (m_recorder.isRecording()) {
        qDebug() << "[CaptureScheduler] audio source change ignored while recording";
        return false;
    }

    m_useSystemAudio = useSystemAudio;

    qDebug() << "[CaptureScheduler] audio source set to"
             << (useSystemAudio ? "system" : "microphone");
    return true;
}

CaptureSchedulerState CaptureScheduler::state() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_state;
}

QString CaptureScheduler::lastError() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_lastError;
}

CaptureConfig CaptureScheduler::buildCurrentConfig() const
{
    CaptureConfig config;
    config.useScreen = m_useScreen;
    config.useSystemAudio = m_useSystemAudio;
    config.outputPath = m_recorder.outputPath();
    config.outputFileName = m_recorder.outputFileName();
    config.format = "dshow";
    return config;
}

void CaptureScheduler::ensureSessionLocked()
{
    if (!m_session) {
        m_session = std::make_unique<CaptureSession>(m_recorder);
        m_session->create();
        qDebug() << "[CaptureScheduler] session created";
    }
}

void CaptureScheduler::onSessionStarted(bool success)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_state == CaptureSchedulerState::Stopping
        || m_state == CaptureSchedulerState::Idle) {
        qDebug() << "[CaptureScheduler] session completion ignored in state"
                 << captureSchedulerStateName(m_state);
        return;
    }

    if (success) {
        setStateLocked(CaptureSchedulerState::Running, "session started");
    } else {
        failLocked("session open failed");
    }
}

void CaptureScheduler::setStateLocked(CaptureSchedulerState newState,
                                      const QString &reason)
{
    if (m_state == newState) {
        return;
    }

    qDebug() << "[CaptureScheduler] state"
             << captureSchedulerStateName(m_state) << "->"
             << captureSchedulerStateName(newState) << reason;
    m_state = newState;

    if (newState != CaptureSchedulerState::Failed) {
        m_lastError.clear();
    }
}

void CaptureScheduler::failLocked(const QString &message)
{
    m_lastError = message;
    qDebug() << "[CaptureScheduler] failed:" << message;
    setStateLocked(CaptureSchedulerState::Failed, message);
}
