#include "viewmodels/ndi_output_model.h"

#include "core/app_settings.h"
#include "core/logging.h"
#include "gstreamer/gst_ndi.h"
#include "streaming/ndi_output.h"

#include <QDesktopServices>
#include <QUrl>

namespace fusion::ui {

NdiOutputModel::NdiOutputModel(streaming::NdiOutput& output, core::AppSettings& settings, QObject* parent)
    : QObject(parent), m_output(output), m_settings(settings)
{
    connect(&m_output, &streaming::NdiOutput::stateChanged, this, &NdiOutputModel::stateChanged);
    connect(&m_output, &streaming::NdiOutput::errorOccurred, this, &NdiOutputModel::errorOccurred);
}

QString NdiOutputModel::state() const
{
    return streaming::ndiOutputStateName(m_output.state());
}

bool NdiOutputModel::active() const
{
    return m_output.isActive();
}

QString NdiOutputModel::error() const
{
    return m_output.error();
}

QString NdiOutputModel::name() const
{
    return m_settings.data().ndiOutputName;
}

int NdiOutputModel::maxNameLength() const
{
    return streaming::kMaxNdiNameLength;
}

void NdiOutputModel::toggle()
{
    if (m_output.isActive()) {
        m_output.stop();
    } else {
        m_output.start(name());
    }
}

bool NdiOutputModel::runtimeMissing() const
{
    return media::ndiRuntimeMissing();
}

void NdiOutputModel::getRuntime()
{
    const QUrl url(media::ndiRuntimeDownloadUrl());
    qCInfo(lcUi).noquote() << "Opening the NDI runtime download" << url.toString();
    if (!QDesktopServices::openUrl(url)) {
        emit errorOccurred(tr("Could not open %1 in the browser.").arg(url.toString()));
    }
}

bool NdiOutputModel::setName(const QString& name)
{
    const std::optional<QString> normalized = streaming::normalizedNdiName(name);
    if (!normalized) {
        return false;
    }
    if (*normalized == this->name()) {
        return true;
    }
    m_settings.setNdiOutputName(*normalized);
    if (auto saved = m_settings.save(); !saved) {
        qCWarning(lcUi).noquote() << saved.error().toString();
    }
    emit nameChanged();
    if (m_output.isActive()) {
        m_output.start(*normalized); // restarts under the new name
    }
    return true;
}

} // namespace fusion::ui
