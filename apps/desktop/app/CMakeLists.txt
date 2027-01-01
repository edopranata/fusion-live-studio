qt_add_executable(fusion_live_studio
    main.cpp
    endurance_driver.h
    endurance_driver.cpp
    health_logger.h
    health_logger.cpp
    icon_provider.h
    icon_provider.cpp
    single_instance.h
    single_instance.cpp
    viewmodels/project_view_model.h
    viewmodels/project_view_model.cpp
    viewmodels/input_list_model.h
    viewmodels/input_list_model.cpp
    viewmodels/input_filter_model.h
    viewmodels/input_filter_model.cpp
    viewmodels/page_control_item.h
    viewmodels/page_control_item.cpp
    viewmodels/switcher_view_model.h
    viewmodels/switcher_view_model.cpp
    viewmodels/scene_list_model.h
    viewmodels/scene_list_model.cpp
    viewmodels/scene_editor_model.h
    viewmodels/scene_editor_model.cpp
    viewmodels/picture_editor_model.h
    viewmodels/picture_editor_model.cpp
    viewmodels/clip_controls.h
    viewmodels/clip_controls.cpp
    viewmodels/credits_document.h
    viewmodels/credits_document.cpp
    viewmodels/credits_editor.h
    viewmodels/credits_editor.cpp
    viewmodels/document_control_model.h
    viewmodels/document_control_model.cpp
    viewmodels/page_keys_model.h
    viewmodels/page_keys_model.cpp
    viewmodels/playback_control_model.h
    viewmodels/playback_control_model.cpp
    viewmodels/audio_mixer_model.h
    viewmodels/audio_mixer_model.cpp
    viewmodels/output_view_model.h
    viewmodels/output_view_model.cpp
    viewmodels/preflight_model.h
    viewmodels/preflight_model.cpp
    viewmodels/replay_view_model.h
    viewmodels/replay_view_model.cpp
    viewmodels/display_output_model.h
    viewmodels/display_output_model.cpp
    viewmodels/app_settings_model.h
    viewmodels/app_settings_model.cpp
    viewmodels/clock_model.h
    viewmodels/clock_model.cpp
    viewmodels/snapshot_model.h
    viewmodels/snapshot_model.cpp
    viewmodels/storage_model.h
    viewmodels/storage_model.cpp
    viewmodels/midi_model.h
    viewmodels/midi_model.cpp
    viewmodels/asio_channels_model.h
    viewmodels/asio_channels_model.cpp
    viewmodels/ndi_output_model.h
    viewmodels/ndi_output_model.cpp
    viewmodels/virtual_camera_model.h
    viewmodels/virtual_camera_model.cpp
    viewmodels/ptz_view_model.h
    viewmodels/ptz_view_model.cpp
    viewmodels/qr_code_item.h
    viewmodels/qr_code_item.cpp)

set_target_properties(fusion_live_studio PROPERTIES
    OUTPUT_NAME "FusionLiveStudio"
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
    MACOSX_BUNDLE_BUNDLE_NAME "Fusion Live Studio"
    MACOSX_BUNDLE_GUI_IDENTIFIER "studio.fusionlive.desktop"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    # Custom plist: adds camera/microphone usage descriptions required by macOS.
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/resources/Info.plist.in"
    MACOSX_BUNDLE_ICON_FILE "FusionLiveStudio.icns")

# Application icon (generated from resources/icon/fusion_live_studio.svg by
# scripts/packaging/make_icons.sh): bundle icon on macOS, executable icon on Windows,
# window icon from the Qt resources everywhere.
if(APPLE)
    set(fusion_icns "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon/FusionLiveStudio.icns")
    set_source_files_properties("${fusion_icns}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(fusion_live_studio PRIVATE "${fusion_icns}")
elseif(WIN32)
    target_sources(fusion_live_studio PRIVATE resources/fusion_live_studio.rc)
endif()
qt_add_resources(fusion_live_studio "app_icon"
    PREFIX "/icon"
    BASE resources/icon
    FILES resources/icon/fusion_live_studio_256.png)

# Icons of the interface: Lucide (ISC; the license is next to them), drawn in the wanted
# colour by IconProvider.
file(GLOB fusion_lucide_icons RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons"
     CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/lucide/*.svg")
list(TRANSFORM fusion_lucide_icons PREPEND "resources/icons/")
qt_add_resources(fusion_live_studio "lucide_icons"
    PREFIX "/icons"
    BASE resources/icons
    FILES ${fusion_lucide_icons})

set(FUSION_QML_FILES
    qml/Main.qml
    qml/Theme.qml
    qml/components/Panel.qml
    qml/components/TabbedPanel.qml
    qml/components/MonitorView.qml
    qml/components/InputsPanel.qml
    qml/components/InputTile.qml
    qml/components/TransitionPanel.qml
    qml/components/ScenesPanel.qml
    qml/components/SceneEditorPanel.qml
    qml/components/SceneLayerOverlay.qml
    qml/components/InputPictureOverlay.qml
    qml/components/InputPicturePane.qml
    qml/components/PlacedVideo.qml
    qml/components/SectionLabel.qml
    qml/components/PanelDivider.qml
    qml/components/PropertySlider.qml
    qml/components/PercentField.qml
    qml/components/AppSettingsPage.qml
    qml/components/AudioMixerPanel.qml
    qml/components/PlaybackBar.qml
    qml/components/DocumentBar.qml
    qml/components/PageKeyButtons.qml
    qml/components/PageKeysBar.qml
    qml/components/Fader.qml
    qml/components/MiniSlider.qml
    qml/components/FlatButton.qml
    qml/components/PlaylistDialog.qml
    qml/components/VisualizerDialog.qml
    qml/components/RemoteGuestDialog.qml
    qml/components/SlideshowDialog.qml
    qml/components/SmallCheck.qml
    qml/components/ToggleSwitch.qml
    qml/components/Stepper.qml
    qml/components/DbStepper.qml
    qml/components/FlatCombo.qml
    qml/components/FlatTextField.qml
    qml/components/IconButton.qml
    qml/components/Icon.qml
    qml/components/ButtonContent.qml
    qml/components/IconMenuItem.qml
    qml/components/FlatMenu.qml
    qml/components/FlatDialog.qml
    qml/components/OutputSettingsPage.qml
    qml/components/ReplayPanel.qml
    qml/components/OutputButton.qml
    qml/components/WelcomeView.qml
    qml/components/ProjectSettingsDialog.qml
    qml/components/MultiviewTile.qml
    qml/components/MultiviewView.qml
    qml/components/OutputWindow.qml
    qml/components/ChannelFxDialog.qml
    qml/components/CreditsArea.qml
    qml/components/PtzControllerWindow.qml
    qml/components/PtzCameraDialog.qml
    qml/components/PreflightDialog.qml
    qml/components/LoudnessReadout.qml
    qml/components/HeaderClock.qml
    qml/components/StoragePage.qml
    qml/components/MidiPage.qml
    qml/components/SettingsWindow.qml
    qml/components/SettingsPage.qml
    qml/components/SettingsGroup.qml
    qml/components/SettingRow.qml
    qml/components/SettingNote.qml
    qml/components/ProjectForm.qml
    qml/components/ProjectSettingsPage.qml
    qml/components/PreflightResults.qml
    qml/components/PreflightPage.qml
    qml/components/PtzPicturePanel.qml
    qml/components/PtzBar.qml
    qml/components/PtzJoystick.qml
    qml/components/AddInputDialog.qml
    qml/components/IpCameraForm.qml
    qml/components/BrowserForm.qml
    qml/components/WindowCaptureForm.qml
    qml/components/TextEditorWindow.qml
    qml/components/TextPositionOverlay.qml
    qml/components/BrowserControlWindow.qml
    qml/components/HoldButton.qml)

# Serve every QML file from the module root so that the module's qmldir (and therefore
# the Theme singleton and C++ types) is visible to all files without self-imports.
foreach(qml_file IN LISTS FUSION_QML_FILES)
    get_filename_component(qml_name "${qml_file}" NAME)
    set_source_files_properties("${qml_file}" PROPERTIES QT_RESOURCE_ALIAS "${qml_name}")
endforeach()
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

# The module's build directory would be named like the Linux executable
# (FusionLiveStudio), so it gets its own parent directory.
qt_add_qml_module(fusion_live_studio
    URI FusionLiveStudio
    VERSION 1.0
    OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/qml/FusionLiveStudio
    QML_FILES ${FUSION_QML_FILES})

# The generated QML type registration includes view model headers by file name.
target_include_directories(fusion_live_studio PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/viewmodels)

target_compile_definitions(fusion_live_studio PRIVATE
    FUSION_VERSION="${PROJECT_VERSION}"
    FUSION_BUILD_TYPE="$<CONFIG>")

# Build number and commit for the log (fusion_build_info.h), brought up to date at every build.
find_package(Git QUIET)
set(FUSION_BUILD_INFO_HEADER ${CMAKE_CURRENT_BINARY_DIR}/generated/fusion_build_info.h)
add_custom_target(fusion_build_info
    COMMAND ${CMAKE_COMMAND}
        -DGIT_EXECUTABLE=${GIT_EXECUTABLE}
        -DSOURCE_DIR=${PROJECT_SOURCE_DIR}
        -DTEMPLATE=${PROJECT_SOURCE_DIR}/cmake/fusion_build_info.h.in
        -DOUTPUT=${FUSION_BUILD_INFO_HEADER}
        -P ${PROJECT_SOURCE_DIR}/cmake/build_info.cmake
    BYPRODUCTS ${FUSION_BUILD_INFO_HEADER}
    COMMENT "Build number and commit"
    VERBATIM)
add_dependencies(fusion_live_studio fusion_build_info)
target_include_directories(fusion_live_studio PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)

target_link_libraries(fusion_live_studio PRIVATE
    fusion_ptz_onvif
    fusion_ptz
    fusion_gstreamer
    fusion_streaming
    fusion_recording
    fusion_replay
    fusion_output
    fusion_audio
    fusion_playback
    fusion_scenes
    fusion_switcher
    fusion_inputs
    fusion_application
    fusion_core
    fusion_power
    fusion_midi_system
    fusion_capture
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Multimedia
    Qt6::Network
    Qt6::Svg)

target_link_libraries(fusion_live_studio PRIVATE fusion_slideshow)

if(WIN32)
    # The virtual camera's component lands next to the executable; the package takes it
    # from there (it is not linked: Windows' camera service loads it).
    add_dependencies(fusion_live_studio fusion_vcam)
endif()

if(FUSION_HAS_KEYCHAIN)
    target_link_libraries(fusion_live_studio PRIVATE fusion_keychain)
    target_compile_definitions(fusion_live_studio PRIVATE FUSION_HAS_KEYCHAIN=1)
endif()

if(FUSION_HAS_PDF)
    target_link_libraries(fusion_live_studio PRIVATE fusion_document)
    target_compile_definitions(fusion_live_studio PRIVATE FUSION_HAS_PDF=1)
endif()

if(FUSION_HAS_WEBENGINE)
    target_link_libraries(fusion_live_studio PRIVATE fusion_browser)
    target_compile_definitions(fusion_live_studio PRIVATE FUSION_HAS_WEBENGINE=1)
endif()

fusion_set_warnings(fusion_live_studio)

# Development builds on macOS: the linker's signature identifies a program by its hash, so
# macOS forgets the user's permissions (screen recording, camera) with every build. Signed
# with a requirement on the bundle id instead, they stay. Not a signature for releases: those
# are signed with a Developer ID when they are packaged.
if(APPLE)
    add_custom_command(TARGET fusion_live_studio POST_BUILD
        COMMAND codesign --force --sign - --identifier studio.fusionlive.desktop
                "-r=designated => identifier \"studio.fusionlive.desktop\""
                "$<TARGET_BUNDLE_DIR:fusion_live_studio>"
        COMMENT "Signing the development build"
        VERBATIM)
endif()

install(TARGETS fusion_live_studio
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
