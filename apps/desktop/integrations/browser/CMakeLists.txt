# Browser input (Milestone 7g): web pages rendered by Qt WebEngine (Chromium), the same
# engine on every platform. Optional: without Qt WebEngine the rest of the application
# builds and browser inputs report that the build cannot show web pages.
add_library(fusion_browser STATIC
    page_sound_server.h
    page_sound_server.cpp
    web_page_renderer.h
    web_page_renderer.cpp)

qt_add_resources(fusion_browser fusion_browser_pages
    PREFIX /fusion/browser
    FILES text_page.html page_sound.js page_sound_tap.js)

target_include_directories(fusion_browser PUBLIC ${PROJECT_SOURCE_DIR}/integrations)
target_link_libraries(fusion_browser
    PUBLIC fusion_gstreamer fusion_audio fusion_application fusion_core Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Network
    PRIVATE Qt6::WebEngineQuick Qt6::WebEngineCore Qt6::GuiPrivate) # GuiPrivate: QRhi (texture read-back)
fusion_set_warnings(fusion_browser)
