#pragma once

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

namespace fusion::core {
class AppSettings;
}
namespace fusion::media {
class DeviceMonitor;
}

namespace fusion::ui {

// The channels of this computer's ASIO drivers (Windows): read from the drivers when the
// user asks (Add Input), kept in the application settings, and offered from then on as one
// input or output per pair of channels ("Maono ASIO · OTG Input 1/2"). Reading loads each
// driver, which takes the sound card from other programs for a moment; a driver Fusion
// uses is not read.
class AsioChannelsModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("AsioChannelsModel is provided by the application.")
    // There are ASIO drivers to read (Windows).
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool reading READ reading NOTIFY readingChanged)
    // What the last reading found, or why it failed.
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)

public:
    AsioChannelsModel(core::AppSettings& settings, media::DeviceMonitor* inputs, media::DeviceMonitor* outputs,
                      QObject* parent = nullptr);

    [[nodiscard]] bool available() const { return m_available; }
    [[nodiscard]] bool reading() const { return m_reading; }
    [[nodiscard]] QString message() const { return m_message; }

    // Reads the channels of every ASIO driver listed, on a worker thread.
    Q_INVOKABLE void readChannels();

signals:
    void readingChanged();
    void messageChanged();

private:
    struct Read;
    void finish(const QList<Read>& reads);

    core::AppSettings& m_settings;
    media::DeviceMonitor* m_inputs;
    media::DeviceMonitor* m_outputs;
    bool m_available = false;
    bool m_reading = false;
    QString m_message;
};

} // namespace fusion::ui
