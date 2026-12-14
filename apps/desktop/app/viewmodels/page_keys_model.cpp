#include "page_keys_model.h"

#include "application/project_manager.h"
#include "core/logging.h"
#include "inputs/input_manager.h"
#include "inputs/input_source.h"
#include "inputs/page_keys.h"
#include "switcher/switcher.h"

namespace fusion::ui {

PageKeysModel::PageKeysModel(application::ProjectManager& projectManager, inputs::InputManager& inputManager,
                             switcher::Switcher& switcher, Monitor monitor, QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_inputManager(inputManager), m_switcher(switcher),
      m_monitor(monitor)
{
    connect(&m_switcher,
            monitor == Monitor::Preview ? &switcher::Switcher::previewChanged : &switcher::Switcher::programChanged,
            this, &PageKeysModel::update);
    connect(&m_projectManager, &application::ProjectManager::inputsChanged, this, &PageKeysModel::update);
    update();
}

void PageKeysModel::update()
{
    const application::InputDefinition* input = m_projectManager.findInput(
        m_monitor == Monitor::Preview ? m_switcher.preview() : m_switcher.program());
    const QUuid id = input && input->type == application::InputType::Browser ? input->id : QUuid();
    if (id != m_inputId) {
        m_inputId = id;
        emit changed();
    }
}

bool PageKeysModel::press(const QString& name)
{
    inputs::InputSource* source = m_inputId.isNull() ? nullptr : m_inputManager.source(m_inputId);
    if (!source) {
        return false;
    }
    if (!inputs::pressPageKey(*source, name)) {
        qCWarning(lcUi).noquote() << "Unknown page key:" << name;
        return false;
    }
    return true;
}

} // namespace fusion::ui
