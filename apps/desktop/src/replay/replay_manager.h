#pragma once

#include "application/project_manager.h"
#include "inputs/input_manager.h"
#include "output/output_sink.h"
#include "output/remuxer.h"

#include <QDateTime>
#include <QObject>
#include <QTimer>
#include <QUuid>

#include <deque>
#include <memory>
#include <optional>
#include <vector>

namespace fusion::replay {

enum class BufferState { Off, Starting, Buffering, Error };

[[nodiscard]] QString bufferStateName(BufferState state);

// A replay cut from the buffer: one clip file and the marked range in it.
struct ReplayEvent {
    int number = 0;     // 1, 2, … within the session
    QString path;       // clip file (Matroska)
    qint64 startMs = 0; // IN point in the clip file
    qint64 endMs = 0;   // OUT point in the clip file
    QDateTime createdAt;

    [[nodiscard]] qint64 durationMs() const { return endMs - startMs; }
};

// Instant replay (Milestone 7a).
//
// While the open project has an enabled replay input, the program (video and master audio)
// is encoded into a rolling buffer of short MPEG-TS segments on disk (an OutputSink with
// Container::SegmentedTs); old segments are deleted, so the buffer holds the replay input's
// buffer length. The operator marks IN and OUT (or takes the last few seconds at once);
// the segments covering the range are joined into one clip file without encoding again
// (Remuxer) and loaded into the replay input, which plays the range at the chosen speed.
// Cut the replay input to Program like any clip: it plays on air (PlaybackDirector).
//
// Storage: the buffer and the clips live in a work folder of their own, emptied when the
// buffer starts and when the project closes. At most kMaxEvents clips are kept.
// Use from the UI thread.
class ReplayManager : public QObject {
    Q_OBJECT

public:
    // Work folders are named after the process id under one root. Removes the folders
    // left by processes that no longer run (an application that crashed or was ended by
    // the shutdown watchdog); folders of running processes and other names stay. Returns
    // the number of folders removed.
    static int removeStaleWorkDirectories(const QString& root);

    static constexpr int kSegmentSeconds = 2;
    static constexpr int kMaxEvents = 20;
    // Time after OUT before the clip is cut, so the encoder has written the last frames.
    static constexpr int kSettleMs = 1000;

    ReplayManager(application::ProjectManager& projectManager, inputs::InputManager& inputManager,
                  output::OutputSinkFactory& sinkFactory, output::Remuxer& remuxer,
                  QString workDirectory, QObject* parent = nullptr);
    ~ReplayManager() override;

    [[nodiscard]] BufferState state() const { return m_state; }
    [[nodiscard]] const QString& error() const { return m_error; }
    [[nodiscard]] QUuid replayInputId() const { return m_replayInputId; }
    // Seconds of program currently in the buffer.
    [[nodiscard]] double bufferedSeconds() const;
    // Frames the running buffer dropped because its encoder could not keep up.
    [[nodiscard]] std::uint64_t droppedFrames() const;
    [[nodiscard]] bool hasMarkIn() const { return m_markIn.has_value(); }
    // Seconds since IN was marked, or -1.
    [[nodiscard]] double secondsSinceMarkIn() const;
    [[nodiscard]] bool isCutting() const { return m_cutting; }
    [[nodiscard]] const std::vector<ReplayEvent>& events() const { return m_events; }
    // Number of the event loaded into the replay input, or 0.
    [[nodiscard]] int currentEvent() const { return m_currentEvent; }
    [[nodiscard]] double speed() const { return m_speed; }

    // Marks the start of a replay at the current program time.
    void markIn();
    // Ends the replay started with markIn() and cuts it.
    void markOut();
    // Cuts the last replaySeconds of the replay input (default 8 s) at once.
    void instantReplay();
    // Loads a cut replay into the replay input.
    void loadEvent(int number);
    // Playback speed of the replay input (0.25 – 1.0).
    void setSpeed(double speed);

    // Stops the buffer and removes its files (application exit).
    void shutdown();

    // Overrides kSettleMs (tests).
    void setSettleMs(int ms) { m_settleMs = ms; }

    // Folder of the rolling buffer and of the clips (tests).
    [[nodiscard]] QString bufferDirectory() const;
    [[nodiscard]] QString eventDirectory() const;

signals:
    void stateChanged();
    void eventsChanged();
    void markChanged();
    void speedChanged();
    void errorOccurred(const QString& message);

private:
    struct Segment {
        QString path;
        qint64 startNs = 0;
    };

    void reconcile();
    void startBuffer(const application::Project& project, const application::InputDefinition& input);
    void stopBuffer();
    void onSinkState(output::SinkState state);
    void onSegmentOpened(const QString& path, qint64 startNs);
    void cut(qint64 inNs, qint64 outNs);
    void finishCut(qint64 inNs, qint64 outNs);
    void loadIntoInput(const ReplayEvent& event);
    void clearEvents();
    void setState(BufferState state, const QString& error = {});
    [[nodiscard]] qint64 now() const;

    application::ProjectManager& m_projectManager;
    inputs::InputManager& m_inputManager;
    output::OutputSinkFactory& m_sinkFactory;
    output::Remuxer& m_remuxer;
    QString m_workDirectory;

    QUuid m_projectId;
    QUuid m_replayInputId;
    int m_bufferSeconds = 0;
    int m_maxSegments = 0;
    std::unique_ptr<output::OutputSink> m_sink;
    std::deque<Segment> m_segments;
    BufferState m_state = BufferState::Off;
    QString m_error;

    std::optional<qint64> m_markIn;
    bool m_cutting = false;
    std::vector<ReplayEvent> m_events;
    int m_nextEvent = 1;
    int m_currentEvent = 0;
    double m_speed = 1.0;
    int m_settleMs = kSettleMs;
};

} // namespace fusion::replay
