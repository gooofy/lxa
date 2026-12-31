# Unit Tests CMakeLists.txt
# Uses Unity framework for host-side unit testing

cmake_minimum_required(VERSION 3.16)

# === Coverage Option ===
option(COVERAGE "Enable code coverage" OFF)
if(COVERAGE)
    message(STATUS "Code coverage enabled")
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -fprofile-arcs -ftest-coverage")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -fprofile-arcs -ftest-coverage")
endif()

# Find source files
set(UNITY_DIR ${CMAKE_CURRENT_SOURCE_DIR}/unity)
set(UNITY_SRCS
    ${UNITY_DIR}/unity.c
)

# Unity library
add_library(unity STATIC ${UNITY_SRCS})
target_include_directories(unity PUBLIC ${UNITY_DIR})

# Include project headers
set(PROJECT_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)
set(LXA_SRC_DIR ${PROJECT_ROOT}/src/lxa)
set(ROM_SRC_DIR ${PROJECT_ROOT}/src/rom)
set(INCLUDE_DIR ${PROJECT_ROOT}/src/include)

# === Stub library for unit tests ===
# Provides stub implementations to avoid pulling in full emulator
add_library(test_stubs STATIC
    stubs.c
)
target_include_directories(test_stubs PUBLIC
    ${LXA_SRC_DIR}
    ${INCLUDE_DIR}
)

# === VFS Unit Tests ===
# Tests the host-side VFS layer (path resolution, case-insensitivity, etc.)
add_executable(test_vfs
    test_vfs.c
    ${LXA_SRC_DIR}/vfs.c
    ${LXA_SRC_DIR}/lxa_override.c
    ${LXA_SRC_DIR}/config.c
)
target_include_directories(test_vfs PRIVATE
    ${UNITY_DIR}
    ${LXA_SRC_DIR}
    ${INCLUDE_DIR}
)
target_link_libraries(test_vfs unity test_stubs)
target_compile_definitions(test_vfs PRIVATE 
    UNIT_TESTING=1
    _GNU_SOURCE
)

# Register the test
add_test(NAME unit_vfs COMMAND test_vfs)

# === Config Unit Tests ===
add_executable(test_config
    test_config.c
    ${LXA_SRC_DIR}/config.c
    ${LXA_SRC_DIR}/vfs.c
    ${LXA_SRC_DIR}/lxa_override.c
)
target_include_directories(test_config PRIVATE
    ${UNITY_DIR}
    ${LXA_SRC_DIR}
    ${INCLUDE_DIR}
)
target_link_libraries(test_config unity test_stubs)
target_compile_definitions(test_config PRIVATE 
    UNIT_TESTING=1
    _GNU_SOURCE
)

add_test(NAME unit_config COMMAND test_config)

# === Workbench screen mode ===
add_executable(test_workbench_mode
    test_workbench_mode.c
    ${LXA_SRC_DIR}/workbench_mode.c
    ${LXA_SRC_DIR}/config.c
    ${LXA_SRC_DIR}/vfs.c
    ${LXA_SRC_DIR}/lxa_override.c
)
target_include_directories(test_workbench_mode PRIVATE
    ${UNITY_DIR}
    ${LXA_SRC_DIR}
    ${INCLUDE_DIR}
)
target_link_libraries(test_workbench_mode unity test_stubs)
target_compile_definitions(test_workbench_mode PRIVATE
    UNIT_TESTING=1
    _GNU_SOURCE
)

add_test(NAME unit_workbench_mode COMMAND test_workbench_mode)

# === Memory Access Unit Tests ===
# Tests memory read/write operations, byte ordering, and region boundaries
add_executable(test_memory
    test_memory.c
)
target_include_directories(test_memory PRIVATE
    ${UNITY_DIR}
    ${LXA_SRC_DIR}
    ${INCLUDE_DIR}
)
target_link_libraries(test_memory unity)
target_compile_definitions(test_memory PRIVATE 
    UNIT_TESTING=1
    _GNU_SOURCE
)

add_test(NAME unit_memory COMMAND test_memory)

# === Rootless Layout Unit Tests ===
add_executable(test_rootless_layout
    test_rootless_layout.c
    ${LXA_SRC_DIR}/rootless_layout.c
)
target_include_directories(test_rootless_layout PRIVATE
    ${UNITY_DIR}
    ${LXA_SRC_DIR}
    ${INCLUDE_DIR}
)
target_link_libraries(test_rootless_layout unity)
target_compile_definitions(test_rootless_layout PRIVATE
    UNIT_TESTING=1
    _GNU_SOURCE
)

add_test(NAME unit_rootless_layout COMMAND test_rootless_layout)

# === Mouse Pointer as a Host Cursor ===
add_executable(test_pointer_cursor
    test_pointer_cursor.c       # it includes pointer_cursor.c
)
target_include_directories(test_pointer_cursor PRIVATE
    ${UNITY_DIR}
    ${LXA_SRC_DIR}
    ${INCLUDE_DIR}
)
target_link_libraries(test_pointer_cursor unity m)
target_compile_definitions(test_pointer_cursor PRIVATE
    UNIT_TESTING=1
    _GNU_SOURCE
)

add_test(NAME unit_pointer_cursor COMMAND test_pointer_cursor)

# === Screen View Unit Tests ===
add_executable(test_screen_view
    test_screen_view.c
    ${LXA_SRC_DIR}/screen_view.c
)
target_include_directories(test_screen_view PRIVATE
    ${UNITY_DIR}
    ${LXA_SRC_DIR}
    ${INCLUDE_DIR}
)
target_link_libraries(test_screen_view unity)
target_compile_definitions(test_screen_view PRIVATE
    UNIT_TESTING=1
    _GNU_SOURCE
)

add_test(NAME unit_screen_view COMMAND test_screen_view)

# === Picture Budget Unit Tests ===
add_executable(test_picture_budget
    test_picture_budget.c
    ${LXA_SRC_DIR}/picture_budget.c
)
target_include_directories(test_picture_budget PRIVATE
    ${UNITY_DIR}
    ${LXA_SRC_DIR}
)
target_link_libraries(test_picture_budget unity)

add_test(NAME unit_picture_budget COMMAND test_picture_budget)

# === Ctrl-C ===
add_executable(test_break test_break.c)
target_link_libraries(test_break unity liblxa)

add_test(NAME unit_break COMMAND test_break)

# === Logging Utility Unit Tests ===
add_executable(test_util
    test_util.c
    ${LXA_SRC_DIR}/util.c
)
target_include_directories(test_util PRIVATE
    ${UNITY_DIR}
    ${LXA_SRC_DIR}
    ${INCLUDE_DIR}
)
target_link_libraries(test_util unity pthread)
target_compile_definitions(test_util PRIVATE
    UNIT_TESTING=1
    _GNU_SOURCE
)

add_test(NAME unit_util COMMAND test_util)

# === Paula Unit Tests ===
add_executable(test_paula
    test_paula.c
    ${LXA_SRC_DIR}/lxa_paula.c
    ${LXA_SRC_DIR}/lxa_sound.c
    ${LXA_SRC_DIR}/config.c
    ${LXA_SRC_DIR}/vfs.c
    ${LXA_SRC_DIR}/lxa_override.c
)
target_include_directories(test_paula PRIVATE
    ${UNITY_DIR}
    ${LXA_SRC_DIR}
    ${INCLUDE_DIR}
)
target_link_libraries(test_paula unity test_stubs m)
target_compile_definitions(test_paula PRIVATE
    UNIT_TESTING=1
    _GNU_SOURCE
)

add_test(NAME unit_paula COMMAND test_paula)

# === Clipboard Text Unit Tests ===
add_executable(test_ftxt
    test_ftxt.c
    ${LXA_SRC_DIR}/lxa_ftxt.c
)
target_include_directories(test_ftxt PRIVATE
    ${UNITY_DIR}
    ${LXA_SRC_DIR}
)
target_link_libraries(test_ftxt unity)
target_compile_definitions(test_ftxt PRIVATE
    UNIT_TESTING=1
)

add_test(NAME unit_ftxt COMMAND test_ftxt)

# === FPU and MMU of the CPU Core ===
add_executable(test_fpu
    test_fpu.c
    ${LXA_SRC_DIR}/m68kcpu.c
    ${LXA_SRC_DIR}/m68kops.c
    ${LXA_SRC_DIR}/m68kdasm.c
    ${LXA_SRC_DIR}/lxa_softfloat.c
)
target_include_directories(test_fpu PRIVATE
    ${UNITY_DIR}
    ${LXA_SRC_DIR}/softfloat3
    ${LXA_SRC_DIR}/softfloat3/source/68k
    ${LXA_SRC_DIR}/softfloat3/source/include
    ${LXA_SRC_DIR}
    ${INCLUDE_DIR}
)
target_link_libraries(test_fpu unity m)

add_test(NAME unit_fpu COMMAND test_fpu)

# === Look Files ===
# With the address and undefined behavior sanitizers: look.c reads files of the
# user's.  gcc's libraries for them are a package of their own; clang has its.
set(look_sources ${CMAKE_CURRENT_SOURCE_DIR}/test_look.c ${LXA_SRC_DIR}/look.c ${UNITY_SRCS})
set(look_sanitize -fsanitize=address,undefined -fno-sanitize-recover=all)
include(CheckCSourceCompiles)
set(CMAKE_REQUIRED_FLAGS "-fsanitize=address,undefined")
check_c_source_compiles("int main(void) { return 0; }" HAVE_SANITIZERS)
unset(CMAKE_REQUIRED_FLAGS)
find_program(SANITIZING_CLANG clang)
if(NOT HAVE_SANITIZERS AND SANITIZING_CLANG)
    add_custom_command(
        OUTPUT test_look
        COMMAND ${SANITIZING_CLANG} -g -O1 ${look_sanitize} -I${UNITY_DIR} -I${LXA_SRC_DIR} ${look_sources} -o test_look
        DEPENDS ${look_sources} ${LXA_SRC_DIR}/look.h ${ROM_SRC_DIR}/lxa_look.h
    )
    add_custom_target(test_look_sanitized ALL DEPENDS test_look)
    set(look_test ${CMAKE_CURRENT_BINARY_DIR}/test_look)
    set(look_target test_look_sanitized)
else()
    add_executable(test_look ${look_sources})
    target_include_directories(test_look PRIVATE ${UNITY_DIR} ${LXA_SRC_DIR})
    if(HAVE_SANITIZERS)
        target_compile_options(test_look PRIVATE ${look_sanitize})
        target_link_options(test_look PRIVATE ${look_sanitize})
    else()
        message(STATUS "no address sanitizer: unit_look runs without it")
    endif()
    set(look_test test_look)
    set(look_target test_look)
endif()
set(look_rom)
if(M68K_GCC)
    set(look_rom ${CMAKE_BINARY_DIR}/target/rom/lxa.rom)
endif()
add_test(NAME unit_look COMMAND ${look_test} ${PROJECT_ROOT}/src/look/default.look ${look_rom})

# === Custom target to run all unit tests ===
add_custom_target(test-unit
    COMMAND ${CMAKE_CTEST_COMMAND} --output-on-failure
    DEPENDS test_vfs test_config test_workbench_mode test_memory test_rootless_layout test_screen_view test_picture_budget test_break test_util test_paula test_ftxt test_fpu ${look_target}
    COMMENT "Running unit tests..."
)

# === Coverage targets ===
if(COVERAGE)
    find_program(LCOV lcov)
    find_program(GENHTML genhtml)
    
    if(LCOV AND GENHTML)
        add_custom_target(coverage
            COMMENT "Generating coverage report..."
            COMMAND ${LCOV} --capture --directory . --output-file coverage.info
            COMMAND ${LCOV} --remove coverage.info '/usr/*' '*/unity/*' --output-file coverage.info
            COMMAND ${GENHTML} coverage.info --output-directory coverage_report
            COMMAND echo "Coverage report generated in coverage_report/index.html"
            WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        )
        
        add_custom_target(coverage-clean
            COMMENT "Cleaning coverage data..."
            COMMAND find . -name "*.gcda" -delete
            COMMAND find . -name "*.gcno" -delete
            COMMAND rm -rf coverage.info coverage_report
            WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        )
    else()
        message(WARNING "lcov or genhtml not found - coverage reporting disabled")
    endif()
endif()

# Enable testing
enable_testing()
