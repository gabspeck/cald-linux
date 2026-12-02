ecm_add_test(tst_skeleton.cpp
    TEST_NAME tst_skeleton
    LINK_LIBRARIES caldcore Qt6::Test
)
ecm_add_test(tst_benchsystem.cpp ../../bench/system.cpp ../../bench/report.cpp ../../bench/oedsource.cpp
    TEST_NAME tst_benchsystem
    LINK_LIBRARIES caldcore Qt6::Test ZLIB::ZLIB
)
if(CALD_BUILD_GUI)
    ecm_add_test(tst_benchlaunch.cpp
        TEST_NAME tst_benchlaunch
        LINK_LIBRARIES Qt6::Test
    )
    target_compile_definitions(tst_benchlaunch PRIVATE CALD_BENCH_PATH="$<TARGET_FILE:cald-bench>")
    add_dependencies(tst_benchlaunch cald-bench)
    # Its inotify watch on the corpus folders also sees other tests reading them.
    set_tests_properties(tst_benchlaunch PROPERTIES RUN_SERIAL TRUE)
endif()
ecm_add_test(tst_watchdog.cpp
    TEST_NAME tst_watchdog
    LINK_LIBRARIES caldcore Qt6::Test
)
ecm_add_test(tst_residentmemory.cpp
    TEST_NAME tst_residentmemory
    LINK_LIBRARIES caldcore Qt6::Test
)
ecm_add_test(tst_mappedfile.cpp
    TEST_NAME tst_mappedfile
    LINK_LIBRARIES caldcore Qt6::Test ZLIB::ZLIB
)
ecm_add_test(tst_oed2data.cpp
    TEST_NAME tst_oed2data
    LINK_LIBRARIES caldcore Qt6::Test ZLIB::ZLIB
)
target_compile_definitions(tst_oed2data PRIVATE CALD_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
ecm_add_test(tst_oed2index.cpp
    TEST_NAME tst_oed2index
    LINK_LIBRARIES caldcore Qt6::Test ZLIB::ZLIB
)
ecm_add_test(tst_oed2entry.cpp
    TEST_NAME tst_oed2entry
    LINK_LIBRARIES caldcore Qt6::Test Qt6::Gui ZLIB::ZLIB
)
ecm_add_test(tst_oed2tool.cpp
    TEST_NAME tst_oed2tool
    LINK_LIBRARIES Qt6::Test ZLIB::ZLIB
)
target_compile_definitions(tst_oed2tool PRIVATE CALD_TOOL_PATH="$<TARGET_FILE:cald-tool>")
add_dependencies(tst_oed2tool cald-tool)
ecm_add_test(tst_table.cpp
    TEST_NAME tst_table
    LINK_LIBRARIES caldcore Qt6::Test
)
ecm_add_test(tst_compressedcolumn.cpp
    TEST_NAME tst_compressedcolumn
    LINK_LIBRARIES caldcore Qt6::Test ZLIB::ZLIB
)
ecm_add_test(tst_virtualfiles.cpp
    TEST_NAME tst_virtualfiles
    LINK_LIBRARIES caldcore Qt6::Test ZLIB::ZLIB
)
ecm_add_test(tst_corpus.cpp
    TEST_NAME tst_corpus
    LINK_LIBRARIES caldcore Qt6::Test
)
ecm_add_test(tst_corpuslocation.cpp
    TEST_NAME tst_corpuslocation
    LINK_LIBRARIES caldcore Qt6::Test
)
ecm_add_test(tst_validation.cpp
    TEST_NAME tst_validation
    LINK_LIBRARIES caldcore Qt6::Test ZLIB::ZLIB
)
target_compile_definitions(tst_validation PRIVATE CALD_TOOL_PATH="$<TARGET_FILE:cald-tool>")
add_dependencies(tst_validation cald-tool)
ecm_add_test(tst_searchgolden.cpp
    TEST_NAME tst_searchgolden
    LINK_LIBRARIES Qt6::Test
)
target_compile_definitions(tst_searchgolden PRIVATE CALD_TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data")
ecm_add_test(tst_searchindex.cpp
    TEST_NAME tst_searchindex
    LINK_LIBRARIES caldcore Qt6::Test
)
ecm_add_test(tst_query.cpp
    TEST_NAME tst_query
    LINK_LIBRARIES caldcore Qt6::Test ZLIB::ZLIB
)
target_compile_definitions(tst_query PRIVATE CALD_TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/tests/data")
ecm_add_test(tst_lookupthread.cpp
    TEST_NAME tst_lookupthread
    LINK_LIBRARIES caldcore Qt6::Test
)
# On the build tree's file system, where reflink copies of the corpus are cheap.
target_compile_definitions(tst_lookupthread PRIVATE CALD_TEST_WORK_DIR="${CMAKE_BINARY_DIR}")
ecm_add_test(tst_entrydocument.cpp
    TEST_NAME tst_entrydocument
    LINK_LIBRARIES caldcore Qt6::Test Qt6::Gui
)
ecm_add_test(tst_lexicon.cpp
    TEST_NAME tst_lexicon
    LINK_LIBRARIES caldcore Qt6::Test ZLIB::ZLIB
)
ecm_add_test(tst_personaldata.cpp
    TEST_NAME tst_personaldata
    LINK_LIBRARIES caldpersonal Qt6::Test
)
ecm_add_test(tst_tool.cpp TEST_NAME tst_tool LINK_LIBRARIES Qt6::Test)
target_compile_definitions(tst_tool PRIVATE
    CALD_TOOL_PATH="$<TARGET_FILE:cald-tool>"
    CALD_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    CALD_INVENTORY_KEYS_SHA="8baf75795b451414b3bfdb1cc8f8aa5f2c191242d32daf738e1658bba810b03d"
    CALD_EXCLUSION_KEYS_SHA="82ad677a49ffaaf709a6561655ad242040a0e07e79495638204654c68b276d15")
add_dependencies(tst_tool cald-tool)

ecm_add_test(tst_catalogs.cpp
    TEST_NAME tst_catalogs
    LINK_LIBRARIES caldcore Qt6::Test
)
ecm_add_test(tst_pictures.cpp
    TEST_NAME tst_pictures
    LINK_LIBRARIES caldcore Qt6::Test
)
ecm_add_test(tst_thesaurus.cpp
    TEST_NAME tst_thesaurus
    LINK_LIBRARIES caldcore Qt6::Test
)

# Full-corpus tests read the original distribution; they skip without one.
if(NOT DEFINED CALD_TEST_CORPUS AND EXISTS ${CMAKE_SOURCE_DIR}/CALD3/cald3.data)
    set(CALD_TEST_CORPUS ${CMAKE_SOURCE_DIR}/CALD3)
endif()
set(CALD_TEST_CORPUS "${CALD_TEST_CORPUS}" CACHE PATH "Original CALD3 folder for full-corpus tests")
if(CALD_TEST_CORPUS)
    set_tests_properties(tst_corpus tst_corpuslocation tst_searchindex tst_catalogs PROPERTIES ENVIRONMENT "CALD_TEST_CORPUS=${CALD_TEST_CORPUS}")
    # One index for the query tests, built before them.
    add_test(NAME build_test_index COMMAND cald-tool build-index --output ${CALD_TEST_INDEX} --corpus ${CALD_TEST_CORPUS})
    set_tests_properties(build_test_index PROPERTIES FIXTURES_SETUP corpus_index)
    set(corpus_index_tests tst_query tst_lexicon tst_lookupthread tst_entrydocument tst_thesaurus tst_pictures tst_tool)
    if(CALD_BUILD_GUI)
        list(APPEND corpus_index_tests tst_benchlaunch)
    endif()
    set_tests_properties(${corpus_index_tests} PROPERTIES FIXTURES_REQUIRED corpus_index
        ENVIRONMENT "CALD_TEST_CORPUS=${CALD_TEST_CORPUS};CALD_TEST_INDEX=${CALD_TEST_INDEX}")
endif()

# Full-disc OED2 tests read the original disc image, folder or OED2.DAT; they
# skip without one.
set(CALD_TEST_OED "" CACHE FILEPATH "Original OED2 disc image, folder or OED2.DAT for full-disc tests")
set(CALD_TEST_OED_INDEX "${CMAKE_BINARY_DIR}/oed2-test-index.cidx" CACHE FILEPATH "OED2 index the full-disc tests build and share")
set(CALD_TEST_OED_DATA "" CACHE FILEPATH "Optional: the supplied disc's OED2.DAT copied out of the image")
if(CALD_TEST_OED)
    # Appended: some of these tests also read the CALD3 corpus and index.
    set_property(TEST tst_oed2data APPEND PROPERTY ENVIRONMENT "CALD_TEST_OED=${CALD_TEST_OED}")
    # One OED2 index for the full-disc tests, built before them.
    add_test(NAME build_oed_test_index COMMAND cald-tool oed-build-index --output ${CALD_TEST_OED_INDEX} --oed ${CALD_TEST_OED})
    set_tests_properties(build_oed_test_index PROPERTIES FIXTURES_SETUP oed_index)
    set(oed_index_tests tst_oed2index tst_lexicon tst_oed2tool tst_oed2entry)
    set_property(TEST ${oed_index_tests} APPEND PROPERTY FIXTURES_REQUIRED oed_index)
    set_property(TEST ${oed_index_tests} APPEND PROPERTY ENVIRONMENT
        "CALD_TEST_OED=${CALD_TEST_OED}" "CALD_TEST_OED_INDEX=${CALD_TEST_OED_INDEX}" "CALD_TEST_OED_DATA=${CALD_TEST_OED_DATA}")
endif()
