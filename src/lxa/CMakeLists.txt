# CMakeLists.txt for lxa host emulator (x86_64-linux)
# This builds the host process that runs on Linux

# Find required packages
find_package(Threads REQUIRED)
find_package(PNG REQUIRED)

# SDL2: windows, input, sound
find_package(PkgConfig)
if(PkgConfig_FOUND)
    pkg_check_modules(SDL2 sdl2)
endif()

if(NOT SDL2_FOUND)
    message(FATAL_ERROR "SDL2 or pkg-config not found (packages: doc/building.md).")
endif()
message(STATUS "Found SDL2: ${SDL2_VERSION}")

# Core source files (shared between library and executable)
set(LXA_CORE_SOURCES
    lxa.c
    lxa_cli.c
    lxa_clip.c
    lxa_ftxt.c
    lxa_hostclip.c
    lxa_hostclip_wayland.c
    lxa_hostclip_x11.c
    lxa_hostpace.c
    picture_budget.c
    lxa_custom.c
    lxa_cia.c
    lxa_paula.c
    lxa_sound.c
    lxa_dos_host.c
    lxa_dispatch.c
    lxa_events.c
    m68kcpu.c
    m68kdasm.c
    m68kops.c
    lxa_softfloat.c
    util.c
    vfs.c
    config.c
    display.c
    rootless_layout.c
    screen_view.c
    pointer.c
    pointer_cursor.c
    workbench_mode.c
    look.c
    lxa_copper.c
    lxa_profile.c
    lxa_vclock.c
    lxa_coverage.c
    lxa_relay.c
    lxa_override.c
    lxa_unimpl.c
    lxa_rtg.c
)

# Berkeley SoftFloat 3e for the FPU (softfloat3/README.lxa)
set(LXA_SOFTFLOAT_INCLUDES
    ${CMAKE_CURRENT_SOURCE_DIR}/softfloat3
    ${CMAKE_CURRENT_SOURCE_DIR}/softfloat3/source/68k
    ${CMAKE_CURRENT_SOURCE_DIR}/softfloat3/source/include
)

# Common compile options
set(LXA_COMPILE_OPTIONS
    -Wall
    -Werror
    -g
    -O2
    -Wno-format-truncation
    -Wno-format-overflow
    -Wno-return-type
)
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    list(APPEND LXA_COMPILE_OPTIONS -Wno-stringop-truncation)
endif()

# Phase 202: host code coverage (gcov).  `cmake -DLXA_COVERAGE=ON` then
# `make coverage` (see tools/coverage_report.py).
option(LXA_COVERAGE "Instrument host code with gcov" OFF)
set(LXA_COVERAGE_LINK_OPTIONS)
if(LXA_COVERAGE)
    message(STATUS "LXA_COVERAGE enabled: host code built with --coverage")
    list(APPEND LXA_COMPILE_OPTIONS --coverage -O0)
    set(LXA_COVERAGE_LINK_OPTIONS --coverage)
endif()

# What is installed does not tell where it was built, neither in the debug information nor in
# assert(): "src/lxa/vfs.c", and the build directory is "build".  A debugger that is started
# in the source directory finds the files (doc/building.md).  gcov needs the real paths.
# Each directory as CMake writes it, and with symbolic links resolved; the last option that
# fits counts, and the build directory may be in the source directory.
include(CheckCCompilerFlag)
check_c_compiler_flag(-ffile-prefix-map=/a=/b HAVE_FILE_PREFIX_MAP)
if(HAVE_FILE_PREFIX_MAP AND NOT LXA_COVERAGE)
    get_filename_component(_source_real ${CMAKE_SOURCE_DIR} REALPATH)
    get_filename_component(_build_real ${CMAKE_BINARY_DIR} REALPATH)
    foreach(dir ${_source_real} ${CMAKE_SOURCE_DIR})
        list(APPEND LXA_COMPILE_OPTIONS -ffile-prefix-map=${dir}/=)
    endforeach()
    foreach(dir ${_build_real} ${CMAKE_BINARY_DIR})
        list(APPEND LXA_COMPILE_OPTIONS -ffile-prefix-map=${dir}=build)
    endforeach()
endif()

# Phase 126: Optional profiling build
option(PROFILE_BUILD "Enable per-ROM-function profiling instrumentation" OFF)
if(PROFILE_BUILD)
    message(STATUS "PROFILE_BUILD enabled: adding profiling flags")
    list(APPEND LXA_COMPILE_OPTIONS -fno-omit-frame-pointer)
    list(APPEND LXA_COMPILE_DEFINITIONS PROFILE_BUILD)
endif()

if(SDL2_FOUND)
    list(APPEND LXA_COMPILE_DEFINITIONS SDL2_FOUND)
endif()

# The host's clipboard is read on X11 and Wayland with their own libraries,
# loaded at run time (dlopen): only the headers are needed here, and without
# them Amiga programs do not see the host's clips, and stand still while the
# host is too busy to take a picture (lxa_hostpace.c).
include(CheckIncludeFile)
check_include_file(xcb/xfixes.h HAVE_XCB)
check_include_file(X11/Xlib.h HAVE_XLIB)     # SDL_syswm.h needs it
check_include_file(wayland-client.h HAVE_WAYLAND_CLIENT)
foreach(header HAVE_XCB HAVE_XLIB HAVE_WAYLAND_CLIENT)
    if(${header})
        list(APPEND LXA_COMPILE_DEFINITIONS ${header})
    else()
        message(STATUS "${header}: no, the host's clipboard cannot be read there")
    endif()
endforeach()

set(LXA_SDL_LINK_LIBS ${CMAKE_DL_LIBS})
if(SDL2_FOUND)
    # SDL2_LINK_LIBRARIES carries the -L<dir> from pkg-config; plain
    # SDL2_LIBRARIES would let the linker pick a wrong-arch copy from
    # /usr/local/lib on Apple Silicon.
    if(SDL2_LINK_LIBRARIES)
        list(APPEND LXA_SDL_LINK_LIBS ${SDL2_LINK_LIBRARIES})
    else()
        list(APPEND LXA_SDL_LINK_LIBS ${SDL2_LIBRARIES})
    endif()
endif()

# === liblxa static library ===
# This is used by test drivers to control the emulator programmatically
add_library(liblxa STATIC
    ${LXA_CORE_SOURCES}
    lxa_api.c
    lxa_rdd.c
)

target_include_directories(liblxa PUBLIC
    ${CMAKE_SOURCE_DIR}/src/include
    ${CMAKE_CURRENT_SOURCE_DIR}
)

if(SDL2_FOUND)
    target_include_directories(liblxa PRIVATE ${SDL2_INCLUDE_DIRS})
endif()

target_include_directories(liblxa PRIVATE ${LXA_SOFTFLOAT_INCLUDES})
target_compile_options(liblxa PRIVATE ${LXA_COMPILE_OPTIONS})
target_compile_definitions(liblxa PRIVATE ${LXA_COMPILE_DEFINITIONS} LXA_LIBRARY_BUILD)

target_link_libraries(liblxa PUBLIC
    Threads::Threads
    PNG::PNG
    m
)
if(LXA_COVERAGE_LINK_OPTIONS)
    target_link_options(liblxa PUBLIC ${LXA_COVERAGE_LINK_OPTIONS})
endif()

if(LXA_SDL_LINK_LIBS)
    target_link_libraries(liblxa PUBLIC ${LXA_SDL_LINK_LIBS})
endif()

set_target_properties(liblxa PROPERTIES
    ARCHIVE_OUTPUT_DIRECTORY ${HOST_BINARY_DIR}/lib
    OUTPUT_NAME lxa
)

# === liblxa.so (Phase 212) ===
# Shared build of liblxa for the Python bindings (tools/rdd/pylxa.py).
add_library(liblxa_shared SHARED
    ${LXA_CORE_SOURCES}
    lxa_api.c
    lxa_rdd.c
)
target_include_directories(liblxa_shared PUBLIC
    ${CMAKE_SOURCE_DIR}/src/include
    ${CMAKE_CURRENT_SOURCE_DIR}
)
if(SDL2_FOUND)
    target_include_directories(liblxa_shared PRIVATE ${SDL2_INCLUDE_DIRS})
endif()
target_include_directories(liblxa_shared PRIVATE ${LXA_SOFTFLOAT_INCLUDES})
target_compile_options(liblxa_shared PRIVATE ${LXA_COMPILE_OPTIONS})
target_compile_definitions(liblxa_shared PRIVATE ${LXA_COMPILE_DEFINITIONS} LXA_LIBRARY_BUILD)
target_link_libraries(liblxa_shared PUBLIC Threads::Threads PNG::PNG m)
if(LXA_SDL_LINK_LIBS)
    target_link_libraries(liblxa_shared PUBLIC ${LXA_SDL_LINK_LIBS})
endif()
if(LXA_COVERAGE_LINK_OPTIONS)
    target_link_options(liblxa_shared PUBLIC ${LXA_COVERAGE_LINK_OPTIONS})
endif()
set_target_properties(liblxa_shared PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY ${HOST_BINARY_DIR}/lib
    OUTPUT_NAME lxa
    POSITION_INDEPENDENT_CODE ON
)

# === lxa executable ===
add_executable(lxa ${LXA_CORE_SOURCES})

target_include_directories(lxa PRIVATE
    ${CMAKE_SOURCE_DIR}/src/include
    ${CMAKE_CURRENT_SOURCE_DIR}
)

if(SDL2_FOUND)
    target_include_directories(lxa PRIVATE ${SDL2_INCLUDE_DIRS})
endif()

target_include_directories(lxa PRIVATE ${LXA_SOFTFLOAT_INCLUDES})
target_compile_options(lxa PRIVATE ${LXA_COMPILE_OPTIONS})
target_compile_definitions(lxa PRIVATE ${LXA_COMPILE_DEFINITIONS})

target_link_libraries(lxa PRIVATE
    Threads::Threads
    PNG::PNG
    m
)

if(LXA_SDL_LINK_LIBS)
    target_link_libraries(lxa PRIVATE ${LXA_SDL_LINK_LIBS})
endif()
if(LXA_COVERAGE_LINK_OPTIONS)
    target_link_options(lxa PRIVATE ${LXA_COVERAGE_LINK_OPTIONS})
endif()

set_target_properties(lxa PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${HOST_BINARY_DIR}/bin
)

# Installation
install(TARGETS lxa
    RUNTIME DESTINATION bin
)

install(TARGETS liblxa
    ARCHIVE DESTINATION lib
)

install(FILES lxa_api.h
    DESTINATION include
)
