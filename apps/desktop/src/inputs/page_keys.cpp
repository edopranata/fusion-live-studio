#include "inputs/page_keys.h"

#include "inputs/input_source.h"

#include <QFocusEvent>
#include <QKeyEvent>

namespace fusion::inputs {

std::optional<PageKey> pageKey(const QString& name)
{
    static const struct {
        const char* name;
        Qt::Key key;
        const char* text;
    } kKeys[] = {
        {"left", Qt::Key_Left, ""},         {"right", Qt::Key_Right, ""},   {"up", Qt::Key_Up, ""},
        {"down", Qt::Key_Down, ""},         {"pageup", Qt::Key_PageUp, ""}, {"pagedown", Qt::Key_PageDown, ""},
        {"home", Qt::Key_Home, ""},         {"end", Qt::Key_End, ""},       {"space", Qt::Key_Space, " "},
        {"escape", Qt::Key_Escape, "\x1b"}, {"enter", Qt::Key_Return, "\r"}, {"b", Qt::Key_B, "b"},
    };
    for (const auto& entry : kKeys) {
        if (name == QLatin1String(entry.name)) {
            return PageKey{entry.key, QString::fromLatin1(entry.text)};
        }
    }
    return std::nullopt;
}

bool pressPageKey(InputSource& source, const QString& name)
{
    const auto key = pageKey(name);
    if (!key) {
        return false;
    }
    QFocusEvent focus(QEvent::FocusIn, Qt::OtherFocusReason);
    source.interact(focus);
    for (const auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
        QKeyEvent event(type, key->key, Qt::NoModifier, key->text);
        source.interact(event);
    }
    return true;
}

} // namespace fusion::inputs
