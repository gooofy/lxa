# lxa's own functions of amiga.lib (README.md): the archive libalib.a, for every
# Amiga program of the build, and link_amiga(), which says how they are linked.

set(ALIB_DIR ${CMAKE_CURRENT_BINARY_DIR})
set(ALIB_LIBRARY ${ALIB_DIR}/libalib.a PARENT_SCOPE)
set(ALIB_OBJECTS)
foreach(src argarray.c argint.c argstring.c beginio.s hooks.s hotkey.c invertstring.c iorequests.c methods.s newlist.c
            pools.c ports.c random.c tasks.c timer.c tof.c tofserver.s waitbeam.c)
    get_filename_component(name ${src} NAME_WE)
    set(obj ${ALIB_DIR}/${name}.o)
    add_custom_command(
        OUTPUT ${obj}
        COMMAND ${M68K_PREFIX}/bin/m68k-amigaos-gcc -m68000 -O2 -Wall -Werror -c -o ${obj} ${CMAKE_CURRENT_SOURCE_DIR}/${src}
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${src}
        COMMENT "Building alib ${src}"
    )
    list(APPEND ALIB_OBJECTS ${obj})
endforeach()

add_custom_command(
    OUTPUT ${ALIB_DIR}/libalib.a
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/calls.py ${M68K_PREFIX} ${ALIB_DIR}/calls ${ALIB_DIR}/libalib.a ${ALIB_OBJECTS}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/calls.py ${ALIB_OBJECTS}
    COMMENT "Building libalib.a"
)
add_custom_target(alib DEPENDS ${ALIB_DIR}/libalib.a)

# link_amiga(<variable> <program> [nix20|nix13|newlib]): what a command that links
# <program> has behind its sources.  Left to itself the compiler adds its
# libamiga.a, a file of unknown terms (share/lxa/THIRD-PARTY.md), to every
# program; -nodefaultlibs keeps that away, and the libraries are named instead:
# those of the compiler's own specs, and libalib.a.  <program>.map goes into
# <build>/target/maps, where ctest alib_check looks for it.
function(link_amiga variable program libc)
    set(libs_nix20 -lnix20 -lnixmain -lnix -lstubs ${ALIB_LIBRARY})
    set(libs_nix13 -lnix13 -lnixmain -lnix -lstubs ${ALIB_LIBRARY})
    set(libs_newlib -lc -lstubs)
    file(RELATIVE_PATH map ${TARGET_BINARY_DIR} ${program}.map)
    set(map ${TARGET_BINARY_DIR}/maps/${map})
    get_filename_component(dir ${map} DIRECTORY)
    file(MAKE_DIRECTORY ${dir})
    set(${variable} -nodefaultlibs -Wl,--start-group ${libs_${libc}} -lgcc -Wl,--end-group -Wl,-Map,${map} PARENT_SCOPE)
endfunction()

# list_amiga(<name> <file>...): what a target makes, for ctest alib_check.  Programs
# that are left in an old build directory are not in any list.
function(list_amiga name)
    string(REPLACE ";" "\n" files "${ARGN}")
    file(WRITE ${TARGET_BINARY_DIR}/maps/${name}.list "${files}\n")
endfunction()
