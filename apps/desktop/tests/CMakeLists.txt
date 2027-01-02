find_package(GTest CONFIG QUIET)
if(NOT GTest_FOUND)
    message(STATUS "GoogleTest not found on the system; fetching v1.17.0")
    include(FetchContent)
    FetchContent_Declare(googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.tar.gz)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    # Static, like an installed GoogleTest: a gtest.dll in another folder than the test
    # executables would keep them from starting on Windows.
    set(BUILD_SHARED_LIBS OFF)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
endif()

find_package(Qt6 REQUIRED COMPONENTS Test Network)
include(GoogleTest)

add_executable(fusion_unit_tests
    unit/test_main.cpp
    unit/core/test_result.cpp
    unit/core/test_logging.cpp
    unit/core/test_app_settings.cpp
    unit/core/test_resource_monitor.cpp
    unit/core/test_shutdown_watchdog.cpp
    unit/core/test_health_report.cpp
    unit/core/test_preflight.cpp
    unit/core/test_countdown.cpp
    unit/core/test_folder_usage.cpp
    unit/core/test_lag_stats.cpp
    unit/core/test_build_info.cpp
    unit/storage/test_database.cpp
    unit/storage/test_migrations.cpp
    unit/application/test_project.cpp
    unit/application/test_project_serializer.cpp
    unit/application/test_project_manager.cpp
    unit/application/test_project_recovery.cpp
    unit/application/test_input_groups.cpp
    unit/application/test_program_layers.cpp
    unit/application/test_inputs_persistence.cpp
    unit/application/test_transition_settings.cpp
    unit/application/test_scenes.cpp
    unit/application/test_audio_settings.cpp
    unit/application/test_playlist.cpp
    unit/application/test_slideshow.cpp
    unit/application/test_visualizer.cpp
    unit/inputs/test_input_manager.cpp
    unit/inputs/test_page_keys.cpp
    unit/switcher/test_switcher.cpp
    unit/switcher/test_transition_look.cpp
    unit/scenes/test_scene_manager.cpp
    unit/audio/test_audio_mixer.cpp
    unit/audio/test_channel_dsp.cpp
    unit/audio/test_stream_mixer.cpp
    unit/audio/test_drift_compensator.cpp
    unit/audio/test_aac_rtp_timestamps.cpp
    unit/audio/test_loudness_meter.cpp
    unit/audio/test_asio_channel_pairs.cpp
    unit/audio/test_asio_driver_presence.cpp
    unit/playback/test_playback_director.cpp
    unit/application/test_output_settings.cpp
    unit/output/fake_output_sink.h
    unit/output/test_timestamp_mapper.cpp
    unit/output/test_drop_monitor.cpp
    unit/streaming/test_streaming_manager.cpp
    unit/streaming/test_ndi_output.cpp
    unit/recording/test_recording_manager.cpp
    unit/replay/test_replay_manager.cpp
    unit/application/test_ptz_cameras.cpp
    unit/application/test_text_input.cpp
    unit/application/test_picture_placement.cpp
    unit/ptz/test_ptz_manager.cpp
    unit/ptz/test_onvif.cpp
    unit/midi/test_midi.cpp
    unit/guest/test_guest.cpp)

target_link_libraries(fusion_unit_tests PRIVATE
    fusion_guest
    fusion_midi
    fusion_ptz_onvif
    fusion_ptz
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
    fusion_storage
    fusion_core
    GTest::gtest
    Qt6::Core
    Qt6::Sql
    Qt6::Network
    Qt6::Test)
if(WIN32)
    target_sources(fusion_unit_tests PRIVATE unit/virtualcam/test_vcam_shared.cpp)
    target_link_libraries(fusion_unit_tests PRIVATE fusion_vcam_shared)
endif()
fusion_set_warnings(fusion_unit_tests)

gtest_discover_tests(fusion_unit_tests DISCOVERY_MODE PRE_TEST)

# Integration tests: real GStreamer pipelines. Camera tests are skipped unless
# FUSION_TEST_CAMERA=1 (hardware validation).
add_executable(fusion_integration_tests
    integration/test_main.cpp
    integration/test_camera_mjpeg.cpp
    integration/test_audio_device_input.cpp
    integration/test_camera_sound.cpp
    integration/test_local_sound_clock.cpp
    integration/test_monitor_latency.cpp
    integration/test_process_speed.cpp
    integration/test_gstreamer_inputs.cpp
    integration/test_playlist.cpp
    integration/test_sound_picture.cpp
    integration/test_visualizer.cpp
    integration/test_sample_lag.cpp
    integration/test_single_instance.cpp
    integration/test_midi_input.cpp
    integration/test_asio_devices.cpp
    integration/test_recording_sync.cpp
    integration/test_program_output.cpp
    integration/test_scene_source.cpp
    integration/test_audio_engine.cpp
    integration/test_output_sink.cpp
    integration/test_sample_hub.cpp
    integration/test_bgra_to_nv12.cpp
    integration/test_picture_style.cpp
    integration/test_overlay_picture.cpp
    integration/test_ndi.cpp
    integration/test_ip_camera.cpp
    integration/test_window_input.cpp
    integration/test_performance.cpp
    integration/test_shared_camera.cpp
    # The credits editor's text (Qt GUI only), from the application.
    integration/test_credits_document.cpp
    ${PROJECT_SOURCE_DIR}/app/viewmodels/credits_document.cpp
    ${PROJECT_SOURCE_DIR}/app/single_instance.cpp
    ${PROJECT_SOURCE_DIR}/app/single_instance.h)
target_include_directories(fusion_integration_tests PRIVATE ${PROJECT_SOURCE_DIR}/app/viewmodels ${PROJECT_SOURCE_DIR}/app)
target_link_libraries(fusion_integration_tests PRIVATE
    fusion_gstreamer
    fusion_power
    fusion_midi_system
    fusion_audio
    fusion_playback
    fusion_scenes
    fusion_switcher
    fusion_inputs
    fusion_application
    GTest::gtest
    Qt6::Gui
    Qt6::Multimedia
    Qt6::Network
    Qt6::Test)
if(APPLE)
    # The MIDI test makes a virtual source of its own.
    target_link_libraries(fusion_integration_tests PRIVATE "-framework CoreMIDI" "-framework CoreFoundation")
endif()
fusion_set_warnings(fusion_integration_tests)
target_sources(fusion_integration_tests PRIVATE integration/test_slideshow.cpp)
target_link_libraries(fusion_integration_tests PRIVATE fusion_slideshow)
if(FUSION_HAS_WEBENGINE)
    target_sources(fusion_integration_tests PRIVATE
        integration/test_browser_input.cpp
        integration/test_page_sound_server.cpp
        integration/test_text_input.cpp)
    target_link_libraries(fusion_integration_tests PRIVATE fusion_browser)
    target_compile_definitions(fusion_integration_tests PRIVATE FUSION_HAS_WEBENGINE=1)
endif()
if(WIN32)
    target_sources(fusion_integration_tests PRIVATE integration/test_windows_capture.cpp)
    target_link_libraries(fusion_integration_tests PRIVATE fusion_capture)
    # The virtual camera's component, loaded from next to the tests.
    target_sources(fusion_integration_tests PRIVATE integration/test_virtual_camera.cpp)
    target_link_libraries(fusion_integration_tests PRIVATE fusion_vcam_shared mfplat mfuuid)
    # test_main: is there a graphics card for the web page tests (DXGI)?
    target_link_libraries(fusion_integration_tests PRIVATE dxgi)
    add_dependencies(fusion_integration_tests fusion_vcam)
endif()
if(FUSION_HAS_PDF)
    target_sources(fusion_integration_tests PRIVATE integration/test_document_input.cpp)
    target_link_libraries(fusion_integration_tests PRIVATE fusion_document Qt6::Pdf)
    target_compile_definitions(fusion_integration_tests PRIVATE FUSION_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
endif()
if(FUSION_HAS_WEBRTC)
    # The guest's side of a call is a webrtcbin of the test.
    target_sources(fusion_integration_tests PRIVATE integration/test_remote_guest.cpp)
    target_link_libraries(fusion_integration_tests PRIVATE PkgConfig::GST_WEBRTC)
    if(FUSION_HAS_WEBENGINE)
        # A real browser as the guest: Chromium of Qt WebEngine, with its test devices.
        target_link_libraries(fusion_integration_tests PRIVATE Qt6::WebEngineCore)
    endif()
endif()
# Optional, tests only: an RTSP server on localhost for the IP camera input test (LGPL,
# part of GStreamer; libgstrtspserver-1.0-dev on Ubuntu). Without it that test is skipped.
pkg_check_modules(GST_RTSP_SERVER QUIET IMPORTED_TARGET gstreamer-rtsp-server-1.0)
if(GST_RTSP_SERVER_FOUND)
    target_link_libraries(fusion_integration_tests PRIVATE PkgConfig::GST_RTSP_SERVER)
    target_compile_definitions(fusion_integration_tests PRIVATE FUSION_HAS_RTSP_SERVER=1)
endif()
gtest_discover_tests(fusion_integration_tests
    DISCOVERY_MODE PRE_TEST
    PROPERTIES LABELS integration TIMEOUT 60)

# The offscreen platform renders web pages in software. The "minimal" platform shows no
# window either but uses the real graphics path (Metal), where the bugs were. Browser and
# text inputs run as two tests, each within its own time: together they took 114-120 s on
# the macOS CI runner and passed the limit once #100 added page sound tests.
if(FUSION_HAS_WEBENGINE AND APPLE)
    foreach(metal_test IN ITEMS "browser_metal_tests;BrowserInputTest.*" "text_metal_tests;TextInputTest.*")
        list(GET metal_test 0 metal_name)
        list(GET metal_test 1 metal_filter)
        add_test(NAME ${metal_name} COMMAND fusion_integration_tests --gtest_filter=${metal_filter})
        set_tests_properties(${metal_name} PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=minimal;QT_QUICK_BACKEND=rhi;QSG_RHI_BACKEND=metal"
            FAIL_REGULAR_EXPRESSION "FAILED;null texture;SKIA: Failed;Leaking graphics"
            LABELS integration TIMEOUT 120)
    endforeach()
endif()

# Smoke test: the application starts, the QML main window loads without errors and
# can be rendered. Uses the offscreen platform so it also runs on headless CI.
add_test(NAME desktop_smoke_test
    COMMAND fusion_live_studio --screenshot "${CMAKE_CURRENT_BINARY_DIR}/smoke_test.png")
set_tests_properties(desktop_smoke_test PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    # Any QML warning (binding errors, unknown types, ...) or critical log fails the test.
    FAIL_REGULAR_EXPRESSION "qrc:/;ReferenceError;TypeError;is not a type;\\[critical\\];\\[fatal\\]"
    TIMEOUT 60)
