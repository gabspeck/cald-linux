# Storage has no QML dependency and can be tested without starting the shell.
add_library(caldpersonal STATIC services/personaldata.h services/personaldata.cpp)
target_include_directories(caldpersonal PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/services)
target_link_libraries(caldpersonal PUBLIC Qt6::Core Qt6::Sql)
if(NOT CALD_BUILD_GUI)
    return()
endif()

# C++ types used from QML: the entry view, models and services.
qt_add_library(cald3services STATIC)
qt_add_qml_module(cald3services
    URI io.gabriels.cald3.services
    VERSION 1.0
    DEPENDENCIES QtWebEngine
    IMPORT_PATH ${CALD3_QML_IMPORT_PATH}
    SOURCES
        services/advancedfilters.h services/advancedfilters.cpp
        services/audiocapture.h services/audiocapture.cpp
        services/audiocontrol.h
        services/audioplayer.h services/audioplayer.cpp
        services/corpusimageprovider.h services/corpusimageprovider.cpp
        services/pagerouter.h services/pagerouter.cpp
        services/picturebrowser.h services/picturebrowser.cpp
        services/practicesession.h services/practicesession.cpp
        services/dictionary.h services/dictionary.cpp
        services/dictionarycontrol.h services/dictionarycontrol.cpp
        services/desktopcontrol.h services/desktopcontrol.cpp
        services/entryaccessible.h services/entryaccessible.cpp
        services/entrycontroller.h services/entrycontroller.cpp
        services/entryview.h services/entryview.cpp
        services/exercisebrowser.h services/exercisebrowser.cpp
        services/helpbrowser.h services/helpbrowser.cpp
        services/preferences.h services/preferences.cpp
        services/personallibrary.h services/personallibrary.cpp
        services/outputcontrol.h services/outputcontrol.cpp
        services/personalrowsmodel.h services/personalrowsmodel.cpp
        services/librarycontrol.h services/librarycontrol.cpp
        services/sessionstate.h services/sessionstate.cpp
        services/shortcutportal.h services/shortcutportal.cpp
        services/searchmodel.h services/searchmodel.cpp
        services/studybrowser.h services/studybrowser.cpp
        services/thesaurusbrowser.h services/thesaurusbrowser.cpp
        services/webcontent.h services/webcontent.cpp
        services/webprinter.h services/webprinter.cpp
        services/wordlistmodel.h services/wordlistmodel.cpp
)
# Scripts and native help pages served to the web views (cald://asset, cald://native).
qt_add_resources(cald3services "assets"
    PREFIX /assets
    BASE ${CMAKE_SOURCE_DIR}/src/assets
    FILES
        ${CMAKE_SOURCE_DIR}/src/assets/exercise-shim.js
        ${CMAKE_SOURCE_DIR}/src/assets/selection.js
        ${CMAKE_SOURCE_DIR}/src/assets/help/linux.html
        ${CMAKE_SOURCE_DIR}/src/assets/help/keyboard.html
        ${CMAKE_SOURCE_DIR}/src/assets/help/desktop.html
        ${CMAKE_SOURCE_DIR}/src/assets/help/pronunciation.html
        ${CMAKE_SOURCE_DIR}/src/assets/help/recovery.html
        ${CMAKE_SOURCE_DIR}/src/assets/help/colours.html
)
# KConfigXT settings (cald3rc), also a QML singleton.
kconfig_add_kcfg_files(cald3services settings/cald3settings.kcfgc GENERATE_MOC)
target_include_directories(cald3services PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/services ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(cald3services PUBLIC caldcore caldpersonal Qt6::Quick Qt6::Multimedia Qt6::Pdf Qt6::WebEngineQuick Qt6::WebEngineCore Qt6::Widgets Qt6::PrintSupport KF6::ConfigCore KF6::ConfigGui KF6::WindowSystem Qt6::DBus)

# Shared by cald and cald-bench, so the benchmark measures the real application.
add_library(caldcommands STATIC commands.cpp)
target_include_directories(caldcommands PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_BINARY_DIR})
target_link_libraries(caldcommands PUBLIC Qt6::Core)
add_library(cald3app STATIC
    application.cpp
    activation.cpp
)
target_include_directories(cald3app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(cald3app PUBLIC
    caldcore
    caldcommands
    cald3services
    cald3qmlplugin
    cald3servicesplugin
    Qt6::Widgets Qt6::Quick Qt6::QuickControls2 Qt6::WebEngineQuick
    KF6::CoreAddons KF6::I18n KF6::ColorScheme KF6::DBusAddons Qt6::DBus
)

qt_add_executable(cald-gui
    main.cpp
)
target_link_libraries(cald-gui PRIVATE cald3app)
install(TARGETS cald-gui RUNTIME DESTINATION ${KDE_INSTALL_LIBEXECDIR})
qt_add_executable(cald launcher.cpp)
target_link_libraries(cald PRIVATE caldcommands Qt6::DBus KF6::DBusAddons)
file(RELATIVE_PATH CALD_GUI_RELATIVE_PATH "/${KDE_INSTALL_BINDIR}" "/${KDE_INSTALL_LIBEXECDIR}/cald-gui")
target_compile_definitions(cald PRIVATE CALD_GUI_RELATIVE_PATH="${CALD_GUI_RELATIVE_PATH}")
add_dependencies(cald cald-gui)
install(TARGETS cald ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})

configure_file(../assets/desktop/cald.desktop.in ${CMAKE_CURRENT_BINARY_DIR}/${CALD3_APP_ID}.desktop @ONLY)
configure_file(../assets/desktop/cald.metainfo.xml.in ${CMAKE_CURRENT_BINARY_DIR}/${CALD3_APP_ID}.metainfo.xml @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${CALD3_APP_ID}.desktop DESTINATION ${KDE_INSTALL_APPDIR})
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${CALD3_APP_ID}.metainfo.xml DESTINATION ${KDE_INSTALL_METAINFODIR})
install(FILES ../assets/desktop/cald.svg DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/scalable/apps RENAME ${CALD3_APP_ID}.svg)
# Generate at install time so --prefix relocates the activation command too.
configure_file(../assets/desktop/install-service.cmake.in ${CMAKE_CURRENT_BINARY_DIR}/install-service.cmake @ONLY)
install(SCRIPT ${CMAKE_CURRENT_BINARY_DIR}/install-service.cmake)
