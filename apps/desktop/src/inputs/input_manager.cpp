#include "inputs/input_manager.h"

#include "application/project_manager.h"
#include "core/logging.h"
#include "inputs/input_source.h"
#include "inputs/input_source_factory.h"

#include <algorithm>

namespace fusion::inputs {

namespace {

// Inputs rendered at the project's format are rendered again when it changes.
bool usesProjectFormat(const application::InputDefinition& input)
{
    return input.type == application::InputType::TestPattern ||
           input.type == application::InputType::Browser ||
           input.type == application::InputType::Text ||
           input.type == application::InputType::Document;
}

} // namespace

InputManager::InputManager(application::ProjectManager& projectManager,
                           InputSourceFactory& factory, QObject* parent)
    : QObject(parent), m_projectManager(projectManager), m_factory(factory)
{
    // An opened project starts with new sources (clips paused on their first frame).
    connect(&m_projectManager, &application::ProjectManager::projectOpened, this,
            &InputManager::clear);
    connect(&m_projectManager, &application::ProjectManager::inputsChanged, this,
            &InputManager::reconcile);
    connect(&m_projectManager, &application::ProjectManager::projectChanged, this,
            &InputManager::reconcile);
    reconcile();
}

InputManager::~InputManager()
{
    shutdown();
}

InputSource* InputManager::source(const QUuid& inputId) const
{
    for (const Entry& entry : m_entries) {
        if (entry.definition.id == inputId) {
            return entry.source.get();
        }
    }
    return nullptr;
}

void InputManager::reconnect(const QUuid& inputId)
{
    for (Entry& entry : m_entries) {
        if (entry.definition.id == inputId && entry.definition.enabled && entry.source) {
            qCInfo(lcInputs) << "Reconnecting input" << entry.definition.name;
            entry.source->stop();
            entry.source->start();
            return;
        }
    }
}

void InputManager::shutdown()
{
    if (m_shutDown) {
        return;
    }
    m_shutDown = true;
    for (Entry& entry : m_entries) {
        if (entry.source) {
            entry.source->stopBlocking();
        }
    }
    m_entries.clear();
}

void InputManager::clear()
{
    while (!m_entries.empty()) {
        const QUuid id = m_entries.back().definition.id;
        m_entries.back().source->stop();
        m_entries.pop_back();
        emit sourceReplaced(id);
    }
}

void InputManager::setThumbnailFps(int fps)
{
    m_thumbnailFps = std::clamp(fps, 1, 30);
    for (Entry& entry : m_entries) {
        if (entry.source) {
            entry.source->setThumbnailFps(m_thumbnailFps);
        }
    }
}

void InputManager::createSource(Entry& entry)
{
    entry.source = m_factory.create(entry.definition, m_format);
    entry.source->setThumbnailFps(m_thumbnailFps);
    const QUuid id = entry.definition.id;
    connect(entry.source.get(), &InputSource::statusChanged, this,
            [this, id]() { emit sourceStatusChanged(id); });
    connect(entry.source.get(), &InputSource::playbackChanged, this,
            [this, id]() { emit sourcePlaybackChanged(id); });
}

void InputManager::reconcile()
{
    if (m_shutDown) {
        return;
    }

    const auto& project = m_projectManager.currentProject();
    const std::vector<application::InputDefinition> wanted =
        project ? project->inputs : std::vector<application::InputDefinition>{};

    // A different output format affects sources that generate frames at project format.
    const application::VideoFormat format =
        project ? project->settings.video : application::VideoFormat{};
    const bool formatChanged = !(format == m_format);
    m_format = format;

    // Remove entries whose input no longer exists.
    for (auto it = m_entries.begin(); it != m_entries.end();) {
        const bool stillWanted = std::any_of(wanted.begin(), wanted.end(), [&](const auto& input) {
            return input.id == it->definition.id;
        });
        if (stillWanted) {
            ++it;
            continue;
        }
        const QUuid id = it->definition.id;
        it->source->stop();
        it = m_entries.erase(it);
        emit sourceReplaced(id);
    }

    std::vector<Entry> next;
    std::vector<QUuid> created;
    next.reserve(wanted.size());
    for (const application::InputDefinition& input : wanted) {
        auto existing = std::find_if(m_entries.begin(), m_entries.end(),
                                     [&](const Entry& entry) { return entry.definition.id == input.id; });
        if (existing == m_entries.end()) {
            Entry entry{input, nullptr};
            createSource(entry);
            created.push_back(input.id);
            next.push_back(std::move(entry));
            continue;
        }

        Entry entry = std::move(*existing);
        bool recreate = entry.definition.type != input.type ||
                        entry.definition.settings != input.settings ||
                        (formatChanged && usesProjectFormat(input));
        // Options a running source applies itself (e.g. a clip's loop) do not restart it.
        if (recreate && entry.source && entry.definition.type == input.type &&
            !(formatChanged && usesProjectFormat(input)) &&
            entry.source->updateDefinition(input)) {
            recreate = false;
        }
        const bool enabledChanged = entry.definition.enabled != input.enabled;
        entry.definition = input;
        if (recreate) {
            entry.source->stop();
            entry.source.reset();
            createSource(entry);
            created.push_back(input.id);
        } else if (enabledChanged) {
            if (input.enabled) {
                entry.source->start();
            } else {
                entry.source->stop();
            }
        }
        next.push_back(std::move(entry));
    }
    m_entries = std::move(next);

    // Only now: whoever hears of a new source looks it up here (views attach their sinks,
    // clips on air are played), and while m_entries is rebuilt it would not be found.
    for (const QUuid& id : created) {
        const auto entry = std::find_if(m_entries.begin(), m_entries.end(),
                                        [&](const Entry& e) { return e.definition.id == id; });
        if (entry == m_entries.end()) {
            continue;
        }
        if (entry->definition.enabled) {
            entry->source->start();
        }
        emit sourceReplaced(id);
    }
}

} // namespace fusion::inputs
