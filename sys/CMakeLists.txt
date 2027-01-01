# CMakeLists.txt for lxa system commands (m68k-amigaos)
# This builds all the commands in sys/C, sys/System, sys/Rexxc and sys/Tools

# Only build if we have the cross-compiler
if(NOT M68K_GCC)
    return()
endif()

# Toolchain paths
if(NOT DEFINED M68K_PREFIX)
    set(M68K_PREFIX "/opt/amiga")
endif()
set(M68K_GCC_BIN "${M68K_PREFIX}/bin/m68k-amigaos-gcc")

# Common compiler flags for all commands
set(COMMAND_CFLAGS
    -march=68000
    -mcpu=68000
    -O2
    -Wall
    -I${M68K_PREFIX}/m68k-amigaos/include
    -I${M68K_PREFIX}/m68k-amigaos/sys-include
    -I${CMAKE_CURRENT_SOURCE_DIR}/../src/include
)

# Common linker flags; the libraries come from link_amiga() (src/alib)
set(COMMAND_LDFLAGS -mcrt=nix20)

# Create output directories
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/C)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/System)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Libs)

# === SYS:Libs Libraries ===
set(LIBS_CFLAGS
    ${COMMAND_CFLAGS}
    -fno-builtin
)

set(LIBS_LDFLAGS
    -shared
    -nostartfiles
)

set(LIBS_OUTPUTS)

# KEEPS_A4: the library calls hooks of the program that find the caller's A4, as
# on 3.1 (small data model; probe iffparse/hooka4): its code never uses A4.
# CPU020: compiled for the 68020 as the ROM is, for a library that calculates much
# (32-bit multiplications and divisions without a subroutine).
# DEVICE: a device, for DEVS: (Task S19).
function(add_disk_library target output_name)
    set(options KEEPS_A4 CPU020 DEVICE)
    set(oneValueArgs)
    set(multiValueArgs SOURCES HEADERS)
    cmake_parse_arguments(DISKLIB "${options}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})

    if(NOT DISKLIB_SOURCES)
        message(FATAL_ERROR "add_disk_library(${target}) requires SOURCES")
    endif()

    set(DISKLIB_CFLAGS)
    if(DISKLIB_KEEPS_A4)
        set(DISKLIB_CFLAGS -ffixed-a4)
    endif()
    if(DISKLIB_CPU020)
        list(APPEND DISKLIB_CFLAGS -march=68020 -mcpu=68020)
    endif()

    set(drawer Libs)
    if(DISKLIB_DEVICE)
        set(drawer Devs)
    endif()
    set(output "${CMAKE_CURRENT_BINARY_DIR}/${drawer}/${output_name}")
    # output_name may contain a subdirectory (gadgets/colorwheel.gadget)
    get_filename_component(output_subdir ${output_name} DIRECTORY)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${drawer}/${output_subdir}")
    list(APPEND DISKLIB_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/Libs/disklib_support.c)

    link_amiga(link ${output} newlib)
    add_custom_command(
        OUTPUT ${output}
        COMMAND ${M68K_GCC_BIN} ${LIBS_CFLAGS} ${DISKLIB_CFLAGS} ${LIBS_LDFLAGS} -o ${output} ${DISKLIB_SOURCES} ${link}
        DEPENDS ${DISKLIB_SOURCES} ${DISKLIB_HEADERS} ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/util.h
                ${CMAKE_CURRENT_SOURCE_DIR}/../src/include/emucalls.h
        COMMENT "Building ${drawer}/${output_name}"
    )

    set(LIBS_OUTPUTS ${LIBS_OUTPUTS} ${output} PARENT_SCOPE)

    install(FILES ${output}
        DESTINATION share/lxa/System/${drawer}/${output_subdir}
        PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE
    )
endfunction()

add_disk_library(rexxsyslib_disklib rexxsyslib.library
    SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/lxa_rexxsyslib.c
)

add_disk_library(amigaguide_disklib amigaguide.library
    SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/lxa_amigaguide.c
)

# Picasso96API.library (Phase 242): lxa's own implementation for the
# emulated uaegfx board; it only opens when RTG is enabled (lxa --rtg).
add_disk_library(p96_disklib Picasso96API.library
    SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/lxa_p96.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/lxa_rtglib.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/lxa_rtgreq.c
)

add_disk_library(cgx_disklib cybergraphics.library
    SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/lxa_cgx.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/lxa_rtglib.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/lxa_rtgreq.c
)

# Only AmigaOS's own libraries and devices, and those of a graphics board, are
# built here: no stub or copy of anybody else's (AGENTS.md §1).

add_disk_library(m68040_disklib 68040.library
    SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/lxa_68040.c
)

add_disk_library(version_disklib version.library
    SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/lxa_versionlib.c
)

add_disk_library(datatypes_disklib datatypes.library
    SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/lxa_datatypes.c
)

# Phase 281: libraries that AmigaOS 3.1 has in LIBS: too, not in its ROM
add_disk_library(asl_disklib asl.library KEEPS_A4
    SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/lxa_asl.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/lxa_aslfr.c
    HEADERS
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/lxa_aslfr.h
)

add_disk_library(commodities_disklib commodities.library
    SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/lxa_commodities.c
)

add_disk_library(iffparse_disklib iffparse.library KEEPS_A4
    SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/lxa_iffparse.c
)

add_disk_library(locale_disklib locale.library
    SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/lxa_locale.c
    HEADERS
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/lxa_localebase.h
)

add_disk_library(diskfont_disklib diskfont.library CPU020
    SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/lxa_diskfont.c
)

add_disk_library(mathieeesingtrans_disklib mathieeesingtrans.library
    SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/lxa_mathieeesingtrans.c
)

# Classes of datatypes.library (LIBS:datatypes/; 3.1 has them in
# SYS:Classes/DataTypes, which is part of its LIBS:)
foreach(datatype picture ilbm)
    add_disk_library(${datatype}_datatype_disklib datatypes/${datatype}.datatype
        SOURCES
            ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/gadgets/classlib.c
            ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/datatypes/${datatype}.c
        HEADERS
            ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/gadgets/classlib.h
            ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/datatypes/picture.h
    )
endforeach()

# AmigaOS 3.1 BOOPSI gadget classes (LIBS:gadgets/, lxa own code,
# see doc/gadget-classes.md)
add_disk_library(colorwheel_disklib gadgets/colorwheel.gadget
    SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/gadgets/classlib.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/gadgets/colorwheel.c
    HEADERS
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/gadgets/classlib.h
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/gadgets/colorwheel_math.h
)

add_disk_library(gradientslider_disklib gadgets/gradientslider.gadget
    SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/gadgets/classlib.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/gadgets/gradientslider.c
    HEADERS
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/gadgets/classlib.h
)

add_disk_library(tapedeck_disklib gadgets/tapedeck.gadget
    SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/gadgets/classlib.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/gadgets/tapedeck.c
    HEADERS
        ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/gadgets/classlib.h
)

# Devices that AmigaOS 3.1 has in DEVS:, not in its ROM; narrator.device was
# there until 2.0
foreach(device clipboard narrator parallel printer serial)
    add_disk_library(${device}_diskdev ${device}.device DEVICE
        SOURCES
            ${CMAKE_CURRENT_SOURCE_DIR}/../src/rom/lxa_dev_${device}.c
    )
endforeach()

# === SYS:C Commands ===
set(C_COMMANDS
    AddBuffers
    Assign
    Avail
    Break
    ChangeTaskPri
    Copy
    CPU
    Date
    Delete
    Dir
    DiskChange
    Eval
    Execute
    Filenote
    GetEnv
    IconX
    IPrefs
    Info
    Join
    List
    LoadResource
    Lock
    MakeDir
    MakeLink
    NewCLI
    NewShell
    Protect
    Relabel
    Rename
    RequestChoice
    RequestFile
    Resident
    Run
    Search
    Set
    SetDate
    SetEnv
    SetFont
    SetKeyboard
    SetPatch
    Sort
    Stack
    Status
    Type
    Unset
    UnSetEnv
    Version
    Wait
    Which
)

# The commands carry their AmigaOS names (List, MakeDir, ...); the sources
# are sys/C/<lower case name>.c.
set(NewCLI_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/C/newshell.c")
set(Run_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/C/run_background.h" "${CMAKE_SOURCE_DIR}/src/include/lxa_dostags.h")
set(Execute_INCLUDES "${CMAKE_SOURCE_DIR}/src/include/lxa_dostags.h")
set(Dir_INCLUDES ${Execute_INCLUDES})
set(Shell_INCLUDES ${Run_INCLUDES} "${CMAKE_SOURCE_DIR}/src/include/lxa_version.h")
foreach(cmd ${C_COMMANDS})
    string(TOLOWER ${cmd} cmd_lower)
    set(src "${CMAKE_CURRENT_SOURCE_DIR}/C/${cmd_lower}.c")
    set(output "${CMAKE_CURRENT_BINARY_DIR}/C/${cmd}")
    # earlier builds named the binaries in lower case
    if(NOT cmd STREQUAL cmd_lower AND EXISTS "${CMAKE_CURRENT_BINARY_DIR}/C/${cmd_lower}")
        file(REMOVE "${CMAKE_CURRENT_BINARY_DIR}/C/${cmd_lower}")
    endif()
    
    link_amiga(link ${output} nix20)
    add_custom_command(
        OUTPUT ${output}
        COMMAND ${M68K_GCC_BIN} ${COMMAND_CFLAGS} ${COMMAND_LDFLAGS} -o ${output} ${src} ${link}
        DEPENDS ${src} ${ALIB_LIBRARY} ${${cmd}_INCLUDES}
        COMMENT "Building C:${cmd}"
    )
    
    list(APPEND ALL_COMMANDS ${output})
    
    # Install to system template
    install(FILES ${output}
        DESTINATION share/lxa/System/C
        PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE
    )
endforeach()

# === SYS:System Commands ===
set(SYSTEM_COMMANDS
    Shell
    RexxMast
)

foreach(cmd ${SYSTEM_COMMANDS})
    set(src "${CMAKE_CURRENT_SOURCE_DIR}/System/${cmd}.c")
    set(output "${CMAKE_CURRENT_BINARY_DIR}/System/${cmd}")
    
    link_amiga(link ${output} nix20)
    add_custom_command(
        OUTPUT ${output}
        COMMAND ${M68K_GCC_BIN} ${COMMAND_CFLAGS} ${COMMAND_LDFLAGS} -o ${output} ${src} ${link}
        DEPENDS ${src} ${ALIB_LIBRARY} ${${cmd}_INCLUDES}
        COMMENT "Building System:${cmd}"
    )
    
    list(APPEND ALL_COMMANDS ${output})
    
    # Install to system template
    install(FILES ${output}
        DESTINATION share/lxa/System/System
        PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE
    )
endforeach()

# === ARexx (Phase 250) ===
# Regina (LGPL, src/regina, see src/regina/README.lxa) is the interpreter of
# SYS:System/ARexx; RexxMast starts one ARexx process per program.  The
# Regina objects are built with bebbo's bbb optimizer disabled (-fbbb=-)
# and for the 68000: both -m68020 and the bbb pass miscompile Regina.
set(REGINA_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../src/regina)
set(REGINA_OBJDIR ${CMAKE_CURRENT_BINARY_DIR}/regina)
file(MAKE_DIRECTORY ${REGINA_OBJDIR})
set(REGINA_CFLAGS -mcrt=nix20 -m68000 -O2 -fbbb=- -w -funsigned-char -std=gnu89
    -DHAVE_CONFIG_H -DNDEBUG -I${REGINA_DIR})
file(GLOB REGINA_HEADERS ${REGINA_DIR}/*.h ${CMAKE_CURRENT_SOURCE_DIR}/Rexxc/rexx_errtext.h)
set(REGINA_SOURCES
    arxfuncs builtin client cmath cmsfuncs convert dbgfuncs debug envir error
    expr extstack files funcs instore interp interprt lexsrc library macros
    memory misc mt_notmt options os2funcs os_other parsing rexxbif
    rexxext rexx rexxsaa shell signals stack strengs strmath tracing unxfuncs
    variable wrappers yaccsrc lxa_hooks)
set(REGINA_OBJECTS)
foreach(src ${REGINA_SOURCES})
    set(obj ${REGINA_OBJDIR}/${src}.o)
    set(extra)
    if(src STREQUAL "rexx")
        set(extra -DRXLIB)
    endif()
    add_custom_command(
        OUTPUT ${obj}
        # there, so that __FILE__ is the name alone, wherever lxa is built
        COMMAND ${M68K_GCC_BIN} ${REGINA_CFLAGS} ${extra} -c -o ${obj} ${src}.c
        WORKING_DIRECTORY ${REGINA_DIR}
        DEPENDS ${REGINA_DIR}/${src}.c ${REGINA_HEADERS}
        COMMENT "Building Regina ${src}.c"
    )
    list(APPEND REGINA_OBJECTS ${obj})
endforeach()

set(AREXX_OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/System/ARexx)
link_amiga(link ${AREXX_OUTPUT} nix20)
add_custom_command(
    OUTPUT ${AREXX_OUTPUT}
    COMMAND ${M68K_GCC_BIN} ${COMMAND_CFLAGS} -I${REGINA_DIR} ${COMMAND_LDFLAGS}
            -s -o ${AREXX_OUTPUT} ${CMAKE_CURRENT_SOURCE_DIR}/System/ARexx.c ${REGINA_OBJECTS} -lm ${link}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/System/ARexx.c ${ALIB_LIBRARY} ${REGINA_OBJECTS} ${REGINA_HEADERS}
            ${CMAKE_CURRENT_SOURCE_DIR}/Rexxc/rexx_common.h
    COMMENT "Building System:ARexx"
)
list(APPEND ALL_COMMANDS ${AREXX_OUTPUT})
install(FILES ${AREXX_OUTPUT}
    DESTINATION share/lxa/System/System
    PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE
)

# SYS:Rexxc - the ARexx commands (sources: sys/Rexxc/<lower case name>.c)
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Rexxc)
set(REXXC_COMMANDS RX RXC RXSET RXLIB HI TS TE TCO TCC WaitForPort)
foreach(cmd ${REXXC_COMMANDS})
    string(TOLOWER ${cmd} cmd_lower)
    set(src "${CMAKE_CURRENT_SOURCE_DIR}/Rexxc/${cmd_lower}.c")
    set(output "${CMAKE_CURRENT_BINARY_DIR}/Rexxc/${cmd}")
    link_amiga(link ${output} nix20)
    add_custom_command(
        OUTPUT ${output}
        COMMAND ${M68K_GCC_BIN} ${COMMAND_CFLAGS} ${COMMAND_LDFLAGS} -o ${output} ${src} ${link}
        DEPENDS ${src} ${ALIB_LIBRARY} ${CMAKE_CURRENT_SOURCE_DIR}/Rexxc/rexx_common.h
                ${CMAKE_CURRENT_SOURCE_DIR}/Rexxc/rexx_errtext.h
                ${CMAKE_CURRENT_SOURCE_DIR}/Rexxc/rexx_packet.h
        COMMENT "Building Rexxc:${cmd}"
    )
    list(APPEND ALL_COMMANDS ${output})
    install(FILES ${output}
        DESTINATION share/lxa/System/Rexxc
        PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE
    )
endforeach()

# SYS:Tools/SaveLook, which also runs on a real Amiga (doc/look.md).  It needs the
# prototypes of AmigaOS 3.x, but the startup code for 1.3: with that it can say on an
# older system that it needs 2.04.  GCC guesses that its inner loops are hardly ever run,
# and makes them small instead of fast; without guesses it is 5 % faster on a 68000.
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Tools)
set(SAVELOOK_SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/Tools/SaveLook.c)
set(SAVELOOK_OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/Tools/SaveLook)
set(SAVELOOK_OBJECT ${CMAKE_CURRENT_BINARY_DIR}/SaveLook.o)
link_amiga(link ${SAVELOOK_OUTPUT} nix13)
add_custom_command(
    OUTPUT ${SAVELOOK_OUTPUT}
    COMMAND ${M68K_GCC_BIN} ${COMMAND_CFLAGS} -fno-guess-branch-probability -mcrt=nix20 -c -o ${SAVELOOK_OBJECT} ${SAVELOOK_SOURCE}
    COMMAND ${M68K_GCC_BIN} -mcrt=nix13 -s -o ${SAVELOOK_OUTPUT} ${SAVELOOK_OBJECT} ${link}
    DEPENDS ${SAVELOOK_SOURCE} ${ALIB_LIBRARY}
    COMMENT "Building Tools:SaveLook"
)
list(APPEND ALL_COMMANDS ${SAVELOOK_OUTPUT})
install(FILES ${SAVELOOK_OUTPUT}
    DESTINATION share/lxa/System/Tools
    PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE
)

# Custom target to build all system commands
add_custom_target(lxa-sys ALL DEPENDS ${ALL_COMMANDS})
list_amiga(sys ${ALL_COMMANDS} ${LIBS_OUTPUTS})

# Add dependency to ensure commands are built
add_dependencies(lxa-sys lxa.rom alib)

if(LIBS_OUTPUTS)
    add_custom_target(lxa-libs ALL DEPENDS ${LIBS_OUTPUTS})
    add_dependencies(lxa-libs lxa.rom)
endif()
