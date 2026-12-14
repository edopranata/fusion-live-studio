#include "viewmodels/page_control_item.h"

#include "inputs/input_source.h"

#include <QHoverEvent>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMouseEvent>
#include <QVideoFrame>
#include <QWheelEvent>

namespace fusion::ui {

PageControlItem::PageControlItem(QQuickItem* parent) : QQuickItem(parent)
{
    setAcceptedMouseButtons(Qt::AllButtons);
    setAcceptHoverEvents(true);
    setActiveFocusOnTab(true);
}

bool PageControlItem::event(QEvent* event)
{
    if (event->type() == QEvent::ShortcutOverride) {
        // Typing and editing arrive as key presses instead of triggering a shortcut;
        // application shortcuts (Cmd/Ctrl+S, +Q, …) keep working.
        auto* key = static_cast<QKeyEvent*>(event);
        const bool editing = key->matches(QKeySequence::Copy) || key->matches(QKeySequence::Paste) ||
                             key->matches(QKeySequence::Cut) || key->matches(QKeySequence::SelectAll) ||
                             key->matches(QKeySequence::Undo) || key->matches(QKeySequence::Redo);
        if (editing || !(key->modifiers() & Qt::ControlModifier)) {
            event->accept();
            return true;
        }
    }
    return QQuickItem::event(event);
}

QPointF PageControlItem::toPage(const QPointF& position) const
{
    const inputs::InputSource* source = m_model ? m_model->source(m_inputId) : nullptr;
    if (!source || width() <= 0 || height() <= 0) {
        return position;
    }
    const QSize page = source->lastFrame().size();
    return {position.x() * page.width() / width(), position.y() * page.height() / height()};
}

void PageControlItem::forward(QEvent& event)
{
    if (inputs::InputSource* source = m_model ? m_model->source(m_inputId) : nullptr) {
        source->interact(event);
    }
    event.accept();
}

void PageControlItem::forwardMouse(QMouseEvent* event)
{
    if (event->type() == QEvent::MouseButtonPress) {
        forceActiveFocus(Qt::MouseFocusReason);
    }
    const QPointF position = toPage(event->position());
    QMouseEvent scaled(event->type(), position, event->globalPosition(), event->button(), event->buttons(),
                       event->modifiers());
    forward(scaled);
    event->accept();
}

void PageControlItem::hoverMoveEvent(QHoverEvent* event)
{
    QMouseEvent move(QEvent::MouseMove, toPage(event->position()), event->globalPosition(), Qt::NoButton,
                     Qt::NoButton, event->modifiers());
    forward(move);
}

void PageControlItem::hoverLeaveEvent(QHoverEvent* event)
{
    // Hover effects of the page end when the mouse leaves the picture.
    QEvent leave(QEvent::Leave);
    forward(leave);
    event->accept();
}

void PageControlItem::wheelEvent(QWheelEvent* event)
{
    QWheelEvent scaled(toPage(event->position()), event->globalPosition(), event->pixelDelta(),
                       event->angleDelta(), event->buttons(), event->modifiers(), event->phase(),
                       event->inverted());
    forward(scaled);
    event->accept();
}

void PageControlItem::focusInEvent(QFocusEvent* event)
{
    forward(*event);
}

void PageControlItem::focusOutEvent(QFocusEvent* event)
{
    forward(*event);
}

} // namespace fusion::ui
