#pragma once

#include "core/result.h"

#include <QObject>
#include <QQmlEngine>
#include <QString>
#include <QStringList>
#include <QUrl>

namespace fusion::application {
class ProjectManager;
class ProjectRecovery;
}
namespace fusion::core {
class AppSettings;
}

namespace fusion::ui {

// Presentation-layer adapter between QML and the ProjectManager / AppSettings services.
// QML never touches the database or the file system directly.
class ProjectViewModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("ProjectViewModel is provided by the application.")

    Q_PROPERTY(bool hasProject READ hasProject NOTIFY projectChanged)
    Q_PROPERTY(QString projectName READ projectName NOTIFY projectChanged)
    Q_PROPERTY(QString filePath READ filePath NOTIFY projectChanged)
    Q_PROPERTY(int videoWidth READ videoWidth NOTIFY projectChanged)
    Q_PROPERTY(int videoHeight READ videoHeight NOTIFY projectChanged)
    Q_PROPERTY(double frameRate READ frameRate NOTIFY projectChanged)
    Q_PROPERTY(QString formatSummary READ formatSummary NOTIFY projectChanged)
    Q_PROPERTY(bool dirty READ isDirty NOTIFY dirtyChanged)
    Q_PROPERTY(QStringList recentProjects READ recentProjects NOTIFY recentProjectsChanged)
    Q_PROPERTY(QUrl defaultFolder READ defaultFolder NOTIFY recentProjectsChanged)
    Q_PROPERTY(int defaultVideoWidth READ defaultVideoWidth NOTIFY recentProjectsChanged)
    Q_PROPERTY(int defaultVideoHeight READ defaultVideoHeight NOTIFY recentProjectsChanged)
    Q_PROPERTY(int defaultFrameRate READ defaultFrameRate NOTIFY recentProjectsChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    // Unsaved changes of the open project left by a run that ended without saving
    // (application::ProjectRecovery), and when they were made (local time).
    Q_PROPERTY(bool recoveryAvailable READ recoveryAvailable NOTIFY recoveryChanged)
    Q_PROPERTY(QString recoveryTime READ recoveryTime NOTIFY recoveryChanged)

public:
    ProjectViewModel(application::ProjectManager& projectManager, core::AppSettings& settings,
                     QObject* parent = nullptr);

    [[nodiscard]] bool hasProject() const;
    [[nodiscard]] QString projectName() const;
    [[nodiscard]] QString filePath() const;
    [[nodiscard]] int videoWidth() const;
    [[nodiscard]] int videoHeight() const;
    [[nodiscard]] double frameRate() const;
    [[nodiscard]] QString formatSummary() const;
    [[nodiscard]] bool isDirty() const;
    [[nodiscard]] QStringList recentProjects() const;
    [[nodiscard]] QUrl defaultFolder() const;
    [[nodiscard]] int defaultVideoWidth() const;
    [[nodiscard]] int defaultVideoHeight() const;
    [[nodiscard]] int defaultFrameRate() const;
    [[nodiscard]] const QString& lastError() const { return m_lastError; }
    [[nodiscard]] bool recoveryAvailable() const;
    [[nodiscard]] QString recoveryTime() const;

    // Autosave and recovery; without it there is none.
    void setRecovery(application::ProjectRecovery* recovery);

    Q_INVOKABLE bool createProject(const QUrl& fileUrl, const QString& name, int width, int height,
                                   int frameRate);
    Q_INVOKABLE bool openProject(const QUrl& fileUrl);
    Q_INVOKABLE bool openRecentProject(const QString& filePath);
    Q_INVOKABLE bool saveProject();
    Q_INVOKABLE bool saveProjectAs(const QUrl& fileUrl);
    Q_INVOKABLE bool updateProjectSettings(const QString& name, int width, int height,
                                           int frameRate);
    Q_INVOKABLE bool exportConfiguration(const QUrl& fileUrl);
    Q_INVOKABLE void closeProject();
    Q_INVOKABLE void clearError();
    // Takes over the unsaved changes offered (the project then has unsaved changes).
    Q_INVOKABLE bool restoreRecovery();
    // The open project's unsaved changes are not wanted (the offer, or "Don't Save"):
    // their recovery copy is deleted.
    Q_INVOKABLE void discardRecovery();

signals:
    void projectChanged();
    void dirtyChanged();
    void recentProjectsChanged();
    void lastErrorChanged();
    void recoveryChanged();

private:
    bool handle(const core::Result<void>& result);
    void rememberCurrentProject();
    void persistSettings();

    application::ProjectManager& m_projectManager;
    core::AppSettings& m_settings;
    application::ProjectRecovery* m_recovery = nullptr;
    QString m_lastError;
};

} // namespace fusion::ui
