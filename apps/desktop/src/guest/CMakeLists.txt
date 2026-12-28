# Remote guests: the HTTPS server of the guest page and its offers (signalling). The media
# (WebRTC) are received by the remote guest input in integrations/gstreamer.
add_library(fusion_guest STATIC
    http_request.h
    http_request.cpp
    guest_link.h
    guest_link.cpp
    guest_link_qr.h
    guest_link_qr.cpp
    guest_offer.h
    guest_offer.cpp
    guest_server.h
    guest_server.cpp
    self_signed_certificate.h
    self_signed_certificate.cpp)

target_include_directories(fusion_guest PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(fusion_guest PUBLIC fusion_core Qt6::Core Qt6::Network)
# Guest links as QR codes (Project Nayuki's QR Code generator, MIT, third_party/qrcodegen).
target_link_libraries(fusion_guest PRIVATE fusion_qrcodegen)
fusion_set_warnings(fusion_guest)
# The guest server's self-signed certificate (Apache-2.0; also used by Qt's TLS backend and
# GStreamer's DTLS). Without it remote guests cannot join.
if(FUSION_HAS_OPENSSL)
    target_link_libraries(fusion_guest PRIVATE OpenSSL::Crypto)
    target_compile_definitions(fusion_guest PRIVATE FUSION_HAS_OPENSSL=1)
endif()

# The page a guest opens in the browser, embedded in the application.
qt_add_resources(fusion_guest "fusion_guest_page"
    PREFIX "/guest"
    FILES guest_page.html)
