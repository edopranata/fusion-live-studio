#pragma once

#include <QAbstractListModel>
#include <QList>
#include <QQmlEngine>
#include <QUuid>
#include <QVariantList>

#include <functional>

namespace fusion::application {
class ProjectManager;
struct SceneDefinition;
struct SceneItem;
} // namespace fusion::application
namespace fusion::switcher {
class Switcher;
}

namespace fusion::ui {

// Editor of the scene on Preview: its layers, top layer first, with all layer
// properties. Every change is applied to the project at once; the running scene follows
// it live (Preview monitor), and so does Program when the same scene is on air.
//
// Geometry is in fractions of the canvas (x, y, width, height), crop in fractions of the
// source, as stored in the project.
class SceneEditorModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("SceneEditorModel is provided by the application.")

    Q_PROPERTY(bool active READ active NOTIFY sceneChanged)
    Q_PROPERTY(QString sceneId READ sceneId NOTIFY sceneChanged)
    Q_PROPERTY(QString sceneName READ sceneName NOTIFY sceneChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(QString selectedLayerId READ selectedLayerId WRITE setSelectedLayerId NOTIFY
                   selectedLayerChanged)
    Q_PROPERTY(int selectedRow READ selectedRow NOTIFY selectedLayerChanged)
    Q_PROPERTY(QVariantList sources READ sources NOTIFY sourcesChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)

public:
    enum Role {
        LayerIdRole = Qt::UserRole + 1,
        SourceIdRole,
        SourceNameRole,
        XRole,
        YRole,
        WidthRole,
        HeightRole,
        OpacityRole,
        CropLeftRole,
        CropTopRole,
        CropRightRole,
        CropBottomRole,
        LayerVisibleRole,
        ChromaEnabledRole,
        ChromaColorRole,
        CustomColorRole,
        SimilarityRole,
        SmoothnessRole,
        SelectedRole,
    };
    Q_ENUM(Role)

    SceneEditorModel(application::ProjectManager& projectManager, switcher::Switcher& switcher,
                     QObject* parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    [[nodiscard]] bool active() const { return !m_sceneId.isNull(); }
    [[nodiscard]] QString sceneId() const;
    [[nodiscard]] QString sceneName() const;
    [[nodiscard]] QString selectedLayerId() const;
    void setSelectedLayerId(const QString& layerId);
    [[nodiscard]] int selectedRow() const;
    // Inputs that can be added as layers: [{id, name}].
    [[nodiscard]] QVariantList sources() const;
    [[nodiscard]] const QString& lastError() const { return m_lastError; }

    // Adds the input as a full-screen layer on top and selects it.
    Q_INVOKABLE bool addLayer(const QString& sourceId);
    Q_INVOKABLE bool removeLayer(const QString& layerId);
    // Moves the layer one step up (+1, towards the top) or down (-1).
    Q_INVOKABLE bool moveLayer(const QString& layerId, int delta);
    // Position and size in canvas fractions; clamped to the allowed range.
    Q_INVOKABLE bool setGeometry(const QString& layerId, double x, double y, double width,
                                 double height);
    // name: opacity, visible, cropLeft, cropTop, cropRight, cropBottom, chromaEnabled,
    // chromaColor ("green", "blue", "custom"), customColor ("#rrggbb"), similarity,
    // smoothness, x, y, width, height. Numbers are clamped to the allowed range.
    Q_INVOKABLE bool setLayerProperty(const QString& layerId, const QString& name,
                                      const QVariant& value);
    // preset: full, pip-top-left, pip-top-right, pip-bottom-left, pip-bottom-right,
    // left-half, right-half.
    Q_INVOKABLE bool applyPreset(const QString& layerId, const QString& preset);

    Q_INVOKABLE void clearError();

signals:
    void sceneChanged();
    void countChanged();
    void selectedLayerChanged();
    void sourcesChanged();
    void lastErrorChanged();

private:
    void refresh();
    [[nodiscard]] const application::SceneDefinition* scene() const;
    [[nodiscard]] const application::SceneItem* itemAt(int row) const;
    bool modifyScene(const std::function<bool(application::SceneDefinition&)>& change);
    bool modifyLayer(const QString& layerId,
                     const std::function<bool(application::SceneItem&)>& change);
    bool report(bool ok, const QString& message);

    application::ProjectManager& m_projectManager;
    switcher::Switcher& m_switcher;
    QUuid m_sceneId;           // scene on Preview, or null
    QList<QUuid> m_layerIds;   // row order: top layer first
    QUuid m_selectedLayerId;
    QString m_lastError;
};

} // namespace fusion::ui
