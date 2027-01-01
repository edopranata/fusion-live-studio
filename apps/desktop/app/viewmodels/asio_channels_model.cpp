#include "viewmodels/asio_channels_model.h"

#include "core/app_settings.h"
#include "core/logging.h"
#include "gstreamer/asio_devices.h"
#include "gstreamer/device_monitor.h"

#include <QCoreApplication>
#include <QList>
#include <QPointer>
#include <QStringList>
#include <QThreadPool>

#include <optional>

namespace fusion::ui {

struct AsioChannelsModel::Read {
    media::AsioDriverEntry driver;
    std::optional<media::AsioChannelNames> names;
    QString error;
};

AsioChannelsModel::AsioChannelsModel(core::AppSettings& settings, media::DeviceMonitor* inputs,
                                     media::DeviceMonitor* outputs, QObject* parent)
    : QObject(parent), m_settings(settings), m_inputs(inputs), m_outputs(outputs),
      m_available(!media::listedAsioDrivers().empty())
{
}

void AsioChannelsModel::readChannels()
{
    if (m_reading) {
        return;
    }
    const std::vector<media::AsioDriverEntry> drivers = media::listedAsioDrivers();
    if (drivers.empty()) {
        m_message = tr("No ASIO driver on this computer.");
        emit messageChanged();
        return;
    }
    m_reading = true;
    emit readingChanged();
    m_message = tr("Reading the channels of the ASIO drivers…");
    emit messageChanged();
    QPointer<AsioChannelsModel> self(this);
    QThreadPool::globalInstance()->start([self, drivers]() {
        QList<Read> reads;
        for (const media::AsioDriverEntry& driver : drivers) {
            Read read{driver, std::nullopt, {}};
            auto names = media::readAsioChannels(driver.clsid);
            if (names) {
                read.names = names.value();
            } else {
                read.error = names.error().userMessage();
            }
            reads.append(read);
        }
        QMetaObject::invokeMethod(
            QCoreApplication::instance(), [self, reads]() {
                if (self) {
                    self->finish(reads);
                }
            },
            Qt::QueuedConnection);
    });
}

void AsioChannelsModel::finish(const QList<Read>& reads)
{
    QStringList lines;
    bool changed = false;
    for (const Read& read : reads) {
        if (read.names) {
            m_settings.setAsioChannels(read.driver.clsid, read.driver.name, read.names->inputs, read.names->outputs);
            changed = true;
            lines.append(tr("%1: %2 inputs, %3 outputs.")
                             .arg(read.driver.name)
                             .arg(read.names->inputs.size())
                             .arg(read.names->outputs.size()));
            qCInfo(lcUi).noquote() << "Read the channels of ASIO driver" << read.driver.name << ":"
                                   << read.names->inputs.join(QStringLiteral(", ")) << "/"
                                   << read.names->outputs.join(QStringLiteral(", "));
        } else {
            lines.append(tr("%1: %2").arg(read.driver.name, read.error));
            qCWarning(lcUi).noquote() << "Channels of ASIO driver" << read.driver.name << "not read:" << read.error;
        }
    }
    if (changed) {
        if (auto saved = m_settings.save(); !saved) {
            qCWarning(lcUi).noquote() << saved.error().toString();
        }
        media::setKnownAsioChannels(m_settings.data().asioChannels);
        for (media::DeviceMonitor* monitor : {m_inputs, m_outputs}) {
            if (monitor) {
                monitor->rescan();
            }
        }
    }
    m_message = lines.join(QLatin1Char('\n'));
    m_reading = false;
    emit messageChanged();
    emit readingChanged();
}

} // namespace fusion::ui
