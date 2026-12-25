# Image slideshow input: pictures one after the other with transitions, drawn with Qt GUI
# (no optional parts), handed to GStreamer through the PageRenderer interface.
add_library(fusion_slideshow STATIC
    slide_pictures.h
    slide_pictures.cpp
    slide_thumbnails.h
    slide_thumbnails.cpp
    slideshow_renderer.h
    slideshow_renderer.cpp)

target_include_directories(fusion_slideshow PUBLIC ${PROJECT_SOURCE_DIR}/integrations)
target_link_libraries(fusion_slideshow
    PUBLIC fusion_gstreamer fusion_application fusion_core Qt6::Core Qt6::Gui Qt6::Quick)
fusion_set_warnings(fusion_slideshow)
