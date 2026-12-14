#pragma once

class QWindow;

namespace fusion::capture {

// Keeps a window above the windows of every application, the menu bar and the Dock, on all
// spaces of its display: the Program output, while a meeting application opens its own
// full-size window on the same display. macOS (window level) and Windows (topmost window);
// elsewhere Qt::WindowStaysOnTopHint has to do.
void keepAboveApplications(QWindow& window, bool above);

} // namespace fusion::capture
