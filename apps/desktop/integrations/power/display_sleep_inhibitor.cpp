#include "display_sleep_inhibitor.h"

#include "core/logging.h"

#if defined(Q_OS_MACOS)
#include <IOKit/pwr_mgt/IOPMLib.h>
#elif defined(Q_OS_WIN)
#include <windows.h>
#elif defined(FUSION_HAS_DBUS)
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#endif

namespace fusion::power {

namespace {
constexpr auto kModule = "power";
}

#if defined(Q_OS_MACOS)

struct DisplaySleepInhibitor::Platform {
    IOPMAssertionID assertion = kIOPMNullAssertionID;
};

#elif defined(Q_OS_WIN)

struct DisplaySleepInhibitor::Platform {};

#elif defined(FUSION_HAS_DBUS)

struct DisplaySleepInhibitor::Platform {
    // Which service took the inhibition, and its cookie for releasing it.
    QString service;
    QString path;
    QString interface;
    QString releaseMethod;
    quint32 cookie = 0;
};

#else

struct DisplaySleepInhibitor::Platform {};

#endif

DisplaySleepInhibitor::DisplaySleepInhibitor(QString reason)
    : m_reason(std::move(reason)), m_platform(std::make_unique<Platform>())
{
}

DisplaySleepInhibitor::~DisplaySleepInhibitor()
{
    static_cast<void>(setActive(false));
}

core::Result<void> DisplaySleepInhibitor::setActive(bool active)
{
    if (active == m_active) {
        return {};
    }

#if defined(Q_OS_MACOS)
    if (active) {
        const CFStringRef reason = m_reason.toCFString();
        const IOReturn result = IOPMAssertionCreateWithName(
            kIOPMAssertionTypePreventUserIdleDisplaySleep, kIOPMAssertionLevelOn, reason,
            &m_platform->assertion);
        CFRelease(reason);
        if (result != kIOReturnSuccess) {
            m_platform->assertion = kIOPMNullAssertionID;
            return core::makeError(core::ErrorCode::Unknown, kModule,
                                   QStringLiteral("macOS refused to keep the display awake "
                                                  "(IOKit error 0x%1).")
                                       .arg(static_cast<quint32>(result), 0, 16));
        }
    } else if (m_platform->assertion != kIOPMNullAssertionID) {
        IOPMAssertionRelease(m_platform->assertion);
        m_platform->assertion = kIOPMNullAssertionID;
    }
#elif defined(Q_OS_WIN)
    const EXECUTION_STATE state =
        active ? (ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED) : ES_CONTINUOUS;
    if (SetThreadExecutionState(state) == 0) {
        return core::makeError(core::ErrorCode::Unknown, kModule,
                               QStringLiteral("Windows refused to keep the display awake."));
    }
#elif defined(FUSION_HAS_DBUS)
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (active) {
        struct Service {
            const char* service;
            const char* path;
            const char* interface;
            const char* releaseMethod;
            bool gnome;
        };
        const Service services[] = {
            {"org.freedesktop.ScreenSaver", "/org/freedesktop/ScreenSaver",
             "org.freedesktop.ScreenSaver", "UnInhibit", false},
            {"org.gnome.SessionManager", "/org/gnome/SessionManager",
             "org.gnome.SessionManager", "Uninhibit", true},
        };
        QString failures;
        for (const Service& candidate : services) {
            QDBusInterface iface(QString::fromLatin1(candidate.service),
                                 QString::fromLatin1(candidate.path),
                                 QString::fromLatin1(candidate.interface), bus);
            if (!iface.isValid()) {
                continue;
            }
            // GNOME: Inhibit(app_id, toplevel_xid, reason, flags); 8 = idle.
            const QDBusReply<quint32> reply =
                candidate.gnome
                    ? iface.call(QStringLiteral("Inhibit"), QStringLiteral("Fusion Live Studio"),
                                 quint32{0}, m_reason, quint32{8})
                    : iface.call(QStringLiteral("Inhibit"), QStringLiteral("Fusion Live Studio"),
                                 m_reason);
            if (reply.isValid()) {
                m_platform->service = QString::fromLatin1(candidate.service);
                m_platform->path = QString::fromLatin1(candidate.path);
                m_platform->interface = QString::fromLatin1(candidate.interface);
                m_platform->releaseMethod = QString::fromLatin1(candidate.releaseMethod);
                m_platform->cookie = reply.value();
                break;
            }
            failures += QStringLiteral(" %1: %2.").arg(QString::fromLatin1(candidate.service),
                                                         reply.error().message());
        }
        if (m_platform->service.isEmpty()) {
            return core::makeError(
                core::ErrorCode::NotFound, kModule,
                QStringLiteral("No screensaver service could keep the display awake.%1")
                    .arg(failures),
                QStringLiteral("Turn off the screensaver and display sleep in the system "
                               "settings."),
                core::ErrorSeverity::Warning);
        }
    } else if (!m_platform->service.isEmpty()) {
        QDBusInterface iface(m_platform->service, m_platform->path, m_platform->interface, bus);
        iface.call(m_platform->releaseMethod, m_platform->cookie);
        m_platform->service.clear();
    }
#else
    if (active) {
        return core::makeError(core::ErrorCode::Unknown, kModule,
                               QStringLiteral("Keeping the display awake is not supported on "
                                              "this system."),
                               {}, core::ErrorSeverity::Warning);
    }
#endif

    m_active = active;
    qCInfo(lcCore) << (active ? "Keeping the display awake" : "Display may sleep again");
    return {};
}

} // namespace fusion::power
