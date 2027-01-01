cmake_minimum_required(VERSION 3.25)

project(FusionLiveStudio
    VERSION 0.5.0
    DESCRIPTION "Live production and broadcasting software"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(FUSION_BUILD_TESTS "Build the Fusion Live Studio test suites" ON)
option(FUSION_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Sql Multimedia Network Svg)
# Browser inputs (Milestone 7g). Optional so platforms without Qt WebEngine still build.
set(QT_NO_PRIVATE_MODULE_WARNING ON)
find_package(Qt6 OPTIONAL_COMPONENTS WebEngineQuick WebEngineCore GuiPrivate)
if(TARGET Qt6::WebEngineQuick AND TARGET Qt6::WebEngineCore AND TARGET Qt6::GuiPrivate)
    set(FUSION_HAS_WEBENGINE ON)
    message(STATUS "Qt WebEngine ${Qt6WebEngineQuick_VERSION}: browser inputs enabled")
else()
    set(FUSION_HAS_WEBENGINE OFF)
    message(STATUS "Qt WebEngine not found: browser inputs disabled")
endif()
# Document inputs (Milestone 7l). Optional like Qt WebEngine.
find_package(Qt6 OPTIONAL_COMPONENTS Pdf)
if(TARGET Qt6::Pdf)
    set(FUSION_HAS_PDF ON)
    message(STATUS "Qt PDF ${Qt6Pdf_VERSION}: document inputs enabled")
else()
    set(FUSION_HAS_PDF OFF)
    message(STATUS "Qt PDF not found: document inputs disabled")
endif()
find_package(PkgConfig REQUIRED)
pkg_check_modules(GSTREAMER REQUIRED IMPORTED_TARGET
    gstreamer-1.0>=1.20
    gstreamer-app-1.0>=1.20
    gstreamer-video-1.0>=1.20
    gstreamer-audio-1.0>=1.20
    gstreamer-pbutils-1.0>=1.20
    gio-2.0)
# Remote guests (WebRTC): GStreamer's WebRTC and SDP libraries (gst-plugins-bad, -base).
# Without them the remote guest input reports that this build cannot receive guests.
pkg_check_modules(GST_WEBRTC IMPORTED_TARGET gstreamer-webrtc-1.0>=1.20 gstreamer-sdp-1.0>=1.20)
find_package(OpenSSL 3)
set(FUSION_HAS_OPENSSL ${OPENSSL_FOUND})
if(GST_WEBRTC_FOUND)
    set(FUSION_HAS_WEBRTC ON)
    message(STATUS "GStreamer WebRTC ${GST_WEBRTC_gstreamer-webrtc-1.0_VERSION}: remote guests enabled")
else()
    set(FUSION_HAS_WEBRTC OFF)
    message(STATUS "GStreamer WebRTC not found: remote guests disabled")
endif()
qt_standard_project_setup(REQUIRES 6.5)
if(WIN32)
    # windows.h would otherwise define min and max as macros (std::min, numeric_limits::max).
    add_compile_definitions(NOMINMAX)
endif()

include(GNUInstallDirs)
include(cmake/compiler_warnings.cmake)

add_subdirectory(third_party/qrcodegen)
add_subdirectory(src)
add_subdirectory(integrations)
add_subdirectory(app)

if(FUSION_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
