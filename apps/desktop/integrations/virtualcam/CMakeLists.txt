# Virtual camera (Windows 11): other applications (Teams, Zoom, browsers) see the camera
# "Fusion Live Studio" with the Program picture.
#
# fusion_vcam_shared: the shared memory between the application and the camera component
#   (plain C++ and Win32), linked into the application.
# fusion_vcam: the camera component, a Media Foundation media source in a COM DLL that
#   Windows' camera service loads. It does not use Qt, GStreamer or the C++ runtime DLLs
#   (static runtime), since it runs in that service's process. The installer registers it
#   (regsvr32); Media Foundation and the Windows SDK are part of Windows.
add_library(fusion_vcam_shared STATIC
    vcam_shared.h
    vcam_shared.cpp)
target_include_directories(fusion_vcam_shared PUBLIC ${PROJECT_SOURCE_DIR}/integrations)
target_link_libraries(fusion_vcam_shared PRIVATE advapi32)
fusion_set_warnings(fusion_vcam_shared)

add_library(fusion_vcam SHARED
    vcam_shared.h
    vcam_shared.cpp
    source/source_common.h
    source/media_stream.h
    source/media_stream.cpp
    source/media_source.h
    source/media_source.cpp
    source/activate.h
    source/activate.cpp
    source/dll_main.cpp
    source/fusion_vcam.def)
target_include_directories(fusion_vcam PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/integrations)
set_property(TARGET fusion_vcam PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_link_libraries(fusion_vcam PRIVATE mfplat mfuuid mfsensorgroup ole32 advapi32)
fusion_set_warnings(fusion_vcam)
