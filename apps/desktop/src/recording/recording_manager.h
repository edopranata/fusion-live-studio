#pragma once

#include "application/project_manager.h"
#include "output/output_sink.h"
#include "output/remuxer.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

#include <functional>
#include <vector>

#include <cstdint>
#include <memory>

namespace fusion::recording {

enum class RecordingState { Idle, Starting, Recording, Stopping, Error };

[[nodiscard]] QString recordingStateName(RecordingState state);

struct RecordingStatus {
    RecordingState state = RecordingState::Idle;
    QString error;
    QString filePath;       // current recording, or the last one when idle
    std::int64_t durationMs = 0;
    std::uint64_t fileBytes = 0;
    std::uint64_t freeBytes = 0; // free space on the recording volume
    std::uint64_t droppedFrames = 0; // program recording and its ISO recordings
    QString encoder;
    QStringList isoFiles; // ISO recordings of the current (or last) recording
    int isoActive = 0;    // ISO recordings still running
    int converting = 0;   // files being converted to MP4
};

// Records the program (program output video, master audio) to a file with the project's
// recording profile. Inputs marked for ISO recording (application::recordsIso) are recorded
// at the same time, each to its own file ("<name> - <input>.ext") with its own video and
// audio; an ISO failure is reported but does not stop the others. With convertToMp4, each
// finished Matroska file gets an MP4 copy (Remuxer). Refuses to start with less than kMinFreeBytesToStart free on the
// target volume and stops by itself when free space falls below kMinFreeBytesWhileRecording,
// so the file can still be finished.
class RecordingManager : public QObject {
    Q_OBJECT

public:
    static constexpr std::uint64_t kMinFreeBytesToStart = 1024ULL * 1024 * 1024;     // 1 GiB
    static constexpr std::uint64_t kMinFreeBytesWhileRecording = 256ULL * 1024 * 1024; // 256 MiB

    // defaultDirectory is used when the profile has no folder (the user's Movies folder).
    RecordingManager(application::ProjectManager& projectManager,
                     output::OutputSinkFactory& sinkFactory, QString defaultDirectory,
                     QObject* parent = nullptr);
    ~RecordingManager() override;

    void start();
    void stop();
    // Stops and waits until the file is finished (application exit).
    void shutdown(int timeoutMs);

    [[nodiscard]] const RecordingStatus& status() const { return m_status; }
    [[nodiscard]] bool isActive() const;
    // Folder the next recording goes to.
    [[nodiscard]] QString recordingDirectory() const;
    // The folder used when the profile has none (the application's output folder).
    [[nodiscard]] const QString& defaultDirectory() const { return m_defaultDirectory; }
    void setDefaultDirectory(const QString& directory) { m_defaultDirectory = directory; }
    // A free path for a snapshot of Program taken at time, in recordingDirectory():
    // "<project> Program <time>.png" (user request, 2026-12-14). Empty without a project.
    [[nodiscard]] QString snapshotPath(const QDateTime& time) const;

    // File name for a recording of the project started at the given time; characters not
    // allowed in file names are replaced.
    [[nodiscard]] static QString fileNameFor(const QString& projectName, const QDateTime& time,
                                             application::RecordingFormat format);

    // Converts finished recordings to MP4 when the profile asks for it. Optional.
    void setRemuxer(output::Remuxer* remuxer) { m_remuxer = remuxer; }

    // Overrides the free-space query (tests).
    void setFreeSpaceProvider(std::function<std::uint64_t(const QString&)> provider);

signals:
    void statusChanged();
    void errorOccurred(const QString& message);
    // A recording was finished and its file closed (the program recording; ISO files are
    // in status().isoFiles).
    void recordingFinished(const QString& filePath);
    // An MP4 copy of a recording was written.
    void conversionFinished(const QString& mp4Path);

private:
    void onProjectChanged();
    struct IsoRecording {
        QUuid inputId;
        QString inputName;
        QString path;
        std::unique_ptr<output::OutputSink> sink;
    };

    void onSinkState(output::SinkState state);
    void onIsoState(const QUuid& inputId, output::SinkState state);
    void startIso(const application::Project& project, const output::OutputConfig& programConfig,
                  const QString& basePath);
    void stopIso();
    void finishIfDone();
    void convert(const QString& path);
    void releaseSink();
    void updateStats();
    void setState(RecordingState state, const QString& error = {});
    void fail(const QString& message);
    [[nodiscard]] std::uint64_t freeBytes(const QString& directory) const;

    application::ProjectManager& m_projectManager;
    output::OutputSinkFactory& m_sinkFactory;
    QString m_defaultDirectory;
    std::function<std::uint64_t(const QString&)> m_freeSpace;

    QUuid m_projectId;
    std::unique_ptr<output::OutputSink> m_sink;
    bool m_programDone = false;
    std::vector<IsoRecording> m_iso;
    output::Remuxer* m_remuxer = nullptr;
    bool m_convertToMp4 = false;
    QTimer m_statsTimer;
    QElapsedTimer m_clock;
    RecordingStatus m_status;
};

} // namespace fusion::recording
