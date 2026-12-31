#pragma once

#include "application/input_definition.h"
#include "inputs/input_source.h"

#include <QAbstractListModel>
#include <QHash>
#include <QSet>
#include <QList>
#include <QPointer>
#include <QQmlEngine>
#include <QUrl>
#include <QVariantMap>
#include <QUuid>
#include <QVariantList>

#include <QVideoSink>

namespace fusion::application {
class ProjectManager;
}
namespace fusion::core {
class SecretStore;
}
namespace fusion::guest {
class GuestServer;
}
namespace fusion::inputs {
class InputManager;
class InputSource;
}
namespace fusion::media {
class DeviceMonitor;
class WindowCaptureSystem;
}
namespace fusion::switcher {
class Switcher;
}

namespace fusion::ui {

// QML model of the project's inputs with live status, tally (preview/program) and the
// routing of input video to the input tiles.
//
// Views register their QVideoSink per input id; the model keeps the registry so sinks are
// re-attached automatically when a source is recreated (settings change, reconnect).
class InputListModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("InputListModel is provided by the application.")

    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(QVariantList cameraDevices READ cameraDevices NOTIFY cameraDevicesChanged)
    Q_PROPERTY(QVariantList audioDevices READ audioDevices NOTIFY audioDevicesChanged)
    // NDI sources found on the network ({id, name}); empty until discoverNdiSources().
    Q_PROPERTY(QVariantList ndiSources READ ndiSources NOTIFY ndiSourcesChanged)
    // Why no NDI source can be listed (runtime missing, ...), or empty.
    Q_PROPERTY(QString ndiStatus READ ndiStatus NOTIFY ndiSourcesChanged)
    // NDI discovery could not start only because the NDI runtime is not installed: offer
    // getNdiRuntime().
    Q_PROPERTY(bool ndiRuntimeMissing READ ndiRuntimeMissing NOTIFY ndiSourcesChanged)
    // Windows of other applications ({app, appName, title, size}); empty until refreshWindows().
    Q_PROPERTY(QVariantList windows READ windows NOTIFY windowsChanged)
    // Why no window can be listed (permission missing, ...), or empty.
    Q_PROPERTY(QString windowStatus READ windowStatus NOTIFY windowsChanged)
    Q_PROPERTY(bool canCaptureWindows READ canCaptureWindows CONSTANT)
    Q_PROPERTY(int layersInUse READ layersInUse NOTIFY layersChanged)
    // The project keeps the layers the operator set; Restore Layers shows them again.
    Q_PROPERTY(bool canRestoreLayers READ canRestoreLayers NOTIFY savedLayersChanged)
    Q_PROPERTY(int savedLayerCount READ savedLayerCount NOTIFY savedLayersChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    // Groups of the Inputs panel ({id, name}), in tab order; "All" is not one of them.
    Q_PROPERTY(QVariantList groups READ groups NOTIFY groupsChanged)

public:
    enum Role {
        InputIdRole = Qt::UserRole + 1,
        NameRole,
        TypeRole,
        TypeLabelRole,
        StatusRole,
        StatusMessageRole,
        EnabledRole,
        IsPreviewRole,
        IsProgramRole, // on Program, or on a Program layer
        ShortcutRole,
        HasVideoRole,
        HasAudioRole,
        ToneRole, // test pattern plays its test tone
        // Clips (video files): transport and options.
        HasPlaybackRole,
        PlayingRole,
        EndedRole,
        PositionMsRole,
        DurationMsRole,
        LoopRole,
        AutoPlayRole,
        AutoPauseRole,
        AudioMutedRole,
        PageRole,      // document: page shown, from 1; slideshow: picture; playlist: file; 0 for other inputs
        PageCountRole, // document: 0 while unknown; slideshow: pictures; playlist: files
        TrackTitleRole, // playlist: name of the file playing; empty for other inputs
        LayerRole, // Program layer 1–8, 0: none
        FrozenRole, // frozen on air (switcher::Switcher::setHeld); not saved
        MiniRole,   // shown small in the Inputs panel (marked as done)
        GroupsRole, // ids of the groups the input is in
        HasPtzRole, // a PTZ camera of the project shows its picture through this input
    };
    Q_ENUM(Role)

    InputListModel(application::ProjectManager& projectManager, inputs::InputManager& inputManager,
                   switcher::Switcher& switcher, media::DeviceMonitor* cameraMonitor,
                   media::DeviceMonitor* audioMonitor = nullptr, QObject* parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] QVariantList cameraDevices() const;
    [[nodiscard]] QVariantList audioDevices() const;
    [[nodiscard]] QVariantList ndiSources() const;
    [[nodiscard]] const QString& ndiStatus() const { return m_ndiStatus; }
    [[nodiscard]] bool ndiRuntimeMissing() const { return m_ndiRuntimeMissing; }
    // NDI discovery; started by discoverNdiSources() and by projects with NDI inputs.
    void setNdiMonitor(media::DeviceMonitor* monitor);
    [[nodiscard]] const QVariantList& windows() const { return m_windows; }
    [[nodiscard]] const QString& windowStatus() const { return m_windowStatus; }
    [[nodiscard]] bool canCaptureWindows() const { return m_windowSystem != nullptr; }
    // Window capture of this system (not owned); set before QML loads.
    void setWindowCaptureSystem(media::WindowCaptureSystem* system) { m_windowSystem = system; }
    // Credential store for IP camera passwords (not owned).
    void setSecretStore(core::SecretStore* secrets) { m_secrets = secrets; }
    // Guest server of remote guest inputs, for their links (not owned).
    void setGuestServer(guest::GuestServer* server) { m_guestServer = server; }
    [[nodiscard]] int layersInUse() const;
    [[nodiscard]] bool canRestoreLayers() const;
    [[nodiscard]] int savedLayerCount() const;
    [[nodiscard]] const QString& lastError() const { return m_lastError; }

    Q_INVOKABLE bool addTestPattern();
    // Ids of the cameras another application has open; they cannot be added (a capture
    // device gives its picture to one application only).
    [[nodiscard]] Q_INVOKABLE QStringList camerasInUseElsewhere() const;
    // Lists cameras and audio inputs again now (devices plugged in after the start).
    Q_INVOKABLE void refreshDevices();
    // Refused while another application has the camera open. Pairs the audio input of the
    // same name (capture devices, webcams with a microphone). options: name (of the input;
    // empty: the device's), soundId and soundName (soundId "auto" or missing: the paired
    // input; empty: no sound).
    Q_INVOKABLE bool addCamera(const QString& deviceId, const QString& deviceName,
                               const QVariantMap& options = {});
    // Id of the audio input a camera takes its sound from, empty without sound.
    [[nodiscard]] Q_INVOKABLE QString cameraSound(const QString& inputId) const;
    // Empty id and name: the camera has no sound (no mixer channel).
    Q_INVOKABLE bool setCameraSound(const QString& inputId, const QString& deviceId, const QString& deviceName);
    // sides: stereo, left, right or both (two inputs, one per jack; application::AudioInputSides).
    Q_INVOKABLE bool addAudioInput(const QString& deviceId, const QString& deviceName,
                                   const QString& sides = QStringLiteral("stereo"));
    // Starts NDI discovery (it browses the local network, so only when asked).
    Q_INVOKABLE void discoverNdiSources();
    Q_INVOKABLE bool addNdi(const QString& sourceName);
    // Opens NDI's download of its free runtime in the browser.
    Q_INVOKABLE void getNdiRuntime();
    // Network camera over RTSP. The URL must not contain credentials; the password goes
    // to the credential store before the input is added. Returns false if the URL is not
    // a valid rtsp:// address.
    Q_INVOKABLE bool addIpCamera(const QString& name, const QString& url, const QString& username,
                                 const QString& password);
    // An IP camera input's name, url and username (its password is never handed out).
    [[nodiscard]] Q_INVOKABLE QVariantMap ipCameraSettings(const QString& inputId) const;
    // Changes an IP camera input. values: name, url, username, password; an empty password
    // keeps the stored one. A new password reconnects the camera. False (and lastError) if
    // the address is not valid.
    Q_INVOKABLE bool saveIpCamera(const QString& inputId, const QVariantMap& values);
    // Web page input. values: name, url (an address without scheme gets https://; a local
    // path becomes a file URL), width, height (0 = project), fps, transparent, css. With an
    // inputId the existing input is changed. False (and lastError) if they are not valid.
    Q_INVOKABLE bool saveBrowser(const QString& inputId, const QVariantMap& values);
    // The values above of a browser input, or the defaults for a new one (empty id).
    [[nodiscard]] Q_INVOKABLE QVariantMap browserSettings(const QString& inputId) const;
    // Lists the open windows. The system may ask the user for permission, so only when asked.
    Q_INVOKABLE void refreshWindows();
    // Window input. values: name, app, title, sound. With an inputId the input is changed.
    Q_INVOKABLE bool saveWindow(const QString& inputId, const QVariantMap& values);
    [[nodiscard]] Q_INVOKABLE QVariantMap windowSettings(const QString& inputId) const;
    // Text inputs (see application/text_input.h for kinds and options). addText returns the
    // new input's id, or an empty string (and lastError).
    Q_INVOKABLE QString addText(const QString& kind);
    [[nodiscard]] Q_INVOKABLE QVariantMap textSettings(const QString& inputId) const;
    // Changes the given options; a running text takes them over without a restart.
    Q_INVOKABLE bool saveText(const QString& inputId, const QVariantMap& values);
    // Where the text's box is now, in fractions of the picture; empty while unknown.
    [[nodiscard]] Q_INVOKABLE QRectF textBox(const QString& inputId) const;
    // start, pause, reset (timer, countdown); show, hide.
    Q_INVOKABLE void textCommand(const QString& inputId, const QString& command);
    // Program layers: puts the input on a layer (1–8) over Program, or takes it off again.
    Q_INVOKABLE void toggleLayer(const QString& inputId, int layer);
    Q_INVOKABLE void clearLayers();
    Q_INVOKABLE void restoreLayers();
    // Name of the input on a layer, empty if none.
    [[nodiscard]] Q_INVOKABLE QString layerInputName(int layer) const;
    // auto, full, top-left, top-right, bottom-left, bottom-right.
    [[nodiscard]] Q_INVOKABLE QString layerPosition(const QString& inputId) const;
    Q_INVOKABLE bool setLayerPosition(const QString& inputId, const QString& position);
    // The pictures of a sound (playlist, sound-only clip): [{value, text}], the input's
    // value (empty when it shows no such picture) and a change of it.
    [[nodiscard]] Q_INVOKABLE QVariantList soundPictures() const;
    [[nodiscard]] Q_INVOKABLE QString soundPicture(const QString& inputId) const;
    Q_INVOKABLE bool setSoundPicture(const QString& inputId, const QString& name);
    // Audio visualizer (empty id: the defaults of a new one): {name, bus, soundPicture,
    // transparent}; buses: [{value, text}]. saveVisualizer adds it (empty id) or changes it.
    [[nodiscard]] Q_INVOKABLE QVariantMap visualizerSettings(const QString& inputId) const;
    [[nodiscard]] Q_INVOKABLE QVariantList audioBuses() const;
    Q_INVOKABLE bool saveVisualizer(const QString& inputId, const QVariantMap& values);
    // Remote guest (empty id: the defaults of a new one): {name, quality ("480p", "720p",
    // "1080p": the guest's camera), links (one per address of this computer), port,
    // connected, waiting, status, guestName, problem (this build or system cannot receive
    // guests)}. saveRemoteGuest ({name, quality}) adds one with a new link (empty id) or
    // changes it; returns its id, empty on failure.
    [[nodiscard]] Q_INVOKABLE QVariantMap remoteGuestSettings(const QString& inputId) const;
    Q_INVOKABLE QString saveRemoteGuest(const QString& inputId, const QVariantMap& values);
    Q_INVOKABLE void disconnectGuest(const QString& inputId);
    Q_INVOKABLE void copyText(const QString& text) const;
    // On Program: directly, on a layer, or as a layer of the Program scene.
    [[nodiscard]] Q_INVOKABLE bool isOnAir(const QString& inputId) const;
    [[nodiscard]] Q_INVOKABLE QString fileFromUrl(const QUrl& url) const;
    Q_INVOKABLE void reloadPage(const QString& inputId);
    // Page control (BrowserControlWindow): navigation, and events from PageControlItem.
    Q_INVOKABLE void pageBack(const QString& inputId);
    Q_INVOKABLE void pageForward(const QString& inputId);
    Q_INVOKABLE void pageHome(const QString& inputId);
    // Presses a key on the page (a name of inputs::pageKey: right, pagedown, …).
    Q_INVOKABLE void pageKey(const QString& inputId, const QString& name);
    [[nodiscard]] Q_INVOKABLE bool hasInput(const QString& inputId) const;
    [[nodiscard]] inputs::InputSource* source(const QString& inputId) const;
    Q_INVOKABLE bool addVideoFile(const QUrl& fileUrl);
    Q_INVOKABLE bool addImage(const QUrl& fileUrl);
    Q_INVOKABLE bool addDocument(const QUrl& fileUrl);
    // Shows a page of a document (from 1), also while it is on air.
    Q_INVOKABLE bool showPage(const QString& inputId, int page);
    // Slideshow: its pictures and options for the slideshow dialog ({name, slides: [{file,
    // name, durationMs (0: the default), picture (own placement as JSON text, empty: the
    // default)}], defaultMs, transition, transitionMs,
    // fit, shuffle, loop}); the defaults for an empty id (a new slideshow).
    [[nodiscard]] Q_INVOKABLE QVariantMap slideshowSettings(const QString& inputId) const;
    // Adds a slideshow (empty id) or changes one; a running one changes without starting
    // again. Needs at least one picture.
    Q_INVOKABLE bool saveSlideshow(const QString& inputId, const QVariantMap& values);
    // Image address of a slideshow picture as it is shown in the project's frame: placed by
    // picture (its own placement as JSON text) or, when that is empty, by defaultFit
    // ("fit", "fill", "custom").
    [[nodiscard]] Q_INVOKABLE QString slidePreview(const QString& file, const QString& picture,
                                                   const QString& defaultFit) const;
    // Entries for the slideshow dialog: the picture files among these, in this order, or the
    // pictures of a folder in the order of their names (2 before 10).
    [[nodiscard]] Q_INVOKABLE QVariantList slidesFromFiles(const QList<QUrl>& fileUrls) const;
    [[nodiscard]] Q_INVOKABLE QVariantList slidesFromFolder(const QUrl& folderUrl) const;
    // Playlist: its files and options for the playlist dialog ({name, tracks: [{file, name,
    // found}], loop, shuffle}); the defaults for an empty id (a new playlist).
    [[nodiscard]] Q_INVOKABLE QVariantMap playlistSettings(const QString& inputId) const;
    // Adds a playlist (empty id) or changes one; a playing one goes on with its file when it
    // is still in the list. Needs at least one file.
    Q_INVOKABLE bool savePlaylist(const QString& inputId, const QVariantMap& values);
    // Entries for the playlist dialog from chosen files (sound files only) or a folder (its
    // sound files, sorted by name).
    [[nodiscard]] Q_INVOKABLE QVariantList tracksFromFiles(const QList<QUrl>& fileUrls) const;
    [[nodiscard]] Q_INVOKABLE QVariantList tracksFromFolder(const QUrl& folderUrl) const;
    // Slideshow dialog, one picture's place in the frame. picture: its own placement as JSON
    // text, empty for the slideshow's default (defaultFit: "fit", "fill", "custom").
    // {own, fit ("fit", "fill", "custom"), x, y, width, height (the box it gets in the frame,
    // fractions), cropLeft, cropRight, cropTop, cropBottom}.
    [[nodiscard]] Q_INVOKABLE QVariantMap slidePlacement(const QString& file, const QString& picture,
                                                         const QString& defaultFit) const;
    // The picture's own placement (JSON text) after an edit as on the Picture panel:
    // "fit", "fill", "stretch"; "box" (x, y, width, height in a–d); "crop_left", "crop_right",
    // "crop_top", "crop_bottom" (a). "default" gives the empty text.
    [[nodiscard]] Q_INVOKABLE QString editSlidePlacement(const QString& file, const QString& picture,
                                                         const QString& defaultFit, const QString& edit,
                                                         double a = 0, double b = 0, double c = 0, double d = 0) const;
    // Adds an input per file (dropped on the Inputs panel), in the given order. Files that
    // cannot be added are named together in lastError; the others are added all the same.
    Q_INVOKABLE void addFiles(const QList<QUrl>& fileUrls);
    // "*.mp4 *.mov …" for the file dialogs; kind is "video", "audio", "image" or
    // "document".
    [[nodiscard]] Q_INVOKABLE QString filePatterns(const QString& kind) const;
    // Adds the instant replay input (one per project).
    Q_INVOKABLE bool addReplay();
    [[nodiscard]] Q_INVOKABLE bool hasReplay() const;
    Q_INVOKABLE bool rename(const QString& inputId, const QString& name);
    Q_INVOKABLE bool setEnabled(const QString& inputId, bool enabled);
    Q_INVOKABLE bool setLoop(const QString& inputId, bool loop);
    // Test patterns only: plays a 1 kHz tone (an audio channel in the mixer).
    Q_INVOKABLE bool setTone(const QString& inputId, bool tone);
    Q_INVOKABLE bool remove(const QString& inputId);
    // Starts the input again (and, through reconnectRequested, the PTZ camera linked to it).
    Q_INVOKABLE void reconnect(const QString& inputId);
    // Moves the input to where the other input is (drag and drop in the Inputs panel).
    Q_INVOKABLE bool moveInput(const QString& inputId, const QString& toInputId);
    Q_INVOKABLE bool setMini(const QString& inputId, bool mini);
    [[nodiscard]] QVariantList groups() const;
    // Returns the new group's id, or empty (lastError tells why).
    Q_INVOKABLE QString addGroup(const QString& name);
    Q_INVOKABLE bool renameGroup(const QString& groupId, const QString& name);
    Q_INVOKABLE bool removeGroup(const QString& groupId);
    Q_INVOKABLE bool moveGroup(const QString& groupId, int index);
    Q_INVOKABLE bool setInGroup(const QString& groupId, const QString& inputId, bool member);
    // Freeze on air: Program holds the input's last picture and its sound is out, while the
    // tile and Preview stay live. Only while the input is on air; ends when it goes off air.
    Q_INVOKABLE bool setFrozen(const QString& inputId, bool frozen);

    // Clip transport and options (ignored for live inputs).
    Q_INVOKABLE void togglePlay(const QString& inputId);
    Q_INVOKABLE void restart(const QString& inputId);
    Q_INVOKABLE void seek(const QString& inputId, double positionMs);
    Q_INVOKABLE bool setAutoPlay(const QString& inputId, bool autoPlay);
    Q_INVOKABLE bool setAutoPause(const QString& inputId, bool autoPause);
    Q_INVOKABLE bool setAudioMuted(const QString& inputId, bool muted);

    // Puts the input on Preview (empty clears it).
    Q_INVOKABLE void setPreviewInput(const QString& inputId);
    // Puts the input at a 0-based position on Preview (keyboard shortcuts 1–9).
    Q_INVOKABLE void setPreviewInputAt(int row);
    // Puts the input on Preview and cuts it to Program.
    Q_INVOKABLE void cutToProgram(const QString& inputId);

    // thumbnail: for small pictures, at a reduced rate.
    Q_INVOKABLE void attachSink(const QString& inputId, QVideoSink* sink, bool thumbnail = false);
    Q_INVOKABLE void detachSink(const QString& inputId, QVideoSink* sink);

    Q_INVOKABLE void clearError();

signals:
    void layersChanged();
    void savedLayersChanged();
    void countChanged();
    void cameraDevicesChanged();
    void audioDevicesChanged();
    void ndiSourcesChanged();
    void windowsChanged();
    void lastErrorChanged();
    void groupsChanged();
    // Reconnect was asked for this input: the PTZ camera linked to it connects again too.
    void reconnectRequested(const QUuid& inputId);

private:
    // Width / height of the project's picture (16:9 without a project).
    [[nodiscard]] double canvasShape() const;
    [[nodiscard]] inputs::InputSource::SinkKind sinkKind(QVideoSink* sink) const;
    void onInputsChanged();
    void onSourceReplaced(const QUuid& inputId);
    void onSourceStatusChanged(const QUuid& inputId);
    void onSourcePlaybackChanged(const QUuid& inputId);
    void onTallyChanged();
    void onHeldChanged();
    [[nodiscard]] int rowOf(const QUuid& inputId) const;
    [[nodiscard]] QString uniqueName(const QString& base) const;
    bool addInput(int type, const QString& name, const QJsonObject& settings);
    bool changeInput(const QString& inputId, application::InputType type, const QString& name,
                     const QJsonObject& settings);
    bool report(bool ok, const QString& message);

    application::ProjectManager& m_projectManager;
    inputs::InputManager& m_inputManager;
    switcher::Switcher& m_switcher;
    QPointer<media::DeviceMonitor> m_cameraMonitor;
    QPointer<media::DeviceMonitor> m_audioMonitor;
    QPointer<media::DeviceMonitor> m_ndiMonitor;
    core::SecretStore* m_secrets = nullptr;
    guest::GuestServer* m_guestServer = nullptr;
    media::WindowCaptureSystem* m_windowSystem = nullptr;
    QVariantList m_windows;
    QString m_windowStatus;
    QString m_ndiStatus;
    bool m_ndiRuntimeMissing = false;

    QList<QUuid> m_ids; // row order, mirrors the project
    QHash<QUuid, QList<QPointer<QVideoSink>>> m_sinks;
    QSet<QVideoSink*> m_thumbnailSinks; // those of m_sinks at the reduced rate; compared only
    QString m_lastError;
};

} // namespace fusion::ui
