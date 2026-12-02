ecm_add_test(tst_entryview.cpp
    TEST_NAME tst_entryview
    LINK_LIBRARIES cald3services Qt6::Test Qt6::Quick
)
find_program(CALD_DBUS_RUN_SESSION dbus-run-session REQUIRED)
add_test(NAME install_test_prefix COMMAND ${CMAKE_COMMAND} --install ${CMAKE_BINARY_DIR} --prefix ${CMAKE_BINARY_DIR}/test-install)
set_tests_properties(install_test_prefix PROPERTIES FIXTURES_SETUP installed_cald)
find_program(CALD_DESKTOP_FILE_VALIDATE desktop-file-validate REQUIRED)
find_program(CALD_APPSTREAMCLI appstreamcli REQUIRED)
add_test(NAME desktopfiletest COMMAND ${CALD_DESKTOP_FILE_VALIDATE}
    ${CMAKE_BINARY_DIR}/test-install/${KDE_INSTALL_APPDIR}/${CALD3_APP_ID}.desktop)
# The user deferred a project homepage on 2026-11-16. Keep that diagnostic
# visible as info; every other warning/error still fails installed validation.
add_test(NAME appstreamtest COMMAND ${CALD_APPSTREAMCLI} validate --no-net
    --override=url-homepage-missing=info
    ${CMAKE_BINARY_DIR}/test-install/${KDE_INSTALL_METAINFODIR}/${CALD3_APP_ID}.metainfo.xml)
set_tests_properties(desktopfiletest appstreamtest PROPERTIES FIXTURES_REQUIRED installed_cald)
add_executable(tst_installed tst_installed.cpp)
target_link_libraries(tst_installed PRIVATE caldcore Qt6::Test Qt6::DBus)
target_compile_definitions(tst_installed PRIVATE CALD_TEST_INSTALL_PREFIX="${CMAKE_BINARY_DIR}/test-install")
add_dependencies(tst_installed cald cald-tool)
add_test(NAME tst_installed COMMAND ${CALD_DBUS_RUN_SESSION} --config-file=${CMAKE_SOURCE_DIR}/tests/data/session-bus.conf -- $<TARGET_FILE:tst_installed>)
set_tests_properties(tst_installed PROPERTIES FIXTURES_REQUIRED "installed_cald;corpus_index"
    ENVIRONMENT "CALD_TEST_CORPUS=${CALD_TEST_CORPUS};CALD_TEST_INDEX=${CALD_TEST_INDEX}")
add_executable(tst_desktop tst_desktop.cpp)
target_link_libraries(tst_desktop PRIVATE cald3app Qt6::Test)
target_compile_definitions(tst_desktop PRIVATE CALD_EXECUTABLE="$<TARGET_FILE:cald>")
add_dependencies(tst_desktop cald)
add_test(NAME tst_desktop COMMAND ${CALD_DBUS_RUN_SESSION} --config-file=${CMAKE_SOURCE_DIR}/tests/data/session-bus.conf -- $<TARGET_FILE:tst_desktop>)
add_executable(tst_shortcutportal tst_shortcutportal.cpp)
target_link_libraries(tst_shortcutportal PRIVATE cald3services Qt6::Test)
add_test(NAME tst_shortcutportal COMMAND ${CALD_DBUS_RUN_SESSION} --config-file=${CMAKE_SOURCE_DIR}/tests/data/session-bus.conf -- $<TARGET_FILE:tst_shortcutportal>)
ecm_add_test(tst_output.cpp TEST_NAME tst_output LINK_LIBRARIES cald3app Qt6::Test Qt6::Pdf)
if(CALD_TEST_CORPUS)
    set_tests_properties(tst_output PROPERTIES FIXTURES_REQUIRED corpus_index
        ENVIRONMENT "CALD_TEST_CORPUS=${CALD_TEST_CORPUS};CALD_TEST_INDEX=${CALD_TEST_INDEX}")
endif()
if(CALD_TEST_CORPUS)
    set_tests_properties(tst_desktop PROPERTIES FIXTURES_REQUIRED corpus_index
        ENVIRONMENT "CALD_TEST_CORPUS=${CALD_TEST_CORPUS};CALD_TEST_INDEX=${CALD_TEST_INDEX}")
endif()
ecm_add_test(tst_launch.cpp
    TEST_NAME tst_launch
    LINK_LIBRARIES cald3app Qt6::Test ZLIB::ZLIB
)
target_include_directories(tst_launch PRIVATE ${CMAKE_SOURCE_DIR}/tests/core)
if(CALD_TEST_CORPUS)
    set_tests_properties(tst_launch PROPERTIES ENVIRONMENT "CALD_TEST_CORPUS=${CALD_TEST_CORPUS}")
endif()
ecm_add_test(tst_dictionaryswitch.cpp
    TEST_NAME tst_dictionaryswitch
    LINK_LIBRARIES cald3app Qt6::Test Qt6::Quick Qt6::Qml ZLIB::ZLIB
)
target_include_directories(tst_dictionaryswitch PRIVATE ${CMAKE_SOURCE_DIR}/tests/core)
if(CALD_TEST_CORPUS)
    set_tests_properties(tst_dictionaryswitch PROPERTIES FIXTURES_REQUIRED corpus_index
        ENVIRONMENT "CALD_TEST_CORPUS=${CALD_TEST_CORPUS};CALD_TEST_INDEX=${CALD_TEST_INDEX}")
endif()
ecm_add_test(tst_dictionary.cpp
    TEST_NAME tst_dictionary
    LINK_LIBRARIES cald3services Qt6::Test
)
ecm_add_test(tst_entrycontroller.cpp
    TEST_NAME tst_entrycontroller
    LINK_LIBRARIES cald3services cald3servicesplugin Qt6::Test Qt6::Quick Qt6::Qml
)
if(CALD_TEST_CORPUS)
    set_tests_properties(tst_entrycontroller PROPERTIES FIXTURES_REQUIRED corpus_index
        ENVIRONMENT "CALD_TEST_CORPUS=${CALD_TEST_CORPUS};CALD_TEST_INDEX=${CALD_TEST_INDEX}")
endif()
# The OED2 acceptance walkthrough on the supplied sources (docs/acceptance.md);
# not part of the default test run.
add_executable(oedwalkthrough oedwalkthrough.cpp)
target_link_libraries(oedwalkthrough PRIVATE cald3app Qt6::Test Qt6::Quick Qt6::Qml)
# Writes PNGs for visual review; not part of the default test run.
add_executable(tst_entrygallery tst_entrygallery.cpp)
target_link_libraries(tst_entrygallery PRIVATE cald3services cald3servicesplugin Qt6::Test Qt6::Quick Qt6::Qml)
target_compile_definitions(tst_entrygallery PRIVATE CALD_GALLERY_DEFAULT="${CMAKE_BINARY_DIR}/entry-gallery")
ecm_add_test(tst_mainwindow.cpp
    TEST_NAME tst_mainwindow
    LINK_LIBRARIES cald3app Qt6::Test Qt6::Quick Qt6::Qml
)
if(CALD_TEST_CORPUS)
    set_tests_properties(tst_mainwindow PROPERTIES FIXTURES_REQUIRED corpus_index
        ENVIRONMENT "CALD_TEST_CORPUS=${CALD_TEST_CORPUS};CALD_TEST_INDEX=${CALD_TEST_INDEX}")
endif()
ecm_add_test(tst_startup.cpp
    TEST_NAME tst_startup
    LINK_LIBRARIES cald3app Qt6::Test Qt6::Quick Qt6::Qml
)
ecm_add_test(tst_preferences.cpp
    TEST_NAME tst_preferences
    LINK_LIBRARIES cald3app Qt6::Test Qt6::Quick Qt6::Qml
)
ecm_add_test(tst_personalfailure.cpp
    TEST_NAME tst_personalfailure
    LINK_LIBRARIES cald3app Qt6::Test Qt6::Quick Qt6::Qml
)
ecm_add_test(tst_lists.cpp
    TEST_NAME tst_lists
    LINK_LIBRARIES cald3app Qt6::Test Qt6::Quick Qt6::Qml Qt6::Pdf
)
ecm_add_test(tst_notes.cpp
    TEST_NAME tst_notes
    LINK_LIBRARIES cald3app Qt6::Test Qt6::Quick Qt6::Qml
)
ecm_add_test(tst_sessionstate.cpp
    TEST_NAME tst_sessionstate
    LINK_LIBRARIES cald3app Qt6::Test Qt6::Quick Qt6::Qml
)
target_compile_definitions(tst_sessionstate PRIVATE CALD_TOOL_PATH="$<TARGET_FILE:cald-tool>")
add_dependencies(tst_sessionstate cald-tool)
if(CALD_TEST_CORPUS)
    set_tests_properties(tst_preferences tst_personalfailure tst_lists tst_notes tst_sessionstate PROPERTIES FIXTURES_REQUIRED corpus_index
        ENVIRONMENT "CALD_TEST_CORPUS=${CALD_TEST_CORPUS};CALD_TEST_INDEX=${CALD_TEST_INDEX}")
endif()
if(CALD_TEST_CORPUS)
    set_tests_properties(tst_startup PROPERTIES ENVIRONMENT "CALD_TEST_CORPUS=${CALD_TEST_CORPUS}")
endif()
ecm_add_test(tst_audio.cpp
    TEST_NAME tst_audio
    LINK_LIBRARIES cald3services cald3servicesplugin Qt6::Test Qt6::Quick Qt6::Qml Qt6::Multimedia
)
if(CALD_TEST_CORPUS)
    set_tests_properties(tst_audio PROPERTIES FIXTURES_REQUIRED corpus_index
        ENVIRONMENT "CALD_TEST_CORPUS=${CALD_TEST_CORPUS};CALD_TEST_INDEX=${CALD_TEST_INDEX}")
endif()
ecm_add_test(tst_practice.cpp
    TEST_NAME tst_practice
    LINK_LIBRARIES cald3app Qt6::Test Qt6::Quick Qt6::Qml Qt6::Multimedia
)
if(CALD_TEST_CORPUS)
    set_tests_properties(tst_practice PROPERTIES FIXTURES_REQUIRED corpus_index
        ENVIRONMENT "CALD_TEST_CORPUS=${CALD_TEST_CORPUS};CALD_TEST_INDEX=${CALD_TEST_INDEX}")
endif()
# Real devices on a private PipeWire server; skipped unless started through
# tests/audio/practice-session.sh.
ecm_add_test(tst_practiceaudio.cpp
    TEST_NAME tst_practiceaudio
    LINK_LIBRARIES cald3app Qt6::Test Qt6::Quick Qt6::Qml Qt6::Multimedia
)
ecm_add_test(tst_thesauruspage.cpp
    TEST_NAME tst_thesauruspage
    LINK_LIBRARIES cald3app Qt6::Test Qt6::Quick Qt6::Qml
)
if(CALD_TEST_CORPUS)
    set_tests_properties(tst_thesauruspage PROPERTIES FIXTURES_REQUIRED corpus_index
        ENVIRONMENT "CALD_TEST_CORPUS=${CALD_TEST_CORPUS};CALD_TEST_INDEX=${CALD_TEST_INDEX}")
endif()
ecm_add_test(tst_advancedsearch.cpp
    TEST_NAME tst_advancedsearch
    LINK_LIBRARIES cald3app Qt6::Test Qt6::Quick Qt6::Qml
)
if(CALD_TEST_CORPUS)
    set_tests_properties(tst_advancedsearch PROPERTIES FIXTURES_REQUIRED corpus_index
        ENVIRONMENT "CALD_TEST_CORPUS=${CALD_TEST_CORPUS};CALD_TEST_INDEX=${CALD_TEST_INDEX}")
endif()
ecm_add_test(tst_picturepage.cpp
    TEST_NAME tst_picturepage
    LINK_LIBRARIES cald3app Qt6::Test Qt6::Quick Qt6::Qml
)
if(CALD_TEST_CORPUS)
    set_tests_properties(tst_picturepage PROPERTIES FIXTURES_REQUIRED corpus_index
        ENVIRONMENT "CALD_TEST_CORPUS=${CALD_TEST_CORPUS};CALD_TEST_INDEX=${CALD_TEST_INDEX}")
endif()
ecm_add_test(tst_studypage.cpp
    TEST_NAME tst_studypage
    LINK_LIBRARIES cald3app Qt6::Test Qt6::Quick Qt6::Qml Qt6::Pdf
)
if(CALD_TEST_CORPUS)
    set_tests_properties(tst_studypage PROPERTIES FIXTURES_REQUIRED corpus_index
        ENVIRONMENT "CALD_TEST_CORPUS=${CALD_TEST_CORPUS};CALD_TEST_INDEX=${CALD_TEST_INDEX}")
endif()
ecm_add_test(tst_helppage.cpp
    TEST_NAME tst_helppage
    LINK_LIBRARIES cald3app Qt6::Test Qt6::Quick Qt6::Qml
)
if(CALD_TEST_CORPUS)
    set_tests_properties(tst_helppage PROPERTIES FIXTURES_REQUIRED corpus_index
        ENVIRONMENT "CALD_TEST_CORPUS=${CALD_TEST_CORPUS};CALD_TEST_INDEX=${CALD_TEST_INDEX}")
endif()
ecm_add_test(tst_exercisepage.cpp
    TEST_NAME tst_exercisepage
    LINK_LIBRARIES cald3app Qt6::Test Qt6::Quick Qt6::Qml Qt6::Pdf
)
if(CALD_TEST_CORPUS)
    set_tests_properties(tst_exercisepage PROPERTIES FIXTURES_REQUIRED corpus_index TIMEOUT 300
        ENVIRONMENT "CALD_TEST_CORPUS=${CALD_TEST_CORPUS};CALD_TEST_INDEX=${CALD_TEST_INDEX}")
endif()
