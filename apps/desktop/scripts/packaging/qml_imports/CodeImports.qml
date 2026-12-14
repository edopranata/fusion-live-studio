// QML modules that the application loads from QML written in C++ (not in app/qml),
// so that macdeployqt and windeployqt find and copy them. Never loaded at run time.
// integrations/browser/web_page_renderer.cpp: page view of browser and text inputs.
import QtQuick
import QtWebEngine

Item {}
