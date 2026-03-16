#ifndef CAPTURE_SCHEDULER_H
#define CAPTURE_SCHEDULER_H

#include "capture_session.h"

#include <QString>
#include <cstdint>
#include <memory>
#include <mutex>

class FFRecorder;

enum class CaptureSchedulerState
{
    Idle,
    Preparing,
    Running,
    Paused,
    Stopping,
    Failed
};

QString captureSchedulerStateName(CaptureSchedulerState state);

class CaptureScheduler
{
public:
    explicit CaptureScheduler(FFRecorder &recorder);
    ~CaptureScheduler();

    void initialize();
    bool start();
    void stop();
    void pause();
    void resume();
    bool changeVideoSource(bool useScreen);
    bool changeAudioSource(bool useSystemAudio);

    CaptureSchedulerState state() const;
    QString lastError() const;

private:
    CaptureConfig buildCurrentConfig() const;
    void ensureSessionLocked();
    void onSessionStarted(bool success);
    void setStateLocked(CaptureSchedulerState newState, const QString &reason);
    void failLocked(const QString &message);

private:
    FFRecorder &m_recorder;
    mutable std::mutex m_mutex;
    std::unique_ptr<CaptureSession> m_session;
    CaptureSchedulerState m_state = CaptureSchedulerState::Idle;
    QString m_lastError;
    bool m_useScreen = true;
    bool m_useSystemAudio = true;
};

#endif // CAPTURE_SCHEDULER_H
