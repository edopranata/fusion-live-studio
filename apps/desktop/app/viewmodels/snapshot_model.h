#pragma once

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

namespace fusion::application {
class ProjectManager;
}
namespace fusion::recording {
class RecordingManager;
}
namespace fusion::switcher {
class ProgramOutput;
}

namespace fusion::ui {

// Snapshot of Program (user request, 2026-12-14): the frame on air at the project's size,
// layers included, saved as PNG beside the recordings ("<project> Program <time>.png").
// The picture is taken on the UI thread; the file is written on a worker thread.
class SnapshotModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("SnapshotModel is provided by the application.")
    Q_PROPERTY(bool canTake READ canTake NOTIFY canTakeChanged)
    // File name of the last snapshot saved; empty before the first.
    Q_PROPERTY(QString lastFileName READ lastFileName NOTIFY saved)

public:
    SnapshotModel(application::ProjectManager& projectManager, switcher::ProgramOutput& output,
                  recording::RecordingManager& recording, QObject* parent = nullptr);

    [[nodiscard]] bool canTake() const;
    [[nodiscard]] QString lastFileName() const;

    Q_INVOKABLE void take();
    // Opens the folder of the last snapshot in the file manager.
    Q_INVOKABLE void showFolder();

signals:
    void canTakeChanged();
    void saved(const QString& fileName);
    void errorOccurred(const QString& message);

private:
    void onWritten(const QString& path, bool ok);

    application::ProjectManager& m_projectManager;
    switcher::ProgramOutput& m_output;
    recording::RecordingManager& m_recording;
    QString m_lastPath;
};

} // namespace fusion::ui
