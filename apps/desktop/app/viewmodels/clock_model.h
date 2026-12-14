#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace fusion::core {
class AppSettings;
}

namespace fusion::ui {

// The clock in the header and the countdown to the start of the show (user request,
// 2026-12-14). The countdown's target is kept in the application settings, so it survives
// a restart; one more than 12 hours old is dropped at start.
class ClockModel : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("ClockModel is provided by the application.")
    // Time of day, "hh:mm:ss".
    Q_PROPERTY(QString time READ time NOTIFY tick)
    Q_PROPERTY(bool countdownActive READ countdownActive NOTIFY countdownChanged)
    // Time of the target, "hh:mm".
    Q_PROPERTY(QString countdownTargetText READ countdownTargetText NOTIFY countdownChanged)
    // "−4:59" before the target, "+0:12" after it; empty without a countdown.
    Q_PROPERTY(QString countdownText READ countdownText NOTIFY tick)
    // "running", "soon" (the last minute) or "over"; empty without a countdown.
    Q_PROPERTY(QString countdownPhase READ countdownPhase NOTIFY tick)

public:
    explicit ClockModel(core::AppSettings& settings, QObject* parent = nullptr);

    [[nodiscard]] QString time() const;
    [[nodiscard]] bool countdownActive() const;
    [[nodiscard]] QString countdownTargetText() const;
    [[nodiscard]] QString countdownText() const;
    [[nodiscard]] QString countdownPhase() const;

    // Counts down to the next timeOfDay ("19:30", "1930", "19"); false if it is not a time.
    Q_INVOKABLE bool startCountdownAt(const QString& timeOfDay);
    // Counts down the given minutes from now (1–1440).
    Q_INVOKABLE void startCountdownMinutes(int minutes);
    Q_INVOKABLE void clearCountdown();

signals:
    void tick();
    void countdownChanged();
    void errorOccurred(const QString& message);

private:
    void setTarget(const QDateTime& target);
    // Next tick just after the next whole second, so the clock changes on time.
    void scheduleTick();

    core::AppSettings& m_settings;
    QTimer m_timer;
};

} // namespace fusion::ui
