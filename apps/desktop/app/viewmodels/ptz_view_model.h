#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QUuid>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

namespace fusion::application {
class ProjectManager;
}
namespace fusion::core {
class SecretStore;
}
namespace fusion::ptz {
class OnvifDiscovery;
class PtzManager;
} // namespace fusion::ptz

namespace fusion::ui {

// PTZ Controller for QML: the project's PTZ cameras, the selected one's controls and
// presets, ONVIF discovery and adding/editing cameras. Passwords go straight to the
// credential store; they are never exposed to QML afterwards.
class PtzViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("PtzViewModel is provided by the application.")
    Q_PROPERTY(bool hasProject READ hasProject NOTIFY camerasChanged)
    // [{id, name, address, username, inputId, inputName, panTiltSpeed, zoomSpeed, state,
    //   error}]; state: "disconnected", "connecting", "connected" or "error".
    Q_PROPERTY(QVariantList cameras READ cameras NOTIFY camerasChanged)
    Q_PROPERTY(QString selectedId READ selectedId NOTIFY selectionChanged)
    Q_PROPERTY(QVariantMap selected READ selected NOTIFY selectionChanged)
    // Of the selected camera.
    Q_PROPERTY(QVariantList presets READ presets NOTIFY selectionChanged)
    Q_PROPERTY(bool canPanTilt READ canPanTilt NOTIFY selectionChanged)
    Q_PROPERTY(bool canZoom READ canZoom NOTIFY selectionChanged)
    Q_PROPERTY(bool canFocus READ canFocus NOTIFY selectionChanged)
    Q_PROPERTY(bool canUsePresets READ canUsePresets NOTIFY selectionChanged)
    // Picture settings of the selected camera (ONVIF imaging), without focus:
    // [{key, group, label, kind ("range" or "choice"), min, max, step, value,
    //   choices: [{value, label}], choice, enabled}]. enabled: false while another
    // setting makes it unused (gains with automatic white balance).
    Q_PROPERTY(QVariantList imageSettings READ imageSettings NOTIFY imageSettingsChanged)
    // Focus mode of the selected camera as it reports it (true when unknown).
    Q_PROPERTY(bool autoFocus READ autoFocus NOTIFY imageSettingsChanged)
    Q_PROPERTY(bool followPreview READ followPreview WRITE setFollowPreview NOTIFY followPreviewChanged)
    // Inputs a camera can be linked to: [{id, name}].
    Q_PROPERTY(QVariantList videoInputs READ videoInputs NOTIFY camerasChanged)
    // Cameras found by discover(): [{address, name, hardware}].
    Q_PROPERTY(QVariantList discovered READ discovered NOTIFY discoveryChanged)
    Q_PROPERTY(bool discovering READ discovering NOTIFY discoveryChanged)
    Q_PROPERTY(int minSpeed READ minSpeed CONSTANT)
    Q_PROPERTY(int maxSpeed READ maxSpeed CONSTANT)

public:
    PtzViewModel(application::ProjectManager& projectManager, ptz::PtzManager& manager,
                 core::SecretStore& secrets, QObject* parent = nullptr);
    ~PtzViewModel() override;

    [[nodiscard]] bool hasProject() const;
    [[nodiscard]] QVariantList cameras() const;
    [[nodiscard]] QString selectedId() const;
    [[nodiscard]] QVariantMap selected() const;
    [[nodiscard]] QVariantList presets() const;
    [[nodiscard]] bool canPanTilt() const;
    [[nodiscard]] bool canZoom() const;
    [[nodiscard]] bool canFocus() const;
    [[nodiscard]] bool canUsePresets() const;
    [[nodiscard]] QVariantList imageSettings() const;
    [[nodiscard]] bool autoFocus() const;
    [[nodiscard]] bool followPreview() const;
    void setFollowPreview(bool follow);
    [[nodiscard]] QVariantList videoInputs() const;
    [[nodiscard]] QVariantList discovered() const;
    [[nodiscard]] bool discovering() const;
    [[nodiscard]] int minSpeed() const;
    [[nodiscard]] int maxSpeed() const;

    Q_INVOKABLE void selectCamera(const QString& id);
    // Selects the camera linked to an input; false if there is none.
    Q_INVOKABLE bool selectForInput(const QString& inputId);
    Q_INVOKABLE void discover();
    // The camera linked to an input, for the monitors' PTZ bars (empty map if none):
    // {id, name, state, canPanTilt, canZoom, canUsePresets, presets: [{token, name}]}.
    // Changes are signalled by camerasChanged.
    Q_INVOKABLE QVariantMap cameraForInput(const QString& inputId) const;

    // Adds a camera; the password goes to the credential store. With addVideoInput, the
    // camera's RTSP stream (reported over ONVIF once connected) is added as an IP camera
    // input and linked to it. Returns false (and reports) if the data is invalid.
    Q_INVOKABLE bool addCamera(const QString& name, const QString& address, const QString& username,
                               const QString& password, bool addVideoInput);
    // Updates a camera; an empty password keeps the stored one unless clearPassword.
    Q_INVOKABLE bool updateCamera(const QString& id, const QString& name, const QString& address,
                                  const QString& username, const QString& password,
                                  bool clearPassword, const QString& inputId, int panTiltSpeed,
                                  int zoomSpeed);
    Q_INVOKABLE bool setSpeeds(const QString& id, int panTiltSpeed, int zoomSpeed);
    Q_INVOKABLE bool removeCamera(const QString& id);
    Q_INVOKABLE void reconnect(const QString& id);

    // Commands for the selected camera. Directions in −1..1.
    Q_INVOKABLE void move(double pan, double tilt);
    Q_INVOKABLE void zoom(double direction);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void focus(double direction);
    Q_INVOKABLE void setAutoFocus(bool enabled);
    Q_INVOKABLE void gotoPreset(const QString& token);
    Q_INVOKABLE void gotoPresetAt(int index); // 0-based position in presets (keyboard 1–9)
    Q_INVOKABLE void savePreset(const QString& token, const QString& name);
    Q_INVOKABLE void home();
    // The same for a given camera, whatever is selected.
    Q_INVOKABLE void moveCamera(const QString& id, double pan, double tilt);
    Q_INVOKABLE void zoomCamera(const QString& id, double direction);
    Q_INVOKABLE void stopCamera(const QString& id);
    Q_INVOKABLE void gotoPresetOn(const QString& id, const QString& token);
    Q_INVOKABLE void homeCamera(const QString& id);
    // Picture settings of the selected camera; the camera keeps them.
    Q_INVOKABLE void setImageSetting(const QString& key, const QVariant& value);
    Q_INVOKABLE void refreshImageSettings();

signals:
    void camerasChanged();
    void selectionChanged();
    void followPreviewChanged();
    void discoveryChanged();
    void imageSettingsChanged();
    // cameraId: the camera the message is about, or empty.
    void errorOccurred(const QString& message, const QString& cameraId);

private:
    void onCameraState(const QUuid& cameraId);
    void addVideoInputFor(const QUuid& cameraId);
    [[nodiscard]] QString uniqueInputName(const QString& base) const;

    application::ProjectManager& m_projectManager;
    ptz::PtzManager& m_manager;
    core::SecretStore& m_secrets;
    ptz::OnvifDiscovery* m_discovery = nullptr; // owned (child)
    QUuid m_pendingVideoInput; // camera whose stream becomes an input once connected
};

} // namespace fusion::ui
