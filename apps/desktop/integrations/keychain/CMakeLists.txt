# Operating-system credential store for stream keys (QtKeychain, BSD-2-Clause).
# Uses an installed Qt6Keychain package; with FUSION_FETCH_QTKEYCHAIN it is built from
# source when none is installed (CI, Windows). Without either, the application keeps
# stream keys for the session only (core::MemorySecretStore).
option(FUSION_FETCH_QTKEYCHAIN "Build QtKeychain from source if it is not installed" OFF)

find_package(Qt6Keychain CONFIG QUIET)
if(NOT Qt6Keychain_FOUND AND FUSION_FETCH_QTKEYCHAIN)
    message(STATUS "QtKeychain not found; fetching 0.15.0")
    include(FetchContent)
    set(BUILD_WITH_QT6 ON CACHE BOOL "" FORCE)
    set(BUILD_TRANSLATIONS OFF CACHE BOOL "" FORCE)
    set(BUILD_TEST_APPLICATION OFF CACHE BOOL "" FORCE)
    set(QTKEYCHAIN_STATIC ON CACHE BOOL "" FORCE)
    FetchContent_Declare(qtkeychain
        URL https://github.com/frankosterfeld/qtkeychain/archive/refs/tags/0.15.0.tar.gz)
    FetchContent_MakeAvailable(qtkeychain)
    # The fetched build has no namespaced alias; headers are under its source and binary dirs.
    if(NOT TARGET Qt6Keychain::Qt6Keychain)
        add_library(Qt6Keychain::Qt6Keychain ALIAS qt6keychain)
    endif()
    set(Qt6Keychain_FOUND TRUE)
    set(FUSION_QTKEYCHAIN_FETCHED TRUE)
endif()

if(Qt6Keychain_FOUND)
    add_library(fusion_keychain STATIC
        keychain_secret_store.h
        keychain_secret_store.cpp)
    target_include_directories(fusion_keychain PUBLIC ${PROJECT_SOURCE_DIR}/integrations)
    target_link_libraries(fusion_keychain PUBLIC fusion_core Qt6::Core PRIVATE Qt6Keychain::Qt6Keychain)
    if(FUSION_QTKEYCHAIN_FETCHED)
        # Fetched sources: include as <qt6keychain/keychain.h> like the installed package.
        set(_qtk_include "${CMAKE_CURRENT_BINARY_DIR}/qtkeychain-include")
        file(MAKE_DIRECTORY "${_qtk_include}/qt6keychain")
        # 0.15 keeps sources in qtkeychain/; its generated qkeychain_export.h is in the
        # matching binary folder.
        file(COPY "${qtkeychain_SOURCE_DIR}/qtkeychain/keychain.h" DESTINATION "${_qtk_include}/qt6keychain")
        target_include_directories(fusion_keychain PRIVATE "${_qtk_include}" "${qtkeychain_BINARY_DIR}/qtkeychain")
    endif()
    fusion_set_warnings(fusion_keychain)
    set(FUSION_HAS_KEYCHAIN TRUE PARENT_SCOPE)
    message(STATUS "Stream keys: system keychain (QtKeychain)")
else()
    set(FUSION_HAS_KEYCHAIN FALSE PARENT_SCOPE)
    message(WARNING "QtKeychain not found: stream keys are kept for the session only. "
                    "Install QtKeychain or configure with -DFUSION_FETCH_QTKEYCHAIN=ON.")
endif()
