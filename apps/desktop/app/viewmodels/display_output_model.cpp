#include "display_output_model.h"

#include "capture/window_level.h"
#include "core/app_settings.h"
#include "core/logging.h"
#include "power/display_sleep_inhibitor.h"

#include <QGuiApplication>
#include <QVariantMap>

namespace fusion::ui {

DisplayOutputModel::DisplayOutputModel(core::AppSettings& settings,
                                       power::DisplaySleepInhibitor* inhibitor, QObject* parent)
    : QObject(parent),
      m_settings(settings),
      m_inhibitor(inhibitor),
      m_content(normalizedContent(settings.data().displayContent)),
      m_layout(settings.data().multiviewLayout)
{
    connect(qGuiApp, &QGuiApplication::screenAdded, this, &DisplayOutputModel::screensChanged);
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, &DisplayOutputModel::onScreenRemoved);
    connect(qGuiApp, &QGuiApplication::primaryScreenChanged, this,
            &DisplayOutputModel::screensChanged);
    applyKeepAwake();
}

bool DisplayOutputModel::onTop() const
{
    return m_settings.data().outputOnTop;
}

void DisplayOutputModel::setOnTop(bool onTop)
{
    if (onTop == this->onTop()) {
        return;
    }
    m_settings.setOutputOnTop(onTop);
    persist();
    emit onTopChanged();
}

void DisplayOutputModel::applyLevel(QWindow* window, bool above)
{
    if (window) {
        capture::keepAboveApplications(*window, above);
    }
}

void DisplayOutputModel::placeOnScreen(QWindow* window, bool fullscreen)
{
    if (window == nullptr || m_screen == nullptr) {
        return;
    }
    const QRect area = m_screen->geometry();
    window->setScreen(m_screen);
    window->setGeometry(area);
    if (fullscreen) {
        window->showFullScreen();
    } else {
        window->showNormal();
        window->setGeometry(area);
    }
}

bool DisplayOutputModel::checkScreen(QWindow* window)
{
    if (window == nullptr || m_screen == nullptr || !window->isVisible()) {
        return true;
    }
    const QScreen* actual = window->screen();
    const QRect frame = window->geometry();
    if (actual == m_screen.data() && m_screen->geometry().contains(frame.center())) {
        qCInfo(lcUi).noquote() << "Display output window is on" << labelOf(m_screen);
        return true;
    }
    qCWarning(lcUi).noquote() << "Display output window landed on" << labelOf(actual)
                              << "instead of" << labelOf(m_screen) << "- placing it again";
    const bool fullscreen = (window->windowStates() & Qt::WindowFullScreen) != 0;
    if (fullscreen) {
        window->showNormal();
    }
    placeOnScreen(window, fullscreen);
    return false;
}

bool DisplayOutputModel::keepDisplayAwake() const
{
    return m_settings.data().keepDisplayAwake;
}

void DisplayOutputModel::setKeepDisplayAwake(bool keepAwake)
{
    if (keepAwake == keepDisplayAwake()) {
        return;
    }
    m_settings.setKeepDisplayAwake(keepAwake);
    if (auto saved = m_settings.save(); !saved) {
        qCWarning(lcUi).noquote() << saved.error().toString();
    }
    applyKeepAwake();
    emit keepDisplayAwakeChanged();
}

void DisplayOutputModel::applyKeepAwake()
{
    if (m_inhibitor == nullptr) {
        return;
    }
    if (auto result = m_inhibitor->setActive(keepDisplayAwake()); !result) {
        // Not fatal: production goes on; the user can turn the screensaver off by hand.
        qCWarning(lcUi).noquote() << result.error().toString();
        setNotice(result.error().userMessage());
    }
}

QVariantList DisplayOutputModel::screens() const
{
    QVariantList list;
    const QList<QScreen*> all = QGuiApplication::screens();
    for (int i = 0; i < all.size(); ++i) {
        const QScreen* screen = all.at(i);
        const QSize size = screen->size();
        list.append(QVariantMap{{QStringLiteral("index"), i},
                                {QStringLiteral("name"), screen->name()},
                                {QStringLiteral("label"), labelOf(screen)},
                                {QStringLiteral("width"), size.width()},
                                {QStringLiteral("height"), size.height()},
                                {QStringLiteral("primary"),
                                 screen == QGuiApplication::primaryScreen()}});
    }
    return list;
}

QString DisplayOutputModel::screenLabel() const
{
    return m_screen != nullptr ? labelOf(m_screen) : QString();
}

bool DisplayOutputModel::openFullscreen(int screenIndex, const QString& content)
{
    const QList<QScreen*> all = QGuiApplication::screens();
    if (screenIndex < 0 || screenIndex >= all.size()) {
        qCWarning(lcUi) << "Display output: no screen at index" << screenIndex;
        setNotice(tr("That display is no longer connected."));
        return false;
    }
    m_screen = all.at(screenIndex);
    m_content = normalizedContent(content);
    m_active = true;
    qCInfo(lcUi).noquote() << "Display output:" << m_content << "fullscreen on" << labelOf(m_screen);
    persist();
    emit changed();
    return true;
}

int DisplayOutputModel::externalScreenIndex(const QString& mainScreenName) const
{
    const QList<QScreen*> all = QGuiApplication::screens();
    int first = -1;
    for (int i = 0; i < all.size(); ++i) {
        const QString name = all.at(i)->name();
        if (name == mainScreenName) {
            continue;
        }
        if (!m_settings.data().displayScreen.isEmpty() && name == m_settings.data().displayScreen) {
            return i;
        }
        if (first < 0) {
            first = i;
        }
    }
    return first;
}

void DisplayOutputModel::openWindow(const QString& content)
{
    m_screen = nullptr;
    m_content = normalizedContent(content);
    m_active = true;
    qCInfo(lcUi).noquote() << "Display output:" << m_content << "in a window";
    persist();
    emit changed();
}

void DisplayOutputModel::close()
{
    if (!m_active) {
        return;
    }
    m_active = false;
    m_screen = nullptr;
    qCInfo(lcUi) << "Display output closed";
    emit changed();
}

void DisplayOutputModel::setContent(const QString& content)
{
    const QString next = normalizedContent(content);
    if (next == m_content) {
        return;
    }
    m_content = next;
    persist();
    emit changed();
}

void DisplayOutputModel::setLayout(const QString& layout)
{
    const QString next = layout == QStringLiteral("grid") ? layout : QStringLiteral("standard");
    if (next == m_layout) {
        return;
    }
    m_layout = next;
    persist();
    emit changed();
}

void DisplayOutputModel::clearNotice()
{
    setNotice({});
}

void DisplayOutputModel::onScreenRemoved(QScreen* screen)
{
    if (m_active && screen == m_screen) {
        const QString label = labelOf(screen);
        qCWarning(lcUi).noquote() << "Display output: screen" << label
                                  << "was disconnected; output closed";
        m_active = false;
        m_screen = nullptr;
        setNotice(tr("Display \"%1\" was disconnected. The fullscreen output was closed.")
                      .arg(label));
        emit changed();
    }
    emit screensChanged();
}

void DisplayOutputModel::persist()
{
    m_settings.setDisplayOutput(m_screen != nullptr ? m_screen->name() : QString(), m_content,
                                m_layout);
    if (auto saved = m_settings.save(); !saved) {
        qCWarning(lcUi).noquote() << saved.error().toString();
    }
}

void DisplayOutputModel::setNotice(const QString& notice)
{
    if (notice != m_notice) {
        m_notice = notice;
        emit noticeChanged();
    }
}

QString DisplayOutputModel::labelOf(const QScreen* screen)
{
    if (screen == nullptr) {
        return {};
    }
    QString name = screen->model().trimmed();
    if (name.isEmpty()) {
        name = screen->name();
    }
    const QSize size = screen->size();
    return QStringLiteral("%1 (%2×%3)").arg(name).arg(size.width()).arg(size.height());
}

QString DisplayOutputModel::normalizedContent(const QString& content)
{
    return content == QStringLiteral("multiview") ? content : QStringLiteral("program");
}

} // namespace fusion::ui
