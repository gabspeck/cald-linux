qt_add_library(cald3qml STATIC)

set_source_files_properties(L10n.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(cald3qml
    URI io.gabriels.cald3
    VERSION 1.0
    IMPORT_PATH ${CALD3_QML_IMPORT_PATH}
    DEPENDENCIES
        TARGET cald3services
    QML_FILES
        Main.qml
        CompactWindow.qml
        L10n.qml
        LookupPage.qml
        EntryPage.qml
        AppearanceSettings.qml
        AudioSettings.qml
        EntrySettings.qml
        DictionarySettings.qml
        IndexSettings.qml
        AboutPage.qml
        ListsPage.qml
        NotesPage.qml
        PracticePage.qml
        ThesaurusPage.qml
        DiscoveryResults.qml
        AdvancedSearchPage.qml
        PicturePage.qml
        StudyPage.qml
        HelpPage.qml
        ExercisePage.qml
)

# Every binding and function must compile to C++; an interpreter fallback
# (untyped access, context properties) fails this test.
if(BUILD_TESTING)
    add_test(NAME qml_compiles_to_cpp
        COMMAND $<TARGET_FILE:Qt6::qmllint> @${CMAKE_CURRENT_BINARY_DIR}/.rcc/qmllint/cald3qml.rsp
            --compiler error --max-warnings 0
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
endif()
