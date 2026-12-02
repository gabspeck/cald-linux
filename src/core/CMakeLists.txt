add_library(caldcore STATIC
    catalogs.cpp
    dictionarybackend.cpp
    blockcache.cpp
    compressedcolumn.cpp
    htmldocument.cpp
    indexbuilder.cpp
    inifile.cpp
    indexmanager.cpp
    lexicon.cpp
    lookupthread.cpp
    oed2data.cpp
    oed2entities.cpp
    oed2index.cpp
    oed2phonetics.cpp
    oed2render.cpp
    oed2sgml.cpp
    oed2source.cpp
    oed2validation.cpp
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
# The OED2 entity table is data reviewed with its evidence; see docs/oed2-format.md.
qt_add_resources(caldcore "oed2_entities" PREFIX /cald FILES oed2-entities.tsv oed2-phonetics.tsv)
target_include_directories(caldcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_BINARY_DIR})
target_link_libraries(caldcore PUBLIC Qt6::Core Qt6::Gui PRIVATE ZLIB::ZLIB)
