#pragma once

#include <QObject>
#include <QString>
#include <QUuid>
#include <QtQml/qqmlregistration.h>

namespace fusion::application {
class ProjectManager;
}
namespace fusion::inputs {
class InputManager;
}
namespace fusion::switcher {
class Switcher;
}

namespace fusion::ui {

// Keys for the web page on Preview or on Program (a browser input), shown under that
// monitor: next and previous slide of a presentation on the web, and the like. Inactive
// when the monitor holds another input.
class PageKeysModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("PageKeysModel is provided by the application.")

    Q_PROPERTY(bool available READ available NOTIFY changed)

public:
    enum class Monitor { Preview, Program };

    PageKeysModel(application::ProjectManager& projectManager, inputs::InputManager& inputManager,
                  switcher::Switcher& switcher, Monitor monitor, QObject* parent = nullptr);

    [[nodiscard]] bool available() const { return !m_inputId.isNull(); }

    // A key name of inputs::pageKey (right, pagedown, …). False when nothing took it.
    Q_INVOKABLE bool press(const QString& name);

signals:
    void changed();

private:
    void update();

    application::ProjectManager& m_projectManager;
    inputs::InputManager& m_inputManager;
    switcher::Switcher& m_switcher;
    Monitor m_monitor;
    QUuid m_inputId; // browser input on the monitor, or null
};

} // namespace fusion::ui
