qt_add_executable(cald-tool
    main.cpp
    fullcheck.cpp
    inventory.cpp
    oed2commands.cpp
)
target_link_libraries(cald-tool PRIVATE caldcore Qt6::Core)
qt_add_resources(cald-tool "source_gaps" PREFIX /tool FILES known-source-gaps.json)
if(CALD_BUILD_GUI)
    target_link_libraries(cald-tool PRIVATE Qt6::Pdf)
    target_compile_definitions(cald-tool PRIVATE CALD_HAS_PDF)
endif()
install(TARGETS cald-tool ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
