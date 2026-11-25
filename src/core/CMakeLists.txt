add_library(caldcore STATIC
    catalogs.cpp
    compressedcolumn.cpp
    htmldocument.cpp
    indexbuilder.cpp
    inifile.cpp
    indexmanager.cpp
    lexicon.cpp
    lookupthread.cpp
    mappedfile.cpp
    normalize.cpp
    pictures.cpp
    queryengine.cpp
    residentmemory.cpp
    searchindex.cpp
    table.cpp
    thesaurus.cpp
    corpus.cpp
    corpuslocation.cpp
    entrydocument.cpp
    entrylinks.cpp
    exercises.cpp
    validation.cpp
    version.cpp
    virtualfiles.cpp
    ziparchive.cpp
    watchdog.cpp
)
target_include_directories(caldcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_BINARY_DIR})
target_link_libraries(caldcore PUBLIC Qt6::Core Qt6::Gui PRIVATE ZLIB::ZLIB)
