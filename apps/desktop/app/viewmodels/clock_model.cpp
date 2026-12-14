#include "viewmodels/clock_model.h"

#include "core/app_settings.h"
#include "core/countdown.h"
#include "core/logging.h"

#include <QDateTime>

#include <algorithm>
#include <chrono>

namespace fusion::ui {

namespace {

// Just after the whole second, so a late timer still shows the new second.
constexpr int kTickMarginMs = 5;

} // namespace

ClockModel::ClockModel(core::AppSettings& settings, QObject* parent)
    : QObject(parent), m_settings(settings)
{
    m_timer.setSingleShot(true);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, [this]() {
        emit tick();
        scheduleTick();
    });
    const QDateTime target = m_settings.data().countdownTarget;
    if (target.isValid() &&
        target.msecsTo(QDateTime::currentDateTime()) >
            std::chrono::milliseconds(core::kCountdownStale).count()) {
        qCInfo(lcUi) << "Countdown of an old show dropped";
        setTarget({});
    }
    scheduleTick();
}

QString ClockModel::time() const
{
    return QTime::currentTime().toString(QStringLiteral("hh:mm:ss"));
}

bool ClockModel::countdownActive() const
{
    return m_settings.data().countdownTarget.isValid();
}

QString ClockModel::countdownTargetText() const
{
    const QDateTime target = m_settings.data().countdownTarget;
    return target.isValid() ? target.toLocalTime().toString(QStringLiteral("hh:mm")) : QString();
}

QString ClockModel::countdownText() const
{
    const QDateTime target = m_settings.data().countdownTarget;
    if (!target.isValid()) {
        return {};
    }
    return core::countdownText(
        std::chrono::milliseconds(QDateTime::currentDateTime().msecsTo(target)));
}

QString ClockModel::countdownPhase() const
{
    const QDateTime target = m_settings.data().countdownTarget;
    if (!target.isValid()) {
        return {};
    }
    switch (core::countdownPhase(
        std::chrono::milliseconds(QDateTime::currentDateTime().msecsTo(target)))) {
    case core::CountdownPhase::Running:
        return QStringLiteral("running");
    case core::CountdownPhase::Soon:
        return QStringLiteral("soon");
    case core::CountdownPhase::Over:
        return QStringLiteral("over");
    }
    return {};
}

bool ClockModel::startCountdownAt(const QString& timeOfDay)
{
    const auto time = core::parseTimeOfDay(timeOfDay);
    if (!time) {
        return false;
    }
    // Whole minutes: the countdown ends at hh:mm:00.
    setTarget(core::nextTimeOfDay(*time, QDateTime::currentDateTime()));
    return true;
}

void ClockModel::startCountdownMinutes(int minutes)
{
    const QDateTime now = QDateTime::currentDateTime();
    // From the current whole second, so the first value shown is the full time.
    const QDateTime start = now.addMSecs(-now.time().msec());
    setTarget(start.addSecs(60LL * std::clamp(minutes, 1, 24 * 60)));
}

void ClockModel::clearCountdown()
{
    setTarget({});
}

void ClockModel::setTarget(const QDateTime& target)
{
    m_settings.setCountdownTarget(target);
    if (target.isValid()) {
        qCInfo(lcUi).noquote() << "Countdown to" << target.toString(Qt::ISODate);
    } else {
        qCInfo(lcUi) << "Countdown cleared";
    }
    if (auto saved = m_settings.save(); !saved) {
        qCWarning(lcUi).noquote() << saved.error().toString();
        emit errorOccurred(saved.error().userMessage());
    }
    emit countdownChanged();
    emit tick();
}

void ClockModel::scheduleTick()
{
    m_timer.start(1000 - QTime::currentTime().msec() + kTickMarginMs);
}

} // namespace fusion::ui
