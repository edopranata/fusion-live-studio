#include "viewmodels/snapshot_model.h"

#include "application/project_manager.h"
#include "core/logging.h"
#include "recording/recording_manager.h"
#include "switcher/program_output.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QPointer>
#include <QThreadPool>
#include <QUrl>
#include <QVideoFrame>

namespace fusion::ui {

SnapshotModel::SnapshotModel(application::ProjectManager& projectManager,
                             switcher::ProgramOutput& output, recording::RecordingManager& recording,
                             QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_output(output), m_recording(recording)
{
    connect(&m_output, &switcher::ProgramOutput::statusChanged, this, &SnapshotModel::canTakeChanged);
    connect(&m_projectManager, &application::ProjectManager::projectChanged, this,
            &SnapshotModel::canTakeChanged);
}

bool SnapshotModel::canTake() const
{
    return m_projectManager.currentProject().has_value() &&
           m_output.status() == switcher::OutputStatus::Running;
}

QString SnapshotModel::lastFileName() const
{
    return QFileInfo(m_lastPath).fileName();
}

void SnapshotModel::take()
{
    QVideoFrame frame = m_output.lastFrame();
    if (!canTake() || !frame.isValid()) {
        emit errorOccurred(tr("There is no picture on Program to save yet."));
        return;
    }
    const QImage image = frame.toImage();
    if (image.isNull()) {
        emit errorOccurred(tr("The picture on Program could not be read."));
        return;
    }
    const QString path = m_recording.snapshotPath(QDateTime::currentDateTime());
    if (path.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath())) {
        emit errorOccurred(tr("Cannot create the folder \"%1\".").arg(QFileInfo(path).absolutePath()));
        return;
    }
    // PNG of a 1080p picture takes about a tenth of a second: not on the UI thread.
    QPointer<SnapshotModel> self(this);
    QThreadPool::globalInstance()->start([image, path, self]() {
        const bool ok = image.save(path, "PNG");
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, path, ok]() {
            if (self) {
                self->onWritten(path, ok);
            }
        }, Qt::QueuedConnection);
    });
}

void SnapshotModel::onWritten(const QString& path, bool ok)
{
    if (!ok) {
        qCWarning(lcUi) << "Snapshot of Program could not be written";
        emit errorOccurred(tr("Cannot save the snapshot \"%1\".").arg(path));
        return;
    }
    m_lastPath = path;
    qCInfo(lcUi).noquote() << "Snapshot of Program saved:" << QFileInfo(path).fileName();
    emit saved(QFileInfo(path).fileName());
}

void SnapshotModel::showFolder()
{
    const QString folder = m_lastPath.isEmpty() ? m_recording.recordingDirectory() : QFileInfo(m_lastPath).absolutePath();
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(folder))) {
        emit errorOccurred(tr("Cannot open the folder \"%1\".").arg(folder));
    }
}

} // namespace fusion::ui
