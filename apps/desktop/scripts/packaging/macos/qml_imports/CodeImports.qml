// QML modules that the application loads from QML written in C++ (not in app/qml),
// so that macdeployqt finds and copies them. Never loaded at run time.
// integrations/browser/web_page_renderer.cpp: page view of browser and text inputs.
import QtQuick
import QtWebEngine

Item {}
