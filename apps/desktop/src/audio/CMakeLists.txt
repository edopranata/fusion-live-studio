add_library(fusion_audio STATIC
    mix_state.h
    mix_state.cpp
    audio_engine.h
    audio_engine.cpp
    audio_mixer.h
    audio_mixer.cpp
    channel_dsp.h
    channel_dsp.cpp
    stream_mixer.h
    stream_mixer.cpp
    drift_compensator.h
    drift_compensator.cpp
    aac_rtp_timestamps.h
    aac_rtp_timestamps.cpp
    loudness_meter.h
    loudness_meter.cpp
    asio_channel_pairs.h
    asio_channel_pairs.cpp
    asio_driver_presence.h
    asio_driver_presence.cpp)

target_include_directories(fusion_audio PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(fusion_audio PUBLIC fusion_switcher fusion_application fusion_core Qt6::Core)
fusion_set_warnings(fusion_audio)
