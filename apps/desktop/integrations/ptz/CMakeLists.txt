# PTZ camera protocols (writing-block 4.11: one adapter per protocol). ONVIF uses SOAP over
# HTTP (Qt Network) and WS-Discovery over UDP; no further dependency.
add_library(fusion_ptz_onvif STATIC
    onvif_soap.h
    onvif_soap.cpp
    onvif_ptz_adapter.h
    onvif_ptz_adapter.cpp
    onvif_discovery.h
    onvif_discovery.cpp)

target_include_directories(fusion_ptz_onvif PUBLIC ${PROJECT_SOURCE_DIR}/integrations)
target_link_libraries(fusion_ptz_onvif PUBLIC fusion_ptz fusion_core Qt6::Core Qt6::Network)
fusion_set_warnings(fusion_ptz_onvif)
