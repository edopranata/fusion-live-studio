#pragma once

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

namespace fusion::media {
class VirtualCamera;
}

namespace fusion::ui {

// The virtual camera for QML: Program as the camera "Fusion Live Studio" in other
// applications (Windows 11). Off at every start.
class VirtualCameraModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("VirtualCameraModel is provided by the application.")
    // "off", "starting", "on" or "error".
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool active READ active NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    // An application shows the camera's picture.
    Q_PROPERTY(bool inUse READ inUse NOTIFY inUseChanged)
    // The system can have the camera at all (Windows); on other systems the button is hidden.
    Q_PROPERTY(bool supportedSystem READ supportedSystem CONSTANT)
    // Name of the camera in other applications.
    Q_PROPERTY(QString cameraName READ cameraName CONSTANT)

public:
    explicit VirtualCameraModel(media::VirtualCamera& camera, QObject* parent = nullptr);

    [[nodiscard]] QString state() const;
    [[nodiscard]] bool active() const;
    [[nodiscard]] QString error() const;
    [[nodiscard]] bool inUse() const;
    [[nodiscard]] bool supportedSystem() const;
    [[nodiscard]] QString cameraName() const;

    // Starts or stops the camera.
    Q_INVOKABLE void toggle();

signals:
    void stateChanged();
    void inUseChanged();
    void errorOccurred(const QString& message);

private:
    media::VirtualCamera& m_camera;
};

} // namespace fusion::ui
