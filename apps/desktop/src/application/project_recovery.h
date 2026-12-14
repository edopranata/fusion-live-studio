#pragma once

#include "core/result.h"

#include <QDateTime>
#include <QObject>
#include <QString>
#include <QTimer>

#include <optional>

namespace fusion::application {

class ProjectManager;

// Autosave and crash recovery of the open project.
//
// While the project has unsaved changes, a copy of it as it is in memory is written now
// and then (interval) to a recovery folder: "<project id>.flsproj", with
// "<project id>.json" naming the project's file and the time. The project's own file is
// never touched. The copy is deleted when the project is saved or its changes are
// discarded; one that is left (the application ended without either) is offered when the
// project is opened again, if it is newer than the project's file.
//
// Threading: UI thread, like ProjectManager. Copies older than 30 days are deleted.
class ProjectRecovery : public QObject {
    Q_OBJECT

public:
    static constexpr int kDefaultIntervalMs = 30'000;
    static constexpr int kKeepDays = 30;

    struct Copy {
        QString filePath;    // the recovery copy
        QDateTime writtenAt; // UTC
    };

    ProjectRecovery(ProjectManager& projectManager, QString folder,
                    int intervalMs = kDefaultIntervalMs, QObject* parent = nullptr);

    // A copy of the open project left from an earlier run (none once restored or
    // discarded, or after the first copy of this run).
    [[nodiscard]] const std::optional<Copy>& available() const { return m_available; }

    // Takes over the copy that is available: the project shows its unsaved changes again.
    core::Result<void> restore();
    // Deletes the open project's copy: the changes are not wanted (also after "Don't
    // save"), or the copy offered is not wanted.
    void discard();

    // Writes the copy now if there are unsaved changes not yet in it (the timer does this
    // every interval). False on a write error, which is logged.
    bool writeNow();

    [[nodiscard]] const QString& folder() const { return m_folder; }

    // Application settings: copies on or off, and how often. Off writes no more copies;
    // one already written is still offered and deleted as above.
    void setEnabled(bool enabled);
    void setIntervalMs(int intervalMs);
    [[nodiscard]] bool isEnabled() const { return m_enabled; }
    [[nodiscard]] int intervalMs() const { return m_timer.interval(); }

signals:
    void availableChanged();

private:
    void onProjectOpened();
    void onChange();
    [[nodiscard]] QString copyPath(const QString& projectId) const;
    [[nodiscard]] QString infoPath(const QString& projectId) const;
    [[nodiscard]] QString currentProjectId() const;
    void removeCopy(const QString& projectId);
    void removeOldCopies();
    void setAvailable(std::optional<Copy> copy);

    ProjectManager& m_projectManager;
    QString m_folder;
    QTimer m_timer;
    bool m_enabled = true;
    bool m_changedSinceCopy = false;
    bool m_restoring = false; // restoreFrom opens the project again: no offer then
    std::optional<Copy> m_available;
};

} // namespace fusion::application
