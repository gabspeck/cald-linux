# Packaging is deliberately absent from ALL and install. Discover Nix only
# when the user explicitly requests the target, including in a non-Nix build.
if(CALD_BUILD_GUI AND CMAKE_SYSTEM_NAME STREQUAL "Linux"
        AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
    add_custom_target(appimage
        COMMAND ${CMAKE_COMMAND}
            "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}"
            "-DBINARY_DIR=${CMAKE_BINARY_DIR}"
            "-DAPP_VERSION=${PROJECT_VERSION}"
            -P ${CMAKE_CURRENT_LIST_DIR}/BuildAppImage.cmake
        COMMENT "Build the locked NixOS AppImage package"
        USES_TERMINAL VERBATIM
    )
    if(BUILD_TESTING)
        add_test(NAME appimage_driver
            COMMAND ${CMAKE_COMMAND} "-DDRIVER=${CMAKE_CURRENT_LIST_DIR}/BuildAppImage.cmake"
                "-DTEST_ROOT=${CMAKE_BINARY_DIR}/appimage-driver-tests"
                -P ${CMAKE_SOURCE_DIR}/tests/packaging/driver.cmake)
    endif()
endif()
