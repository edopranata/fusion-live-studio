#pragma once

#include "core/serial_executor.h"

#include <QObject>
#include <QString>
#include <QTimer>

#include <atomic>
#include <memory>
#include <mutex>

namespace fusion::vcam {
class SharedFrames;
}

namespace fusion::media {

class SampleHub;

enum class VirtualCameraState {
    Off,
    Starting,
    On,
    Error, // see VirtualCamera::error()
};

[[nodiscard]] QString virtualCameraStateName(VirtualCameraState state);

// The Program picture as a camera named "Fusion Live Studio" for other applications
// (Teams, Zoom, browsers), Windows 11 only: while it is on, the camera is registered with
// Windows for this session (Media Foundation virtual camera). Its component
// (integrations/virtualcam, installed with the application) runs in Windows' camera
// service and shows what this object writes into shared memory: Program pictures, scaled
// to 1920 × 1080, only while an application has the camera open (inUse()), at most 60 per
// second. Picture only: a camera has no sound.
//
// The camera is off at every start. Registration runs on a thread of its own (COM
// multithreaded); pictures are written on the streaming threads of the program output.
class VirtualCamera : public QObject {
    Q_OBJECT

public:
    explicit VirtualCamera(SampleHub& videoHub, QObject* parent = nullptr);
    ~VirtualCamera() override;

    // Why the camera cannot be used on this computer (not Windows 11, component not
    // installed), or empty.
    [[nodiscard]] static QString unavailableReason();

    void start();
    void stop();
    // Stops and waits (application exit).
    void shutdown(int timeoutMs);

    [[nodiscard]] VirtualCameraState state() const { return m_state; }
    [[nodiscard]] bool isActive() const
    {
        return m_state == VirtualCameraState::Starting || m_state == VirtualCameraState::On;
    }
    [[nodiscard]] const QString& error() const { return m_error; }
    // An application shows the camera's picture.
    [[nodiscard]] bool inUse() const { return m_inUse; }

signals:
    void stateChanged();
    void inUseChanged();
    void errorOccurred(const QString& message);

private:
    struct Registration;

    void setState(VirtualCameraState state, const QString& error = {});
    void onRegistered(const QString& error);
    void checkReader();
    void writePicture(void* sample);

    SampleHub& m_videoHub;
    quint64 m_consumer = 0;
    std::shared_ptr<Registration> m_registration; // used on the executor only
    std::unique_ptr<core::SerialExecutor> m_executor;
    QTimer m_readerTimer;

    std::mutex m_framesMutex;
    std::unique_ptr<vcam::SharedFrames> m_frames; // open while on and a component exists
    std::atomic<bool> m_sending{false};
    std::atomic<qint64> m_lastWriteMs{0};
    std::atomic<bool> m_wrongFormatLogged{false};

    VirtualCameraState m_state = VirtualCameraState::Off;
    QString m_error;
    bool m_inUse = false;
    quint64 m_framesAtStart = 0;
};

} // namespace fusion::media
