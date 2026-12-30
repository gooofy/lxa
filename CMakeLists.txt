cmake_minimum_required(VERSION 3.16)

# The version number is in lxa_version.h only
set(LXA_VERSION_HEADER ${CMAKE_CURRENT_SOURCE_DIR}/src/include/lxa_version.h)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${LXA_VERSION_HEADER})
file(STRINGS ${LXA_VERSION_HEADER} LXA_VERSION REGEX "^#define[ \t]+LXA_VERSION_STRING")
if(NOT LXA_VERSION MATCHES "\"([0-9]+\\.[0-9]+\\.[0-9]+)\"")
    message(FATAL_ERROR "no LXA_VERSION_STRING \"x.y.z\" in ${LXA_VERSION_HEADER}")
endif()
project(lxa VERSION ${CMAKE_MATCH_1} LANGUAGES C CXX ASM)

# Option to set installation prefix
if(NOT DEFINED CMAKE_INSTALL_PREFIX)
    set(CMAKE_INSTALL_PREFIX "${CMAKE_SOURCE_DIR}/usr" CACHE PATH "Installation prefix")
endif()

# Option to set LXA system data directory
set(LXA_DATA_DIR "${CMAKE_INSTALL_PREFIX}/share/lxa" CACHE PATH "LXA system data directory")
set(LXA_DEFAULT_PREFIX "$ENV{HOME}/.lxa" CACHE STRING "Default LXA prefix for user environments")

# Define host and target build directories
set(HOST_BINARY_DIR "${CMAKE_BINARY_DIR}/host")
set(TARGET_BINARY_DIR "${CMAKE_BINARY_DIR}/target")

# Create output directories
file(MAKE_DIRECTORY ${HOST_BINARY_DIR}/bin)
file(MAKE_DIRECTORY ${TARGET_BINARY_DIR}/bin)

# === HOST BUILD (x86_64-linux) ===
# Build the lxa host emulator (runs on Linux)
message(STATUS "Configuring host build (x86_64-linux)...")
add_subdirectory(src/lxa host)

# === TARGET BUILD (m68k-amigaos) ===
# Build the ROM and system commands (runs on Amiga)
# We use ExternalProject to handle cross-compilation cleanly
message(STATUS "Configuring target build (m68k-amigaos)...")

# Check for cross-compiler
set(_m68k_hints /opt/amiga/bin)
if(M68K_PREFIX)
    set(_m68k_hints ${M68K_PREFIX}/bin)
elseif(DEFINED ENV{M68K_PREFIX})
    set(_m68k_hints $ENV{M68K_PREFIX}/bin ${_m68k_hints})
endif()
find_program(M68K_GCC m68k-amigaos-gcc
    HINTS ${_m68k_hints}
    DOC "m68k-amigaos GCC cross-compiler"
)

if(M68K_GCC)
    message(STATUS "Found m68k-amigaos-gcc: ${M68K_GCC}")

    # Toolchain prefix is <prefix>/bin/m68k-amigaos-gcc; the subdirectories
    # use it to locate the other tools and the NDK includes. An explicit
    # -DM68K_PREFIX=... takes precedence. Resolve symlinks first so a link
    # in /usr/local/bin still yields the real install prefix.
    if(NOT DEFINED M68K_PREFIX)
        get_filename_component(M68K_GCC_REAL "${M68K_GCC}" REALPATH)
        get_filename_component(M68K_GCC_BINDIR "${M68K_GCC_REAL}" DIRECTORY)
        get_filename_component(M68K_PREFIX "${M68K_GCC_BINDIR}" DIRECTORY)
    endif()
    
    # Add ROM build (cross-compiled)
    add_subdirectory(src/rom target/rom)
    
    # Add system commands (cross-compiled)
    add_subdirectory(sys target/sys)
    
    # Add bgui.library (cross-compiled, m68k library)
    add_subdirectory(src/bgui target/bgui)
    
    # Add samples (cross-compiled)
    add_subdirectory(samples target/samples)
else()
    message(WARNING "m68k-amigaos-gcc not found. ROM and system commands will not be built.")
    message(STATUS "Install the Amiga cross-compiler from https://codeberg.org/bebbo/amiga-gcc")
endif()

# === Installation Configuration ===

# Install directories
include(GNUInstallDirs)

# Install lxa binary
install(TARGETS lxa
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

# Install system template from share/lxa directory
if(EXISTS "${CMAKE_SOURCE_DIR}/share/lxa")
    install(DIRECTORY ${CMAKE_SOURCE_DIR}/share/lxa/
        DESTINATION share/lxa
    )
endif()

# The licence texts that share/lxa/THIRD-PARTY.md refers to
install(FILES ${CMAKE_SOURCE_DIR}/LICENSE ${CMAKE_SOURCE_DIR}/src/regina/COPYING-LIB
    DESTINATION share/lxa)

# Also install the generated commands and ROM to the system template
install(CODE "
    # Copy commands to the installed template after they're built
    if(EXISTS \"${CMAKE_BINARY_DIR}/target/sys/C\")
        file(COPY \"${CMAKE_BINARY_DIR}/target/sys/C/\" 
            DESTINATION \"${CMAKE_INSTALL_PREFIX}/share/lxa/System/C\"
            FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE
        )
    endif()
    if(EXISTS \"${CMAKE_BINARY_DIR}/target/sys/System\")
        file(COPY \"${CMAKE_BINARY_DIR}/target/sys/System/\" 
            DESTINATION \"${CMAKE_INSTALL_PREFIX}/share/lxa/System/System\"
            FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE
        )
    endif()
    if(EXISTS \"${CMAKE_BINARY_DIR}/target/samples/Samples\")
        file(COPY \"${CMAKE_BINARY_DIR}/target/samples/Samples/\" 
            DESTINATION \"${CMAKE_INSTALL_PREFIX}/share/lxa/System/Samples\"
            FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE
        )
    endif()
    if(EXISTS \"${CMAKE_BINARY_DIR}/target/rom/lxa.rom\")
        file(COPY \"${CMAKE_BINARY_DIR}/target/rom/lxa.rom\" 
            DESTINATION \"${CMAKE_INSTALL_PREFIX}/share/lxa/\"
        )
    endif()
    if(EXISTS \"${CMAKE_BINARY_DIR}/target/rom/lxa.rom.map\")
        file(COPY \"${CMAKE_BINARY_DIR}/target/rom/lxa.rom.map\" 
            DESTINATION \"${CMAKE_INSTALL_PREFIX}/share/lxa/\"
        )
    endif()
")

# Custom target to install system commands into the template
add_custom_target(install-sys-commands
    COMMENT "Installing system commands to template directory"
)

# Custom target to install ROM into the data directory
add_custom_target(install-rom
    COMMENT "Installing ROM to data directory"
)

enable_testing()

# === Unit Tests ===
# Add unit tests (host-side testing with Unity framework)
option(BUILD_UNIT_TESTS "Build unit tests" ON)
if(BUILD_UNIT_TESTS)
    message(STATUS "Configuring unit tests...")
    add_subdirectory(tests/unit)
endif()

# === Google Test Integration ===
# Enable Google Test for modern C++ testing
option(BUILD_GTESTS "Build Google Test suites" ON)
if(BUILD_GTESTS)
    find_package(PkgConfig)
    if(PkgConfig_FOUND)
        pkg_check_modules(GTEST gtest)
        pkg_check_modules(GMOCK gmock)
    endif()
    
    if(GTEST_FOUND)
        message(STATUS "Found Google Test: ${GTEST_VERSION}")
    else()
        message(WARNING "Google Test not found: the tests in tests/drivers are not built (doc/building.md)")
        set(BUILD_GTESTS OFF)
    endif()
endif()

# === Test Drivers ===
# Add test drivers (host-side C programs that use liblxa API)
option(BUILD_TEST_DRIVERS "Build test drivers" ON)
if(BUILD_TEST_DRIVERS AND BUILD_GTESTS)      # they need Google Test
    message(STATUS "Configuring test drivers...")
    add_subdirectory(tests/drivers)
endif()

# === Coverage (Phase 202) ===
# `make coverage` runs the full suite with ROM coverage recording
# (LXA_ROM_COVERAGE) and, if configured with -DLXA_COVERAGE=ON, host gcov,
# then writes the merged report to build/coverage/ and the per-LVO table to
# doc/coverage/.
find_package(Python3 COMPONENTS Interpreter)
add_custom_target(coverage
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/coverage_report.py
            --build ${CMAKE_BINARY_DIR} --run-tests
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    USES_TERMINAL
    COMMENT "Running test suite with coverage and writing merged report"
)

# === Summary ===
message(STATUS "")
message(STATUS "LXA Configuration:")
message(STATUS "  Install prefix:       ${CMAKE_INSTALL_PREFIX}")
message(STATUS "  Data directory:       ${LXA_DATA_DIR}")
message(STATUS "  Default user prefix:  ${LXA_DEFAULT_PREFIX}")
message(STATUS "  Cross-compiler:       ${M68K_GCC}")
message(STATUS "  Unit tests:           ${BUILD_UNIT_TESTS}")
message(STATUS "  Google Tests:         ${BUILD_GTESTS}")
message(STATUS "  Test drivers:         ${BUILD_TEST_DRIVERS}")
message(STATUS "")
