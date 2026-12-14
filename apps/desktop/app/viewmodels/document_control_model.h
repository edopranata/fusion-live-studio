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

// Pages of the document (PDF) on Preview or on Program, shown under that monitor. Choosing a
// page shows it at once, on Program too. Inactive when the monitor holds another input.
class DocumentControlModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("DocumentControlModel is provided by the application.")

    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(int page READ page NOTIFY changed) // from 1
    Q_PROPERTY(int pageCount READ pageCount NOTIFY changed) // 0 while unknown

public:
    enum class Monitor { Preview, Program };

    DocumentControlModel(application::ProjectManager& projectManager, inputs::InputManager& inputManager,
                         switcher::Switcher& switcher, Monitor monitor, QObject* parent = nullptr);

    [[nodiscard]] bool available() const { return !m_inputId.isNull(); }
    [[nodiscard]] int page() const { return m_page; }
    [[nodiscard]] int pageCount() const { return m_pageCount; }

    Q_INVOKABLE void showPage(int page);
    // Address of a small picture of a page, for Image.source.
    [[nodiscard]] Q_INVOKABLE QString thumbnail(int page) const;

signals:
    void changed();

private:
    void update();

    application::ProjectManager& m_projectManager;
    inputs::InputManager& m_inputManager;
    switcher::Switcher& m_switcher;
    Monitor m_monitor;
    QUuid m_inputId; // document on the monitor, or null
    QString m_path;
    int m_page = 0;
    int m_pageCount = 0;
};

} // namespace fusion::ui
