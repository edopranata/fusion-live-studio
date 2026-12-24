#pragma once

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

namespace fusion::core {
class AppSettings;
}
namespace fusion::streaming {
class NdiOutput;
}

namespace fusion::ui {

// NDI output for QML: the program as an NDI source on the network. The name is a machine
// setting (AppSettings::ndiOutputName); the output is off at every start.
class NdiOutputModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("NdiOutputModel is provided by the application.")
    // "off", "starting", "on" or "error".
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(bool active READ active NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(QString name READ name NOTIFY nameChanged)
    // Longest accepted name.
    Q_PROPERTY(int maxNameLength READ maxNameLength CONSTANT)
    // NDI cannot be used because the NDI runtime is not installed (checked once per run):
    // offer getRuntime().
    Q_PROPERTY(bool runtimeMissing READ runtimeMissing CONSTANT)

public:
    NdiOutputModel(streaming::NdiOutput& output, core::AppSettings& settings, QObject* parent = nullptr);

    [[nodiscard]] QString state() const;
    [[nodiscard]] bool active() const;
    [[nodiscard]] QString error() const;
    [[nodiscard]] QString name() const;
    [[nodiscard]] int maxNameLength() const;
    [[nodiscard]] bool runtimeMissing() const;

    // Starts or stops the output.
    Q_INVOKABLE void toggle();
    // Saves the name; a running output restarts under it. Returns false if the name is
    // empty or too long.
    Q_INVOKABLE bool setName(const QString& name);
    // Opens NDI's download of its free runtime in the browser.
    Q_INVOKABLE void getRuntime();

signals:
    void stateChanged();
    void nameChanged();
    void errorOccurred(const QString& message);

private:
    streaming::NdiOutput& m_output;
    core::AppSettings& m_settings;
};

} // namespace fusion::ui
