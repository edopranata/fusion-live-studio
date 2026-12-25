#pragma once

#include "midi/midi_mapping.h"

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

namespace fusion::core {
class AppSettings;
}
namespace fusion::midi {
class MidiController;
}

namespace fusion::ui {

// The MIDI page of the Settings window: the controller's port and the mapping of each action
// (learn by pressing the button or moving the fader). Machine settings, saved at once.
class MidiModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("MidiModel is provided by the application.")
    // False where MIDI is not supported (yet).
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(QStringList ports READ ports NOTIFY portsChanged)
    // The chosen port (also while it is not plugged in); empty: none.
    Q_PROPERTY(QString port READ port NOTIFY portChanged)
    Q_PROPERTY(bool portOpen READ portOpen NOTIFY portChanged)
    // The last message received ("Note 36, channel 1").
    Q_PROPERTY(QString lastMessage READ lastMessage NOTIFY lastMessageChanged)
    // One row per action: group, label, trigger ("" when none), learning, continuous.
    Q_PROPERTY(QVariantList rows READ rows NOTIFY rowsChanged)
    Q_PROPERTY(int learningRow READ learningRow NOTIFY rowsChanged)
    Q_PROPERTY(int mappedCount READ mappedCount NOTIFY rowsChanged)

public:
    MidiModel(midi::MidiController& controller, core::AppSettings& settings, QObject* parent = nullptr);

    [[nodiscard]] bool available() const;
    [[nodiscard]] QStringList ports() const;
    [[nodiscard]] QString port() const;
    [[nodiscard]] bool portOpen() const;
    [[nodiscard]] QString lastMessage() const;
    [[nodiscard]] QVariantList rows() const;
    [[nodiscard]] int learningRow() const;
    [[nodiscard]] int mappedCount() const;

    Q_INVOKABLE void refreshPorts();
    // Empty: no controller.
    Q_INVOKABLE void choosePort(const QString& name);
    Q_INVOKABLE void learn(int row);
    Q_INVOKABLE void cancelLearn();
    Q_INVOKABLE void clear(int row);
    Q_INVOKABLE void clearAll();

signals:
    void portsChanged();
    void portChanged();
    void lastMessageChanged();
    void rowsChanged();
    void errorOccurred(const QString& message);

private:
    struct Row {
        midi::MidiAction action;
        int slot;
    };

    void saveMappings();
    void save();

    midi::MidiController& m_controller;
    core::AppSettings& m_settings;
    QList<Row> m_rows;
};

} // namespace fusion::ui
