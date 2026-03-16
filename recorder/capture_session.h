#ifndef CAPTURE_SESSION_H
#define CAPTURE_SESSION_H

#include <atomic>
#include <functional>
#include <QString>
#include <thread>

class FFRecorder;

struct CaptureConfig
{
    bool useScreen = true;
    bool useSystemAudio = true;
    QString outputPath;
    QString outputFileName;
    QString format = "dshow";
};

class CaptureSession
{
public:
    explicit CaptureSession(FFRecorder &recorder);

    bool create();
    bool start(const CaptureConfig &config,
               std::function<void(bool)> onStarted);
    void requestStop();
    void join();
    void release();

    bool isCreated() const;
    bool isStarted() const;
    const CaptureConfig &config() const;

private:
    void closeVideoSource();
    void closeAudioSource();
    void finalizeMuxer();

private:
    FFRecorder &m_recorder;
    CaptureConfig m_config;
    bool m_created = false;
    std::atomic<bool> m_started{false};
    std::atomic<bool> m_starting{false};
    std::atomic<bool> m_stopRequested{false};
    std::thread m_openThread;
};

#endif // CAPTURE_SESSION_H
