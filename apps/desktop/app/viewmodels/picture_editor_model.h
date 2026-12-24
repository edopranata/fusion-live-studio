#pragma once

#include "application/picture_placement.h"

#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QSize>
#include <QString>
#include <QTimer>
#include <QUuid>
#include <QVariant>

#include <optional>

namespace fusion::application {
class ProjectManager;
}
namespace fusion::inputs {
class InputManager;
class InputSource;
} // namespace fusion::inputs
namespace fusion::switcher {
class Switcher;
}

namespace fusion::ui {

// How the picture of the input on Preview fills the screen: whole, filled, or stretched into
// a box dragged on the Preview monitor; and its crop. Changes are applied at once, also on
// Program when the same input is on air.
class PictureEditorModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("PictureEditorModel is provided by the application.")

    // An input with video is on Preview (not a scene, which has layers instead).
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(QString inputName READ inputName NOTIFY changed)
    Q_PROPERTY(bool onProgram READ onProgram NOTIFY changed)
    // Program layer of the input (1-8), or 0; and where that layer shows it ("auto": as
    // placed here; "full" and the corners ignore the size and place set here).
    Q_PROPERTY(int layer READ layer NOTIFY changed)
    Q_PROPERTY(QString layerPosition READ layerPosition NOTIFY changed)
    Q_PROPERTY(QString fit READ fit NOTIFY changed) // fit, fill, custom
    Q_PROPERTY(bool isDefault READ isDefault NOTIFY changed)
    // Where the picture is now, in fractions of the screen, whatever the fit.
    Q_PROPERTY(double x READ x NOTIFY changed)
    Q_PROPERTY(double y READ y NOTIFY changed)
    Q_PROPERTY(double width READ width NOTIFY changed)
    Q_PROPERTY(double height READ height NOTIFY changed)
    Q_PROPERTY(double cropLeft READ cropLeft NOTIFY changed)
    Q_PROPERTY(double cropTop READ cropTop NOTIFY changed)
    Q_PROPERTY(double cropRight READ cropRight NOTIFY changed)
    Q_PROPERTY(double cropBottom READ cropBottom NOTIFY changed)
    // For PlacedVideo: {x, y, width, height, sourceX, sourceY, sourceWidth, sourceHeight} in
    // fractions, or null when the picture is simply shown whole.
    // Style: sizes in pixels of a 1080-line picture, colour "#rrggbb", opacity 0–1.
    Q_PROPERTY(int borderWidth READ borderWidth NOTIFY changed)
    Q_PROPERTY(QString borderColor READ borderColor NOTIFY changed)
    Q_PROPERTY(int cornerRadius READ cornerRadius NOTIFY changed)
    Q_PROPERTY(double opacity READ opacity NOTIFY changed)
    Q_PROPERTY(bool mirror READ mirror NOTIFY changed)
    Q_PROPERTY(int shadow READ shadow NOTIFY changed)
    Q_PROPERTY(bool styleIsDefault READ styleIsDefault NOTIFY changed)
    // Delay of a live source's picture and its sound (application::pictureDelayMs).
    Q_PROPERTY(bool delayAvailable READ delayAvailable NOTIFY changed)
    Q_PROPERTY(int delayMs READ delayMs NOTIFY changed)
    // How late the source's sound is; holds its picture alone back (application::soundLateMs).
    Q_PROPERTY(bool soundLateAvailable READ soundLateAvailable NOTIFY changed)
    Q_PROPERTY(int soundLateMs READ soundLateMs NOTIFY changed)
    Q_PROPERTY(QVariant placement READ placement NOTIFY changed)
    // The frame with its handles is shown on Preview. Ends when Preview changes.
    Q_PROPERTY(bool adjusting READ adjusting WRITE setAdjusting NOTIFY adjustingChanged)

public:
    PictureEditorModel(application::ProjectManager& projectManager, inputs::InputManager& inputManager,
                       switcher::Switcher& switcher, QObject* parent = nullptr);

    [[nodiscard]] bool active() const { return !m_inputId.isNull(); }
    [[nodiscard]] QString inputName() const;
    [[nodiscard]] bool onProgram() const;
    [[nodiscard]] int layer() const;
    [[nodiscard]] QString layerPosition() const;
    [[nodiscard]] QString fit() const { return application::pictureFitName(m_placement.fit); }
    // Size, place and crop are the default ones (whatever the style).
    [[nodiscard]] bool isDefault() const
    {
        application::PicturePlacement place = m_placement;
        place.style = {};
        return place.isDefault();
    }
    [[nodiscard]] double x() const { return geometry().x; }
    [[nodiscard]] double y() const { return geometry().y; }
    [[nodiscard]] double width() const { return geometry().width; }
    [[nodiscard]] double height() const { return geometry().height; }
    [[nodiscard]] double cropLeft() const { return m_placement.cropLeft; }
    [[nodiscard]] double cropTop() const { return m_placement.cropTop; }
    [[nodiscard]] double cropRight() const { return m_placement.cropRight; }
    [[nodiscard]] double cropBottom() const { return m_placement.cropBottom; }
    [[nodiscard]] int borderWidth() const { return m_placement.style.borderWidth; }
    [[nodiscard]] QString borderColor() const;
    [[nodiscard]] int cornerRadius() const { return m_placement.style.cornerRadius; }
    [[nodiscard]] double opacity() const { return m_placement.style.opacity; }
    [[nodiscard]] bool mirror() const { return m_placement.style.mirror; }
    [[nodiscard]] int shadow() const { return m_placement.style.shadow; }
    [[nodiscard]] bool styleIsDefault() const { return m_placement.style.isDefault(); }
    [[nodiscard]] bool delayAvailable() const;
    [[nodiscard]] int delayMs() const;
    // Restarts the source with the new delay (a moment without picture).
    Q_INVOKABLE void setDelayMs(int ms);
    [[nodiscard]] bool soundLateAvailable() const;
    [[nodiscard]] int soundLateMs() const;
    Q_INVOKABLE void setSoundLateMs(int ms);
    [[nodiscard]] QVariant placement() const;
    [[nodiscard]] bool adjusting() const { return m_adjusting; }
    void setAdjusting(bool adjusting);

    // fit: the whole picture; fill: no bars; stretch: the whole picture over the whole screen.
    Q_INVOKABLE void applyPreset(const QString& preset);
    // Stretches the picture into a box, in fractions of the screen.
    Q_INVOKABLE void setBox(double x, double y, double width, double height);
    // edge: left, top, right, bottom; value: fraction of the picture.
    Q_INVOKABLE void setCrop(const QString& edge, double value);
    // Size, place and crop back to Fit; the style stays.
    Q_INVOKABLE void reset();
    // key: borderWidth, borderColor ("#rrggbb"), cornerRadius, opacity, mirror, shadow.
    Q_INVOKABLE void setStyle(const QString& key, const QVariant& value);
    Q_INVOKABLE void resetStyle();
    // Lets the input's Program layer show it as placed here (layer position "auto").
    Q_INVOKABLE void useOnLayer();

signals:
    void changed();
    void adjustingChanged();

private:
    void refresh();
    void attachSource();
    void onFrame();
    void apply(const application::PicturePlacement& placement);
    void store();
    [[nodiscard]] application::PictureGeometry geometry() const;

    application::ProjectManager& m_projectManager;
    inputs::InputManager& m_inputManager;
    switcher::Switcher& m_switcher;
    QUuid m_inputId; // null: no input with video on Preview
    QPointer<inputs::InputSource> m_source;
    QSize m_sourceSize;
    application::PicturePlacement m_placement;
    // A drag changes the picture on Preview at every step, but the project (and Program) at
    // most kStoreMs apart.
    QTimer m_storeTimer;
    bool m_unsaved = false;
    bool m_adjusting = false;
};

} // namespace fusion::ui
