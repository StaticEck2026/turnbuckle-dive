# The PlayStation build (docs/PS1.md): the game's C from the decompilation, compiled for the PS1's R3000 with the PC
# port's TARGET_PC code, the PS1 platform layer in src/psx, PSn00bSDK, and a disc image made from the player's ROM.
#
#   cmake --preset psx          (or: cmake -S . -B build/psx -DTD_PSX=ON --toolchain psx/toolchain.cmake)
#   cmake --build --preset psx  the program, build/psx/tdive.elf
#   cmake --build --preset psx --target psx_disc
#                               the disc, build/psx/disc/turnbuckle-dive.cue (.bin), from the ROM at TD_ROM
#
# The disc holds data made from the ROM, so it is built on the player's machine and never shared.
cmake_minimum_required(VERSION 3.25)
project(turnbuckle_dive_psx C)

get_filename_component(TD_PSX_DIR ${CMAKE_CURRENT_LIST_DIR} ABSOLUTE)
get_filename_component(TD_ROOT ${TD_PSX_DIR}/.. ABSOLUTE)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(TD_DECOMP_DIR "${TD_ROOT}/../source" CACHE PATH
    "Folder of the WCW/nWo Revenge decompilation (its port-groundwork branch), whose game C is compiled")
set(TD_ROM "${TD_DECOMP_DIR}/baserom.z64" CACHE FILEPATH "The ROM the disc is made from (WCW/nWo Revenge, USA)")
set(TD_PSN00BSDK_DIR "/opt/psn00bsdk" CACHE PATH "Where PSn00bSDK is installed (its lib/libpsn00b and bin)")
set(TD_COMPILER_RT_DIR "" CACHE PATH
    "compiler-rt/lib/builtins of an llvm-project checkout; empty: the files are downloaded (psx/compiler-rt-builtins.txt)")
get_filename_component(TD_DECOMP ${TD_DECOMP_DIR} ABSOLUTE)

if(NOT EXISTS ${TD_DECOMP}/include/port.h OR NOT EXISTS ${TD_DECOMP}/port/game_files.txt)
    message(FATAL_ERROR "No decompilation with the PC port's code in ${TD_DECOMP} (set TD_DECOMP_DIR; it needs the "
                        "port-groundwork branch)")
endif()
set(TD_PSN00B_INC ${TD_PSN00BSDK_DIR}/include/libpsn00b)
set(TD_PSN00B_LIB ${TD_PSN00BSDK_DIR}/lib/libpsn00b/release)
if(NOT EXISTS ${TD_PSN00B_INC}/psxgpu.h)
    message(FATAL_ERROR "No PSn00bSDK in ${TD_PSN00BSDK_DIR} (set TD_PSN00BSDK_DIR; docs/PS1.md, \"Building\")")
endif()

execute_process(COMMAND ${CMAKE_C_COMPILER} -print-file-name=include OUTPUT_VARIABLE TD_GCC_INCLUDE
                OUTPUT_STRIP_TRAILING_WHITESPACE)
execute_process(COMMAND ${CMAKE_C_COMPILER} -print-libgcc-file-name OUTPUT_VARIABLE TD_LIBGCC
                OUTPUT_STRIP_TRAILING_WHITESPACE)

# Everything runs on the R3000: no FPU (soft float), absolute addresses, no small-data section. No C library of the
# host: PSn00bSDK's headers, and GCC's own (stddef.h, stdarg.h), and a limits.h of ours. ("SHELL:" keeps each -isystem
# with its folder: CMake merges repeated options.)
set(TD_PSX_FLAGS -march=r3000 -mtune=r3000 -mabi=32 -msoft-float -mno-abicalls -fno-pic -G0 -ffreestanding -nostdinc
    "SHELL:-isystem ${TD_PSN00B_INC}" "SHELL:-isystem ${TD_GCC_INCLUDE}" "SHELL:-isystem ${TD_ROOT}/src/psx/include"
    -ffunction-sections -fdata-sections)
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_EXTENSIONS ON)

# --- The game's C ---------------------------------------------------------------------------------------------
# A copy of the decompilation's include/ and src/ with the PS1's changes (tools/psx/prepare_source.py and
# cmake/patches/source-psx), written when CMake configures; only changed files are rewritten.
set(TD_GAME_SRC ${CMAKE_BINARY_DIR}/game-src)
file(GLOB TD_PSX_PATCHES CONFIGURE_DEPENDS ${TD_ROOT}/cmake/patches/source-psx/*.patch)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${TD_ROOT}/tools/psx/prepare_source.py
             ${TD_DECOMP}/port/game_files.txt ${TD_DECOMP}/port/game_vars.tsv ${TD_PSX_PATCHES})
execute_process(COMMAND ${Python3_EXECUTABLE} ${TD_ROOT}/tools/psx/prepare_source.py ${TD_DECOMP} ${TD_GAME_SRC}
                        ${TD_ROOT}/cmake/patches/source-psx
                RESULT_VARIABLE TD_PREPARE_RESULT)
if(NOT TD_PREPARE_RESULT EQUAL 0)
    message(FATAL_ERROR "tools/psx/prepare_source.py failed")
endif()

file(STRINGS ${TD_DECOMP}/port/game_files.txt TD_GAME_FILES REGEX "^[^#].*\\.c$")
list(TRANSFORM TD_GAME_FILES PREPEND ${TD_GAME_SRC}/)
# An object library: every game file is linked, and --gc-sections drops what nothing uses. (From an archive the linker
# would take only the files something calls, and game_vars.ld names functions that only tables reach.)
add_library(td_psx_game OBJECT ${TD_GAME_FILES})
target_include_directories(td_psx_game PRIVATE ${TD_GAME_SRC}/include)
# The PC port's game flags (the main CMakeLists.txt, td_game_code), on a 32-bit machine; -Os keeps the code within RAM.
# PSX_SCENE_BLOCKS: the scene's scratch blocks a frame may take (cmake/patches/source-psx/0004), 0x200 on the N64.
target_compile_definitions(td_psx_game PRIVATE TARGET_PC TARGET_PSX NON_MATCHING AVOID_UB F3DEX_GBI_2
    PSX_SCENE_BLOCKS=0x200)
target_compile_options(td_psx_game PRIVATE ${TD_PSX_FLAGS} -Os -w -fno-strict-aliasing -fwrapv -fsigned-char
    -ffp-contract=off -fno-builtin-sinf -fno-builtin-cosf -ftrivial-auto-var-init=zero
    -Werror=implicit-function-declaration -Werror=int-conversion -Werror=pointer-to-int-cast
    -Werror=int-to-pointer-cast)

# --- Soft float -------------------------------------------------------------------------------------------------
# The R3000 has no FPU and the distributions' mipsel libgcc is built for one (and for MIPS32's clz and mul), so float
# and double arithmetic and 64-bit division come from compiler-rt's builtins, compiled here.
file(STRINGS ${TD_PSX_DIR}/compiler-rt-builtins.txt TD_RT_LINES REGEX "^[0-9a-f]")
set(TD_RT_COMMIT fac79e46e5aeda86f9d66e980ec212c716033205)
set(TD_RT_SOURCES)
if(TD_COMPILER_RT_DIR)
    set(TD_RT_DIR ${TD_COMPILER_RT_DIR})
else()
    set(TD_RT_DIR ${CMAKE_BINARY_DIR}/compiler-rt-builtins)
endif()
foreach(line IN LISTS TD_RT_LINES)
    string(REGEX MATCH "^([0-9a-f]+) +(.+)$" _ "${line}")
    set(hash ${CMAKE_MATCH_1})
    set(name ${CMAKE_MATCH_2})
    if(NOT TD_COMPILER_RT_DIR)
        set(have_hash "")
        if(EXISTS ${TD_RT_DIR}/${name})
            file(SHA256 ${TD_RT_DIR}/${name} have_hash)
        endif()
        if(NOT have_hash STREQUAL hash)
            file(DOWNLOAD
                 https://raw.githubusercontent.com/llvm/llvm-project/${TD_RT_COMMIT}/compiler-rt/lib/builtins/${name}
                 ${TD_RT_DIR}/${name} EXPECTED_HASH SHA256=${hash} STATUS dl)
            list(GET dl 0 dl_code)
            if(NOT dl_code EQUAL 0)
                message(FATAL_ERROR "Downloading compiler-rt's ${name} failed: ${dl} (or set TD_COMPILER_RT_DIR)")
            endif()
        endif()
    endif()
    if(name MATCHES "\\.c$")
        list(APPEND TD_RT_SOURCES ${TD_RT_DIR}/${name})
    endif()
endforeach()
add_library(td_psx_softfp STATIC ${TD_RT_SOURCES})
target_compile_options(td_psx_softfp PRIVATE ${TD_PSX_FLAGS} -O2 -w)
# src/psx/fastfloat.c is __mulsf3 and __addsf3 for the common cases; compiler-rt's own take the rest under these names.
set_source_files_properties(${TD_RT_DIR}/mulsf3.c PROPERTIES COMPILE_DEFINITIONS __mulsf3=psx_slow_mulsf3)
set_source_files_properties(${TD_RT_DIR}/addsf3.c PROPERTIES COMPILE_DEFINITIONS __addsf3=psx_slow_addsf3)

# --- The port and the program -----------------------------------------------------------------------------------
# The game's variables at their N64 addresses, the framebuffers' names and the functions' old names, for the linker.
add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/game_vars.ld
                   COMMAND ${Python3_EXECUTABLE} ${TD_ROOT}/tools/psx/game_vars_psx.py ld
                           ${TD_DECOMP}/port/game_vars.tsv ${CMAKE_BINARY_DIR}/game_vars.ld
                   DEPENDS ${TD_ROOT}/tools/psx/game_vars_psx.py ${TD_DECOMP}/port/game_vars.tsv
                   COMMENT "The game's variables for the PS1's linker")
add_custom_target(td_psx_game_vars DEPENDS ${CMAKE_BINARY_DIR}/game_vars.ld)

add_executable(tdive.elf
    ${TD_ROOT}/src/psx/main.c
    ${TD_ROOT}/src/psx/platform.c
    ${TD_ROOT}/src/psx/sdk.c
    ${TD_ROOT}/src/psx/gfx.c
    ${TD_ROOT}/src/psx/gfx_dl.c
    ${TD_ROOT}/src/psx/texstore.c
    ${TD_ROOT}/src/psx/fastfloat.c
    ${TD_ROOT}/src/psx/memfast.c)
set_source_files_properties(${TD_ROOT}/src/psx/memfast.c PROPERTIES COMPILE_OPTIONS -fno-tree-loop-distribute-patterns)
add_dependencies(tdive.elf td_psx_game_vars)
target_compile_options(tdive.elf PRIVATE ${TD_PSX_FLAGS} -O2 -g -Wall -Wextra)
option(TD_PSX_INFO "Show the developer's frame, heap and renderer figures over the picture" OFF)
if(TD_PSX_INFO)
    target_compile_definitions(tdive.elf PRIVATE PSX_SHOW_INFO)
endif()
# TD_PSX_LOG_LOADS: the program names every resource it loads on the TTY, for tools/psx/load_order.py, which writes the
# order that tools/psx/make_assets.py lays the disc's archive out in.
option(TD_PSX_LOG_LOADS "Log every resource load on the TTY (for tools/psx/load_order.py)" OFF)
if(TD_PSX_LOG_LOADS)
    target_compile_definitions(tdive.elf PRIVATE PSX_LOG_LOADS)
endif()
target_link_options(tdive.elf PRIVATE -nostdlib -static -G0 -Wl,--wrap=memcpy -Wl,-n -Wl,--gc-sections -Wl,--no-warn-mismatch
    -Wl,-Map=${CMAKE_BINARY_DIR}/tdive.map -L${CMAKE_BINARY_DIR} -T ${TD_ROOT}/src/psx/psx.ld)
set_property(TARGET tdive.elf APPEND PROPERTY LINK_DEPENDS ${TD_ROOT}/src/psx/psx.ld ${CMAKE_BINARY_DIR}/game_vars.ld)
target_sources(tdive.elf PRIVATE $<TARGET_OBJECTS:td_psx_game>)
target_link_libraries(tdive.elf PRIVATE -Wl,--start-group td_psx_softfp
    ${TD_PSN00B_LIB}/libpsxgpu_exe_nogprel.a ${TD_PSN00B_LIB}/libpsxgte_exe_nogprel.a
    ${TD_PSN00B_LIB}/libpsxcd_exe_nogprel.a ${TD_PSN00B_LIB}/libpsxspu_exe_nogprel.a
    ${TD_PSN00B_LIB}/libpsxetc_exe_nogprel.a ${TD_PSN00B_LIB}/libpsxapi_exe_nogprel.a
    ${TD_PSN00B_LIB}/libc_exe_nogprel.a ${TD_LIBGCC} -Wl,--end-group)

# --- The disc ---------------------------------------------------------------------------------------------------
# Made from the player's ROM: the data images, the PS-EXE, SYSTEM.CNF and the asset archive (tools/psx/make_assets.py), by mkpsxiso.
add_custom_target(psx_disc
    COMMAND ${Python3_EXECUTABLE} ${TD_ROOT}/tools/psx/make_disc.py --rom ${TD_ROM} --elf $<TARGET_FILE:tdive.elf>
            --map ${TD_DECOMP}/port/game_vars.tsv --out ${CMAKE_BINARY_DIR}/disc --sdk ${TD_PSN00BSDK_DIR}
            --nm ${CMAKE_NM}
    DEPENDS tdive.elf ${TD_ROOT}/tools/psx/make_disc.py ${TD_ROOT}/tools/psx/make_assets.py
            ${TD_ROOT}/tools/res_digest.py
    COMMENT "The disc image, from ${TD_ROM}"
    VERBATIM)
