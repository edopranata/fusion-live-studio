#include "ptz/ptz_adapter.h"

namespace fusion::ptz {

QString ptzConnectionStateName(PtzConnectionState state)
{
    switch (state) {
    case PtzConnectionState::Disconnected:
        return QStringLiteral("disconnected");
    case PtzConnectionState::Connecting:
        return QStringLiteral("connecting");
    case PtzConnectionState::Connected:
        return QStringLiteral("connected");
    case PtzConnectionState::Error:
        return QStringLiteral("error");
    }
    return {};
}

void PtzAdapter::setState(PtzConnectionState state, const QString& error)
{
    if (m_state == state && m_error == error) {
        return;
    }
    m_state = state;
    m_error = error;
    emit stateChanged();
}

void PtzAdapter::setCapabilities(const PtzCapabilities& capabilities)
{
    m_capabilities = capabilities;
}

void PtzAdapter::setPresets(std::vector<PtzPreset> presets)
{
    if (m_presets == presets) {
        return;
    }
    m_presets = std::move(presets);
    emit presetsChanged();
}

void PtzAdapter::setImageSettings(std::vector<PtzImageSetting> settings)
{
    if (m_imageSettings == settings) {
        return;
    }
    m_imageSettings = std::move(settings);
    emit imageSettingsChanged();
}

} // namespace fusion::ptz
