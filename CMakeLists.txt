cmake_minimum_required(VERSION 3.25)

project(cald3 VERSION 0.1.0 LANGUAGES CXX)

# Reverse-DNS ID: desktop file, D-Bus service, AppStream component, icon.
set(CALD3_APP_ID "io.gabriels.cald3" CACHE STRING "Reverse-DNS application ID")

set(QT_MIN_VERSION 6.8)
set(KF_MIN_VERSION 6.8)
option(CALD_BUILD_GUI "Build the application, QML tests and latency benchmark" ON)

find_package(ECM ${KF_MIN_VERSION} REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})

set(KDE_COMPILERSETTINGS_LEVEL 6.0)
include(KDEInstallDirs)
# Register our installed-metadata checks instead of ECM's manifest-only test.
set(KDE_SKIP_TEST_SETTINGS TRUE)
include(KDECMakeSettings)
include(CTest)
include(KDECompilerSettings NO_POLICY_SCOPE)
# Corpus parsing reports malformed data from deep inside readers; exceptions
# keep that out of every call signature.
kde_enable_exceptions()
include(ECMAddTests)
include(FeatureSummary)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Core Gui Sql Test)
if(CALD_BUILD_GUI)
    find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS
        Widgets PrintSupport Quick QuickControls2 Multimedia Pdf PdfQuick WebEngineQuick DBus QuickTest)
endif()
qt_standard_project_setup(REQUIRES 6.8)
# Generated QML type information lands in one tree, so qmlcachegen and qmllint
# see every module of this project.
set(QT_QML_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml)

if(CALD_BUILD_GUI)
    find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS Kirigami CoreAddons Config DBusAddons I18n ColorScheme WindowSystem)
    find_package(KF6KirigamiAddons 1.3 REQUIRED)
endif()
find_package(ZLIB REQUIRED)

# Imports outside this build (Kirigami, Kirigami Addons, KI18n) for the QML
# compiler; Nix and other non-FHS setups pass them through QML_IMPORT_PATH.
if(DEFINED ENV{QML_IMPORT_PATH})
    string(REPLACE ":" ";" CALD3_QML_IMPORT_PATH "$ENV{QML_IMPORT_PATH}")
endif()

configure_file(cald3config.h.in ${CMAKE_BINARY_DIR}/cald3config.h)

add_subdirectory(src/core)
# The QML module depends on the services module defined in src/app.
add_subdirectory(src/app)
if(CALD_BUILD_GUI)
    add_subdirectory(src/qml)
endif()
add_subdirectory(src/tool)
if(CALD_BUILD_GUI)
    add_subdirectory(bench)
endif()
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

include(cmake/AppImage.cmake)

feature_summary(WHAT ALL INCLUDE_QUIET_PACKAGES FATAL_ON_MISSING_REQUIRED_PACKAGES)
