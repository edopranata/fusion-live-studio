#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QString>
#include <QTimer>
#include <QVariantMap>

#include "output/drop_monitor.h"

namespace fusion::application {
class ProjectManager;
}
namespace fusion::core {
class ResourceMonitor;
}
namespace fusion::recording {
class RecordingManager;
}
namespace fusion::replay {
class ReplayManager;
}
namespace fusion::streaming {
class StreamingManager;
}

namespace fusion::ui {

// Streaming, recording and resource status for the top bar and status bar, and the
// project's output settings for the Output Settings dialog. The stream key is write-only:
// QML can set or clear it and learn whether one is stored, never read it back.
class OutputViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("OutputViewModel is provided by the application.")

    // Streaming
    Q_PROPERTY(QString streamState READ streamState NOTIFY streamChanged)
    Q_PROPERTY(bool streaming READ streaming NOTIFY streamChanged)
    Q_PROPERTY(QString streamTime READ streamTime NOTIFY streamChanged)
    Q_PROPERTY(double streamBitrateKbps READ streamBitrateKbps NOTIFY streamChanged)
    Q_PROPERTY(int streamDroppedFrames READ streamDroppedFrames NOTIFY streamChanged)
    Q_PROPERTY(int streamReconnects READ streamReconnects NOTIFY streamChanged)
    Q_PROPERTY(int streamRetryInSec READ streamRetryInSec NOTIFY streamChanged)
    Q_PROPERTY(QString streamError READ streamError NOTIFY streamChanged)
    Q_PROPERTY(QString streamEncoder READ streamEncoder NOTIFY streamChanged)
    Q_PROPERTY(bool hasStreamKey READ hasStreamKey NOTIFY streamKeyChanged)
    Q_PROPERTY(bool streamKeysPersistent READ streamKeysPersistent CONSTANT)
    // Every stream destination (main first) with its status, for the STREAM popup:
    // id ("" for the main one), name, isMain, enabled, configured, hasKey, state, time,
    // bitrateKbps, droppedFrames, reconnects, retryInSec, error.
    Q_PROPERTY(QVariantList destinations READ destinations NOTIFY destinationsChanged)
    Q_PROPERTY(int maxExtraStreams READ maxExtraStreams CONSTANT)
    // Recording
    Q_PROPERTY(QString recordState READ recordState NOTIFY recordChanged)
    Q_PROPERTY(bool recording READ recording NOTIFY recordChanged)
    Q_PROPERTY(QString recordTime READ recordTime NOTIFY recordChanged)
    Q_PROPERTY(QString recordFileSize READ recordFileSize NOTIFY recordChanged)
    Q_PROPERTY(QString recordFreeSpace READ recordFreeSpace NOTIFY recordChanged)
    Q_PROPERTY(QString recordFile READ recordFile NOTIFY recordChanged)
    Q_PROPERTY(QString recordError READ recordError NOTIFY recordChanged)
    Q_PROPERTY(int recordDroppedFrames READ recordDroppedFrames NOTIFY recordChanged)
    Q_PROPERTY(int recordIsoCount READ recordIsoCount NOTIFY recordChanged)
    Q_PROPERTY(bool recordConverting READ recordConverting NOTIFY recordChanged)
    // Outputs (recording, stream, replay buffer) lost frames in the last seconds: the
    // computer cannot encode all of them in time.
    Q_PROPERTY(bool framesDropping READ framesDropping NOTIFY droppingChanged)
    Q_PROPERTY(QString droppingOutputs READ droppingOutputs NOTIFY droppingChanged)
    // Resources
    Q_PROPERTY(double cpuPercent READ cpuPercent NOTIFY resourcesChanged)
    // The same use as a share of all cores (100 = every core busy), and their number.
    Q_PROPERTY(double cpuSharePercent READ cpuSharePercent NOTIFY resourcesChanged)
    Q_PROPERTY(int logicalCores READ logicalCores NOTIFY resourcesChanged)
    Q_PROPERTY(QString memoryText READ memoryText NOTIFY resourcesChanged)
    // Network traffic of the whole computer in Mbit/s (all applications); −1 when unknown.
    Q_PROPERTY(double networkUploadMbps READ networkUploadMbps NOTIFY resourcesChanged)
    Q_PROPERTY(double networkDownloadMbps READ networkDownloadMbps NOTIFY resourcesChanged)
    // Settings
    Q_PROPERTY(bool hasProject READ hasProject NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY settingsChanged)
    // The application's output folder, used when the project has no recording folder.
    Q_PROPERTY(QString defaultRecordingDirectory READ defaultRecordingDirectory NOTIFY defaultRecordingDirectoryChanged)
    Q_PROPERTY(QString autoEncoderName READ autoEncoderName CONSTANT)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)

public:
    OutputViewModel(application::ProjectManager& projectManager,
                    streaming::StreamingManager& streaming, recording::RecordingManager& recording,
                    core::ResourceMonitor& resources, QString autoEncoderName, replay::ReplayManager* replay = nullptr,
                    QObject* parent = nullptr);

    [[nodiscard]] QString streamState() const;
    [[nodiscard]] bool streaming() const;
    [[nodiscard]] QString streamTime() const;
    [[nodiscard]] double streamBitrateKbps() const;
    [[nodiscard]] int streamDroppedFrames() const;
    [[nodiscard]] int streamReconnects() const;
    [[nodiscard]] int streamRetryInSec() const;
    [[nodiscard]] QString streamError() const;
    [[nodiscard]] QString streamEncoder() const;
    [[nodiscard]] bool hasStreamKey() const;
    [[nodiscard]] bool streamKeysPersistent() const;
    [[nodiscard]] QVariantList destinations() const;
    [[nodiscard]] int maxExtraStreams() const;

    [[nodiscard]] QString recordState() const;
    [[nodiscard]] bool recording() const;
    [[nodiscard]] QString recordTime() const;
    [[nodiscard]] QString recordFileSize() const;
    [[nodiscard]] QString recordFreeSpace() const;
    [[nodiscard]] QString recordFile() const;
    [[nodiscard]] QString recordError() const;
    [[nodiscard]] int recordDroppedFrames() const;
    [[nodiscard]] int recordIsoCount() const;
    [[nodiscard]] bool recordConverting() const;
    [[nodiscard]] bool framesDropping() const { return m_drops.dropping(); }
    [[nodiscard]] QString droppingOutputs() const;

    [[nodiscard]] double cpuPercent() const;
    [[nodiscard]] double cpuSharePercent() const;
    [[nodiscard]] int logicalCores() const;
    [[nodiscard]] QString memoryText() const;
    [[nodiscard]] double networkUploadMbps() const;
    [[nodiscard]] double networkDownloadMbps() const;

    [[nodiscard]] bool hasProject() const;
    [[nodiscard]] QVariantMap settings() const;
    [[nodiscard]] QString defaultRecordingDirectory() const;
    // Sets the folder used when the project has none (the application's output folder).
    void setDefaultRecordingDirectory(const QString& directory);
    [[nodiscard]] const QString& autoEncoderName() const { return m_autoEncoder; }
    [[nodiscard]] const QString& lastError() const { return m_lastError; }

    Q_INVOKABLE void toggleStreaming();
    Q_INVOKABLE void stopStreaming();
    Q_INVOKABLE void toggleRecording();
    // Validates and stores the settings map (same keys as settings()); false on error.
    Q_INVOKABLE bool saveSettings(const QVariantMap& values);
    // Stores the stream key in the credential store; an empty key removes it.
    Q_INVOKABLE void setStreamKey(const QString& key);
    // Id for a new additional destination (settings "extraStreams" entries need one).
    Q_INVOKABLE QString newDestinationId() const;
    // Stores the key of a destination ("" = main); an empty key removes it.
    Q_INVOKABLE void setDestinationKey(const QString& destinationId, const QString& key);
    Q_INVOKABLE void startDestination(const QString& destinationId);
    Q_INVOKABLE void stopDestination(const QString& destinationId);
    // Folder path from a QML FolderDialog URL.
    Q_INVOKABLE QString folderFromUrl(const QUrl& url) const;
    Q_INVOKABLE void openRecordingFolder();

    // "1.5 GB", "820 MB" (decimal units, like the system file managers).
    [[nodiscard]] static QString formatBytes(std::uint64_t bytes);
    // "01:02:03"
    [[nodiscard]] static QString formatDuration(std::int64_t milliseconds);

signals:
    void defaultRecordingDirectoryChanged();
    void streamChanged();
    void streamKeyChanged();
    void destinationsChanged();
    void recordChanged();
    void resourcesChanged();
    void settingsChanged();
    void lastErrorChanged();
    void droppingChanged();

private:
    void setLastError(const QString& message);
    void checkDrops();

    application::ProjectManager& m_projectManager;
    streaming::StreamingManager& m_streaming;
    recording::RecordingManager& m_recording;
    core::ResourceMonitor& m_resources;
    replay::ReplayManager* m_replay;
    output::DropMonitor m_drops;
    QTimer m_dropTimer;
    QString m_autoEncoder;
    QString m_lastError;
};

} // namespace fusion::ui
