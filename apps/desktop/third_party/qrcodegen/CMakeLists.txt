# Project Nayuki's QR Code generator (MIT), unchanged: built without the project's warning
# policy, which is for the project's own code.
add_library(fusion_qrcodegen STATIC qrcodegen.hpp qrcodegen.cpp)
target_include_directories(fusion_qrcodegen PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(fusion_qrcodegen PUBLIC cxx_std_11)
set_target_properties(fusion_qrcodegen PROPERTIES POSITION_INDEPENDENT_CODE ON)
