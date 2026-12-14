#pragma once

#include <QString>
#include <optional>

namespace fusion::inputs {

class InputSource;

// Keys for operating a web page from buttons and clickers: next and previous slide in
// presentations on the web (Google Slides, Canva, PowerPoint for the web) and the like.
// Names: left, right, up, down, pageup, pagedown, home, end, space, escape, enter, b.
struct PageKey {
    int key = 0; // Qt::Key
    QString text; // as typed; empty for keys that type nothing
};

[[nodiscard]] std::optional<PageKey> pageKey(const QString& name);

// Presses and releases the named key on a browser input's page (after a focus event, so
// the page takes keys without being clicked first). False for an unknown name.
bool pressPageKey(InputSource& source, const QString& name);

} // namespace fusion::inputs
