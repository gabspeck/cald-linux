qt_add_executable(cald-bench
    main.cpp
    memory.cpp
    oed.cpp
    oedsource.cpp
    command.cpp
    interactions.cpp
    framemeter.cpp
    report.cpp
    system.cpp
    tier.cpp
    workload.cpp
)
target_compile_definitions(cald-bench PRIVATE CALD3_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_compile_definitions(cald-bench PRIVATE CALD_EXECUTABLE="$<TARGET_FILE:cald>")
add_dependencies(cald-bench cald)
target_link_libraries(cald-bench PRIVATE cald3app cald3services Qt6::Quick Qt6::Multimedia ZLIB::ZLIB)
