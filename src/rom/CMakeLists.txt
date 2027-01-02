# CMakeLists.txt for lxa.rom (m68k-amigaos)
# This builds the Amiga Kickstart ROM replacement

# Only build if we have the cross-compiler
if(NOT M68K_GCC)
    return()
endif()

# Toolchain paths
if(NOT DEFINED M68K_PREFIX)
    set(M68K_PREFIX "/opt/amiga")
endif()
set(M68K_AS "${M68K_PREFIX}/bin/m68k-amigaos-as")
set(M68K_LD "${M68K_PREFIX}/bin/m68k-amigaos-ld")
set(M68K_OBJCOPY "${M68K_PREFIX}/bin/m68k-amigaos-objcopy")
set(M68K_OBJDUMP "${M68K_PREFIX}/bin/m68k-amigaos-objdump")

# Compiler flags for ROM
# The ROM only ever runs on lxa's own CPU core (68030, 68040 from Phase 240),
# so it is compiled for 68020+: 32-bit MULS/DIVS instead of libgcc calls.
# This matters on the deterministic clock, where every emulated cycle is time.
set(ROM_CFLAGS
    -march=68020
    -mcpu=68020
    -O2
    -g
    -Wall
    -Werror
    -fno-builtin
    -mcrt=nix20
    -I${CMAKE_SOURCE_DIR}/src/include
)

# Assembler flags
set(ROM_ASFLAGS
    -march=68000
    -mcpu=68000
    -I${M68K_PREFIX}/m68k-amigaos/ndk-include
)

# Source files
set(ROM_C_SOURCES
    exec.c
    lxa_dos.c
    lxa_utility.c
    lxa_mathffp.c
    lxa_mathtrans.c
    lxa_mathieeedoubbas.c
    lxa_mathieeedoubtrans.c
    lxa_mathieeesingbas.c
    lxa_dev_input.c
    lxa_graphics.c
    lxa_intuition.c
    lxa_images.c
    lxa_layers.c
    lxa_locks.c
    lxa_expansion.c
    lxa_icon.c
    lxa_keymap.c
    lxa_translator.c
    lxa_gadtools.c
    lxa_workbench.c
    lxa_dev_console.c
    lxa_dev_timer.c
    lxa_dev_audio.c
    lxa_dev_gameport.c
    lxa_dev_keyboard.c
    lxa_dev_ramdrive.c
    lxa_dev_scsi.c
    lxa_dev_trackdisk.c
    util.c
    amath.c
    # BCPL program support (Phases 239, 245); gcc preprocesses the .S
    bcpl/bcpl_globals.c
    bcpl/bcpl_cli.c
    bcpl/bcpl_entry.S
)

set(ROM_HEADERS
    ${CMAKE_CURRENT_SOURCE_DIR}/bcpl/lxa_bcpl.h
    ${CMAKE_CURRENT_SOURCE_DIR}/lxa_layers.h
    ${CMAKE_CURRENT_SOURCE_DIR}/lxa_localebase.h
    ${CMAKE_CURRENT_SOURCE_DIR}/lxa_locks.h
    ${CMAKE_CURRENT_SOURCE_DIR}/lxa_images.h
    ${CMAKE_CURRENT_SOURCE_DIR}/lxa_look.h
    ${CMAKE_CURRENT_SOURCE_DIR}/util.h
    ${CMAKE_CURRENT_SOURCE_DIR}/../include/emucalls.h
)

set(ROM_ASM_SOURCES
    romhdr.s
    exceptions.s
    vec03.s
)

# Object files - ASM first (romhdr.o and exceptions.o must come first!)
set(ROM_OBJECTS)

# Assemble ASM sources FIRST (order matters for ROM header)
foreach(src ${ROM_ASM_SOURCES})
    get_filename_component(name ${src} NAME_WE)
    set(obj "${CMAKE_CURRENT_BINARY_DIR}/${name}.o")
    add_custom_command(
        OUTPUT ${obj}
        COMMAND ${M68K_AS} ${ROM_ASFLAGS} -o ${obj} ${CMAKE_CURRENT_SOURCE_DIR}/${src}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${src}
        COMMENT "Assembling ${src}"
    )
    list(APPEND ROM_OBJECTS ${obj})
endforeach()

# Sources compiled with -Os instead of -O2, for toolchains whose -O2 output
# does not fit the 512 kB ROM region.  Empty by default.
set(LXA_ROM_OS_SOURCES "" CACHE STRING "ROM C sources to compile with -Os (semicolon-separated)")

# Compile C sources
foreach(src ${ROM_C_SOURCES})
    get_filename_component(name ${src} NAME_WE)
    set(obj "${CMAKE_CURRENT_BINARY_DIR}/${name}.o")
    set(src_cflags ${ROM_CFLAGS})
    if(src IN_LIST LXA_ROM_OS_SOURCES)
        list(APPEND src_cflags -Os)   # last -O option wins
    endif()
    add_custom_command(
        OUTPUT ${obj}
        COMMAND ${M68K_GCC} -c ${src_cflags} "-DLXA_SOURCE=\"src/rom/${src}\"" -o ${obj} ${CMAKE_CURRENT_SOURCE_DIR}/${src}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${src} ${ROM_HEADERS}
        COMMENT "Compiling ${src}"
        VERBATIM
    )
    list(APPEND ROM_OBJECTS ${obj})
endforeach()

# The artwork: src/look/default.look, packed into the area g_look (lxa_look.h)
set(LOOK_FILE ${CMAKE_SOURCE_DIR}/src/look/default.look)
file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/lxa_look.h LXA_LOOK_SIZE REGEX "^#define LXA_LOOK_SIZE [0-9]+$")
string(REGEX MATCH "[0-9]+$" LXA_LOOK_SIZE "${LXA_LOOK_SIZE}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/lxa_look.h)
add_executable(mklook ${CMAKE_SOURCE_DIR}/src/look/mklook.c ${CMAKE_SOURCE_DIR}/src/lxa/look.c)
target_include_directories(mklook PRIVATE ${CMAKE_SOURCE_DIR}/src/lxa)
target_compile_options(mklook PRIVATE -Wall -Werror)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/look.s
"    .text
    .balign 4
    .globl  _g_look
_g_look:
    .incbin \"look.bin\"
    .balign 4
")
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/look.o
    COMMAND mklook ${LOOK_FILE} ${CMAKE_CURRENT_BINARY_DIR}/look.bin ${LXA_LOOK_SIZE}
    COMMAND ${M68K_AS} ${ROM_ASFLAGS} -I${CMAKE_CURRENT_BINARY_DIR} -o ${CMAKE_CURRENT_BINARY_DIR}/look.o
            ${CMAKE_CURRENT_BINARY_DIR}/look.s
    DEPENDS mklook ${LOOK_FILE} ${CMAKE_CURRENT_SOURCE_DIR}/lxa_look.h
    COMMENT "Packing default.look"
)
list(APPEND ROM_OBJECTS ${CMAKE_CURRENT_BINARY_DIR}/look.o)

# Link the ROM hunk.  With names relative to this directory: lxa reads the map when it
# starts, so it is installed, and the paths of this computer are nobody's business.
# ("./", because lxa takes a name behind an address for a symbol.)
set(ROM_HUNK "${CMAKE_CURRENT_BINARY_DIR}/lxa.rom.hunk")
set(ROM_BIN "${CMAKE_CURRENT_BINARY_DIR}/lxa.rom.bin")
set(ROM_FILE "${CMAKE_CURRENT_BINARY_DIR}/lxa.rom")

set(ROM_LINK_OBJECTS)
foreach(obj ${ROM_OBJECTS})
    get_filename_component(name ${obj} NAME)
    list(APPEND ROM_LINK_OBJECTS ./${name})
endforeach()

# Linker script
set(LINKER_SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/rom.ld")

add_custom_command(
    OUTPUT ${ROM_HUNK}
    COMMAND ${M68K_LD} -T ${LINKER_SCRIPT} -o lxa.rom.hunk -Map lxa.rom.map ${ROM_LINK_OBJECTS}
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    DEPENDS ${ROM_OBJECTS} ${LINKER_SCRIPT}
    COMMENT "Linking ROM hunk"
)

# Convert to binary
add_custom_command(
    OUTPUT ${ROM_BIN}
    COMMAND ${M68K_OBJCOPY} -O binary --only-section=.text ${ROM_HUNK} ${ROM_BIN}
    DEPENDS ${ROM_HUNK}
    COMMENT "Converting ROM to binary"
)

# Build final ROM - pad the binary to 512KB
# The lxa emulator loads raw binary ROM data and expects exactly ROM_SIZE bytes
set(ROM_SIZE_BYTES 524288)  # 512 * 1024
add_custom_command(
    OUTPUT ${ROM_FILE}
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/romfinish.py ${ROM_BIN} ${ROM_FILE} ${ROM_SIZE_BYTES}
    DEPENDS ${ROM_BIN} ${CMAKE_CURRENT_SOURCE_DIR}/romfinish.py
    COMMENT "Creating 512KB ROM image"
)

# Custom target to build the ROM
add_custom_target(lxa.rom ALL DEPENDS ${ROM_FILE})

# Print the free ROM bytes at every build (ctest rom_room_check fails when
# they run low)
add_custom_target(rom-room ALL
    COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/rom_room.py ${ROM_BIN} --size ${ROM_SIZE_BYTES}
    VERBATIM
)
add_dependencies(rom-room lxa.rom)

# Install the ROM
install(FILES ${ROM_FILE} ${ROM_FILE}.map
    DESTINATION share/lxa
)

# Disassembly target
add_custom_target(rom-disasm
    COMMAND ${M68K_OBJDUMP} -s -d -x ${ROM_HUNK}
    DEPENDS ${ROM_HUNK}
    COMMENT "Disassembling ROM"
)
