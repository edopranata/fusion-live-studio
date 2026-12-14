#pragma once

#include <QAbstractListModel>
#include <QList>
#include <QQmlEngine>
#include <QUuid>

namespace fusion::application {
class ProjectManager;
}
namespace fusion::switcher {
class Switcher;
}

namespace fusion::ui {

// QML model of the project's scenes with tally (preview/program). A scene is a source of
// the switcher: it is put on Preview and switched to Program like an input.
class SceneListModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("SceneListModel is provided by the application.")

    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)

public:
    enum Role {
        SceneIdRole = Qt::UserRole + 1,
        NameRole,
        LayerCountRole,
        IsPreviewRole,
        IsProgramRole,
    };
    Q_ENUM(Role)

    SceneListModel(application::ProjectManager& projectManager, switcher::Switcher& switcher,
                   QObject* parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] const QString& lastError() const { return m_lastError; }

    // Adds an empty scene and puts it on Preview, ready for editing. Returns its id, or
    // an empty string on failure.
    Q_INVOKABLE QString addScene();
    Q_INVOKABLE bool rename(const QString& sceneId, const QString& name);
    Q_INVOKABLE bool duplicate(const QString& sceneId);
    Q_INVOKABLE bool remove(const QString& sceneId);
    // Moves the scene one place up (-1) or down (+1) in the list.
    Q_INVOKABLE bool move(const QString& sceneId, int delta);

    Q_INVOKABLE void setPreviewScene(const QString& sceneId);
    // Puts the scene on Preview and cuts it to Program.
    Q_INVOKABLE void cutToProgram(const QString& sceneId);

    Q_INVOKABLE void clearError();

signals:
    void countChanged();
    void lastErrorChanged();

private:
    void onScenesChanged();
    void onTallyChanged();
    [[nodiscard]] int rowOf(const QUuid& sceneId) const;
    [[nodiscard]] QString uniqueName(const QString& base) const;
    bool report(bool ok, const QString& message);

    application::ProjectManager& m_projectManager;
    switcher::Switcher& m_switcher;
    QList<QUuid> m_ids; // row order, mirrors the project
    QString m_lastError;
};

} // namespace fusion::ui
