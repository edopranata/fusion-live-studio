#include "document_control_model.h"

#include "clip_controls.h"

#include "application/project_manager.h"
#include "core/logging.h"
#include "inputs/input_manager.h"
#include "inputs/input_source.h"
#include "switcher/switcher.h"

namespace fusion::ui {

namespace keys = application::input_settings;

DocumentControlModel::DocumentControlModel(application::ProjectManager& projectManager,
                                           inputs::InputManager& inputManager, switcher::Switcher& switcher,
                                           Monitor monitor, QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_inputManager(inputManager), m_switcher(switcher),
      m_monitor(monitor)
{
    connect(&m_switcher,
            monitor == Monitor::Preview ? &switcher::Switcher::previewChanged : &switcher::Switcher::programChanged,
            this, &DocumentControlModel::update);
    connect(&m_projectManager, &application::ProjectManager::inputsChanged, this, &DocumentControlModel::update);
    const auto updateIfShown = [this](const QUuid& id) {
        if (id == m_inputId) {
            update();
        }
    };
    connect(&m_inputManager, &inputs::InputManager::sourceReplaced, this, updateIfShown);
    connect(&m_inputManager, &inputs::InputManager::sourcePlaybackChanged, this, updateIfShown);
    update();
}

void DocumentControlModel::update()
{
    const application::InputDefinition* input = m_projectManager.findInput(
        m_monitor == Monitor::Preview ? m_switcher.preview() : m_switcher.program());
    if (input && input->type != application::InputType::Document) {
        input = nullptr;
    }
    const inputs::InputSource* source = input ? m_inputManager.source(input->id) : nullptr;
    const QUuid id = input ? input->id : QUuid();
    const QString path = input ? input->settings.value(QLatin1String(keys::kFilePath)).toString() : QString();
    const int page = input ? clip::shownPage(*input, source) : 0;
    const int pageCount = source ? source->playback().pageCount : 0;
    if (id == m_inputId && path == m_path && page == m_page && pageCount == m_pageCount) {
        return;
    }
    m_inputId = id;
    m_path = path;
    m_page = page;
    m_pageCount = pageCount;
    emit changed();
}

void DocumentControlModel::showPage(int page)
{
    const QString error = clip::showPage(m_projectManager, m_inputManager, m_inputId, page);
    if (!error.isEmpty()) {
        qCWarning(lcUi).noquote() << "Page not shown:" << error;
    }
}

QString DocumentControlModel::thumbnail(int page) const
{
    return m_path.isEmpty() ? QString()
                            : QStringLiteral("image://document/") + application::documentPageKey(m_path, page);
}

} // namespace fusion::ui
