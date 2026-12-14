#pragma once

#include "application/project_manager.h"
#include "ptz/ptz_adapter.h"

#include <QObject>
#include <QUuid>

#include <functional>
#include <map>
#include <memory>

namespace fusion::core {
class SecretStore;
}

namespace fusion::ptz {

// Keeps one adapter per PTZ camera of the open project, connected with the password from
// the credential store (application::ptzPasswordAccount), and sends the operator's commands
// to the selected camera.
//
// Commands take directions in −1..1; the manager scales them by the camera's configured
// speeds (pan/tilt, zoom; 1–100 %). The selection can follow Preview: when the input on
// Preview is linked to a camera, that camera becomes the selected one.
class PtzManager : public QObject {
    Q_OBJECT

public:
    PtzManager(application::ProjectManager& projectManager, PtzAdapterFactory& adapterFactory,
               core::SecretStore& secrets, QObject* parent = nullptr);
    ~PtzManager() override;

    [[nodiscard]] QUuid selectedCamera() const { return m_selected; }
    void selectCamera(const QUuid& cameraId);
    [[nodiscard]] bool followsPreview() const { return m_followPreview; }
    void setFollowsPreview(bool follow);
    // The input now on Preview (connect to the switcher).
    void setPreviewInput(const QUuid& inputId);

    // Adapter of a camera of the project, or null.
    [[nodiscard]] PtzAdapter* adapter(const QUuid& cameraId) const;

    // Commands for the selected camera; ignored without one.
    void move(double pan, double tilt);
    void zoom(double direction);
    void stop();
    void focus(double direction);
    void setAutoFocus(bool enabled);
    void gotoPreset(const QString& token);
    void savePreset(const QString& token, const QString& name);
    void home();
    // The same commands for a given camera (the monitors' PTZ bars), whatever is selected.
    void moveCamera(const QUuid& cameraId, double pan, double tilt);
    void zoomCamera(const QUuid& cameraId, double direction);
    void stopCamera(const QUuid& cameraId);
    void gotoPresetOn(const QUuid& cameraId, const QString& token);
    void homeCamera(const QUuid& cameraId);
    // Camera linked to an input, or a null id.
    [[nodiscard]] QUuid cameraForInput(const QUuid& inputId) const;
    // Picture settings of the selected camera.
    void refreshImageSettings();
    void setImageSetting(const QString& key, const QVariant& value);

    // Stores the password of a camera in the credential store and reconnects it. An empty
    // password removes it.
    void setPassword(const QUuid& cameraId, const QString& password,
                     std::function<void(core::Result<void>)> done = {});
    // Reads the password again and reconnects.
    void reconnect(const QUuid& cameraId);

signals:
    void selectedCameraChanged();
    // A camera's connection state, capabilities or presets changed.
    void cameraStateChanged(const QUuid& cameraId);
    void imageSettingsChanged(const QUuid& cameraId);
    // A command or connection failed (shown to the operator).
    void commandFailed(const QUuid& cameraId, const QString& message);

private:
    struct Entry {
        application::PtzCameraDefinition definition;
        std::unique_ptr<PtzAdapter> adapter;
        quint64 connectGeneration = 0; // drops password reads for an older connect
    };

    void syncCameras();
    void connectCamera(Entry& entry);
    [[nodiscard]] Entry* selectedEntry();
    [[nodiscard]] Entry* entry(const QUuid& cameraId);
    [[nodiscard]] static double scaled(double direction, int speedPercent);

    application::ProjectManager& m_projectManager;
    PtzAdapterFactory& m_adapterFactory;
    core::SecretStore& m_secrets;
    std::map<QUuid, Entry> m_cameras;
    QUuid m_selected;
    QUuid m_previewInput;
    bool m_followPreview = true;
    quint64 m_nextGeneration = 1;
};

} // namespace fusion::ptz
