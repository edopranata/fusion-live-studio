# Document input (Milestone 7l): pages of a PDF rendered by Qt PDF (PDFium). Optional:
# without Qt PDF document inputs report that the build cannot show them.
add_library(fusion_document STATIC
    document_renderer.h
    document_renderer.cpp
    document_thumbnails.h
    document_thumbnails.cpp
    open_fonts.h
    open_fonts.cpp
    pdf_file.h
    pdf_file.cpp
    powerpoint.cpp
    presentation_converter.h
    presentation_converter.cpp)

target_include_directories(fusion_document PUBLIC ${PROJECT_SOURCE_DIR}/integrations)
target_link_libraries(fusion_document
    PUBLIC fusion_gstreamer fusion_application fusion_core Qt6::Core Qt6::Gui Qt6::Quick
    PRIVATE Qt6::Pdf Qt6::Network)
fusion_set_warnings(fusion_document)

# Fusion's own converter for presentations needs Qt WebEngine; without it only PowerPoint can.
if(FUSION_HAS_WEBENGINE)
    target_sources(fusion_document PRIVATE web_slide_program.h web_slide_program.cpp)
    set(FUSION_PPTX_RENDERER ${PROJECT_SOURCE_DIR}/third_party/pptx-renderer/pptx-renderer.js)
    set_source_files_properties(${FUSION_PPTX_RENDERER} PROPERTIES QT_RESOURCE_ALIAS pptx-renderer.js)
    qt_add_resources(fusion_document fusion_document_slides
        PREFIX /fusion/document
        FILES slides_page.html ${FUSION_PPTX_RENDERER})
    target_link_libraries(fusion_document PRIVATE Qt6::WebEngineCore)
endif()
