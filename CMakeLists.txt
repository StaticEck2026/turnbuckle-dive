cmake_minimum_required(VERSION 3.25)

# The PlayStation build (the "psx" preset) is a project of its own, for another CPU: psx/CMakeLists.txt.
option(TD_PSX "Build the PlayStation port instead of the PC one (docs/PS1.md); needs psx/toolchain.cmake" OFF)
if(TD_PSX)
    include(${CMAKE_CURRENT_LIST_DIR}/psx/CMakeLists.txt)
    return()
endif()

project(turnbuckle-dive
    VERSION 0.2.3
    DESCRIPTION "PC port of WCW/nWo Revenge built on LibUltraShip"
    LANGUAGES C CXX)

option(TD_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(TD_ORDER_CHECK "Build the game files with the byte-order check (src/dev/order_check.c; GCC on Linux)" OFF)
if(TD_ORDER_CHECK)
    # The port's byte-order conversions tell the check what they convert (src/dev/order_check.h).
    add_compile_definitions(TD_ORDER_CHECK)
endif()
option(TD_GAME_TRACE "Build the game files with the game trace (src/dev/game_trace.c; GCC or Clang on Linux)" OFF)
if(TD_GAME_TRACE)
    # The developer boot writes the trace before it ends the program (src/dev/dev_boot.c).
    add_compile_definitions(TD_GAME_TRACE)
endif()
option(TD_BUILD_HELLO
    "Build the programs that open a LibUltraShip window: hello and, with game code, the viewer (needs lib/libultraship)"
    ON)
# The game's own C comes from the decompilation and is compiled in place from its folder; this repository keeps no copy
# of it (docs/game-code/how-the-port-runs-the-game.md). By default the decompilation is the folder "source" next to this
# repository's folder.
set(TD_DECOMP_DIR "${PROJECT_SOURCE_DIR}/../source" CACHE PATH
    "Folder of the WCW/nWo Revenge decompilation, whose game C is compiled in place")

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# On Windows, LibUltraShip and the libraries vcpkg builds for it use the static C runtime, and MSVC refuses to link
# code built for different runtimes, so every target here uses it too.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# MSVC is also set for clang-cl, which reports itself as Clang but takes MSVC-style options.
# -fno-sanitize-recover=undefined: undefined behaviour stops the program at its first report, as a memory error does.
# By default UndefinedBehaviorSanitizer prints its report and lets the program run on, and end with exit code 0.
if(TD_SANITIZE AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang" AND NOT MSVC)
    add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

# Our own port code is compiled strictly: C17 and C++20 without compiler extensions, with warnings on. Third-party
# code (LibUltraShip, SDL) keeps its own settings, and the game C from the decompilation gets its own (td_game_code,
# below), because it was written for KMC GCC 2.7.2.
function(td_strict target)
    set_target_properties(${target} PROPERTIES
        C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
        CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
    if(MSVC)
        # clang-cl reads -Wall as -Weverything, so it gets /W4 like cl. Calling an undeclared function is an error.
        # _CRT_SECURE_NO_WARNINGS: MSVC warns about standard C functions such as fopen and getenv and suggests its
        # own fopen_s family instead, which other systems do not have.
        target_compile_options(${target} PRIVATE /W4)
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
        if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
            target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:C>:-Werror=implicit-function-declaration>)
        else()
            target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:C>:/we4013>)
        endif()
    elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic
            $<$<COMPILE_LANGUAGE:C>:-Werror=implicit-function-declaration>)
    endif()
endfunction()

# The settings for the game's C. It was written for KMC GCC 2.7.2 on the N64; these settings make GCC and Clang read it
# the same way for a 64-bit PC, and stop the build on code that would cut a 64-bit pointer down to 32 bits. The build
# type's own options still apply, so a Debug build keeps its debug information (-g) and no optimisation, and the game's
# C can be stepped through in a debugger. Every game file gets its settings from this one function.
#
# On Windows the compiler is clang-cl: Clang with Visual Studio's options, libraries and linker. It takes Clang's own
# options when each has "/clang:" before it, so the game's C gets exactly the same settings as on Linux and is read the
# same way. The one difference is that a long is 32 bits on Windows; the checks below on pointers cut down to 32 bits
# stop the build wherever that would matter.
function(td_game_code target)
    # C17 with GNU extensions (-std=gnu17): the game's C uses GCC extensions, and old-style "()" declarations, which the
    # newer C23 rejects. CMake would give clang-cl the standard without the extensions, so it gets the option itself.
    if(MSVC)
        target_compile_options(${target} PRIVATE /clang:-std=gnu17)
    else()
        set_target_properties(${target} PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS ON)
    endif()
    # The game's headers: common.h, and port.h, which common.h includes at its end.
    target_include_directories(${target} PRIVATE ${TD_DECOMP}/include)
    target_compile_definitions(${target} PRIVATE
        # Selects the PC version wherever a game file or port.h has one (#ifdef TARGET_PC).
        TARGET_PC
        # Selects the C versions of the functions that the N64 build takes from hand-written assembly.
        NON_MATCHING
        # Selects, where a file has one, a version of the code without the undefined behaviour that the original keeps
        # in order to match the ROM.
        AVOID_UB
        # The display-list format the game uses (F3DEX2), the one LibUltraShip is built for too.
        F3DEX_GBI_2)
    set(options
        # The game reads the same memory through pointers of different types; this stops the compiler from assuming
        # that such reads and writes never touch the same bytes.
        -fno-strict-aliasing
        # A signed integer that overflows wraps around, as on the N64's CPU, instead of being undefined behaviour.
        -fwrapv
        # Plain char is signed, as on the N64 (on ARM Linux it would be unsigned).
        -fsigned-char
        # No fused multiply-add: the N64 rounds a*b before it adds c, and rounding once instead of twice can change a
        # float result.
        -ffp-contract=off
        # The game has its own sinf and cosf, which port.h renames n64_sinf and n64_cosf so that they give the N64's
        # results; as a second guard, the compiler must not compute sinf or cosf itself.
        -fno-builtin-sinf -fno-builtin-cosf
        # Every local variable starts as zero. A few game functions read a local before they set it (clang's
        # -Wsometimes-uninitialized names 7 in the developer program), and the N64 then reads whatever its stack held;
        # with zeros the PC gives the same result on every run, so two runs of a match can be compared.
        -ftrivial-auto-var-init=zero
        # A call to a function that has no declaration: the compiler would take its result as a 32-bit int, which cuts
        # a returned 64-bit pointer in half.
        -Werror=implicit-function-declaration
        # A pointer stored in an integer, or an integer in a pointer, without a cast.
        -Werror=int-conversion
        # A pointer cast to a smaller integer, or such an integer cast to a pointer: on the N64 both are 32 bits, on a
        # 64-bit PC the pointer would lose its upper half.
        -Werror=pointer-to-int-cast -Werror=int-to-pointer-cast)
    if(MSVC)
        list(TRANSFORM options PREPEND /clang:)
    endif()
    target_compile_options(${target} PRIVATE ${options})
    # Clang (and clang-cl) only: src/game_extern.h before each file, so that Clang assumes no alignment for the game's
    # variables beyond what their N64 addresses give (that file says why).
    if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
        if(MSVC)
            target_compile_options(${target} PRIVATE "/FI${PROJECT_SOURCE_DIR}/src/game_extern.h")
        else()
            target_compile_options(${target} PRIVATE -include ${PROJECT_SOURCE_DIR}/src/game_extern.h)
        endif()
    endif()
    # In a Debug build, the debug information also holds the game's macros, so a debugger knows names such as
    # WR_FLAG_LEGAL (in VS Code's Watch, D_800F9D10[0].flags & WR_FLAG_LEGAL). Visual Studio's debug information has
    # no macros.
    if(NOT MSVC)
        target_compile_options(${target} PRIVATE $<$<CONFIG:Debug>:-g3>)
    endif()
    if(TD_SANITIZE)
        # The game reaches many variables through a label and an offset past it (a joint array that starts at a
        # one-float label, a record's field label plus a stride), and on PC those labels sit at their N64 offsets
        # inside one block per N64 section (docs/game-code/how-the-port-runs-the-game.md, "The game's variables"), so
        # the bytes are there. UndefinedBehaviorSanitizer's object-size check knows only the label's declared type and
        # would stop each such read. Its array-bounds check is left out for the same kind of reason: the N64 code reads
        # one past a row into the next row (func_8000C1B8's s4[v][2] of an s16[2] row) and takes &D_800F9D10[-1] for "no
        # wrestler" (id -1), where the bytes are there or are never read. AddressSanitizer still stops a read or write
        # past the end of a block or of a variable stored apart, which is what would go wrong if they were not.
        target_compile_options(${target} PRIVATE -fno-sanitize=object-size,bounds)
    endif()
    if(TD_ORDER_CHECK)
        # GCC's thread sanitizer puts a call before each read and write of memory, which src/dev/order_check.c
        # provides in place of the sanitizer's own library (that file says what it checks).
        target_compile_options(${target} PRIVATE -fsanitize=thread)
    endif()
    if(TD_GAME_TRACE)
        # GCC and Clang put a call at the start of every function, which src/dev/game_trace.c provides: it notes which
        # of the game's functions run in which frames (docs/TESTING.md, "The game trace").
        target_compile_options(${target} PRIVATE -finstrument-functions)
    endif()
endfunction()

# The warnings that game-settings files of our own (src/dev/dev_records.c, the viewer's viewer_game.c) are held to, as
# the port's other code is: -Wall -Wextra, or on clang-cl /W4, since clang-cl reads -Wall as every warning there is.
if(MSVC)
    set(TD_GAME_WARNINGS /W4)
else()
    set(TD_GAME_WARNINGS -Wall -Wextra)
endif()

# Game code is built when the decompilation is there, with the game's PC code, and the compiler is GCC or Clang, whose
# options and extensions the game's C needs (on Windows, clang-cl). Otherwise the build leaves it out and turnbuckle-dive
# only checks the ROM: on CI's checks of each commit, which have no copy of the decompilation, and with Visual Studio's
# own compiler, cl. Configure prints which case it is.
# TD_DECOMP is TD_DECOMP_DIR written without "..", which is how debuggers and editors show the game's files.
cmake_path(SET TD_DECOMP NORMALIZE "${TD_DECOMP_DIR}")
# Python 3 writes the C of the game's variables (tools/game_vars.py) and lists the developer program's files.
find_package(Python3 COMPONENTS Interpreter)
set(TD_GAME_CODE OFF)
if(MSVC AND NOT CMAKE_C_COMPILER_ID STREQUAL "Clang")
    message(STATUS "Game code: not built (the game's C needs GCC or Clang, and this is Visual Studio's own compiler, "
                   "cl; the preset windows-clang-relwithdebinfo uses its clang-cl)")
elseif(NOT CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    message(STATUS
        "Game code: not built (the game's C needs GCC or Clang, and this compiler is ${CMAKE_C_COMPILER_ID})")
elseif(NOT EXISTS ${TD_DECOMP}/include/common.h)
    message(STATUS "Game code: not built (no decompilation in ${TD_DECOMP}; set TD_DECOMP_DIR to its folder)")
elseif(NOT EXISTS ${TD_DECOMP}/include/port.h)
    # include/port.h starts the game's PC code (the decompilation's docs/port.md). A branch of the decompilation
    # without it has none of that code, and its game files would stop the build here with errors.
    message(STATUS "Game code: not built (${TD_DECOMP} has no include/port.h, the start of the game's PC code: "
                   "check out the decompilation's port-groundwork branch)")
elseif(NOT EXISTS ${TD_DECOMP}/port/game_vars.tsv)
    # port/game_vars.tsv says where each game variable goes on PC (docs/game-code/how-the-port-runs-the-game.md, "The
    # game's variables").
    message(STATUS "Game code: not built (${TD_DECOMP} has no port/game_vars.tsv, the map of the game's variables: "
                   "update the decompilation's port-groundwork branch)")
elseif(NOT Python3_FOUND)
    message(STATUS "Game code: not built (no Python 3, which writes the C of the game's variables)")
else()
    set(TD_GAME_CODE ON)
    message(STATUS "Game code: compiled from ${TD_DECOMP}")
endif()

# Our port code, linked into the program and the tests. Besides the ROM check, it holds what the game's C calls in the
# port: port.h's functions (src/port.c, the handle table in src/slots.c, port_rom_read in src/rom.c, and the game's heap
# on PC in src/game_heap.c), with the edited move profiles that port_res_loaded applies (src/move_set.c). All of it is
# built even without game code, so CI compiles it with both of its compilers.
add_library(td_core STATIC
    src/rom.c
    src/sha1.c
    src/port.c
    src/slots.c
    src/res_convert.c
    src/move_set.c
    src/game_heap.c
    src/audio/music.c
    src/audio/sound.c
    src/audio/sound_bank.c
    src/audio/sound_dump.c
    src/audio/sound_replay.c
    src/audio/synth.c
    src/audio/vadpcm.c)
target_include_directories(td_core PUBLIC src)
td_strict(td_core)
# The handle table's lock (src/slots.c): a pthread mutex, which on Linux and macOS needs the system's thread library
# (Threads::Threads adds it where it is separate, and nothing where it is not, as on Windows).
find_package(Threads REQUIRED)
target_link_libraries(td_core PUBLIC Threads::Threads)
# The synthesizer and the music player call the C maths functions (sinf, powf...), which on Linux are in their own
# library, libm; MSVC has them in its C library.
if(NOT MSVC)
    target_link_libraries(td_core PUBLIC m)
endif()
if(TD_ORDER_CHECK)
    # The byte-order check's calls, in every program (all of them link td_core, whose conversions call the check), and
    # the C library's copies passed through it, so that copied bytes keep what the check knows of them.
    add_library(td_order_check STATIC src/dev/order_check.c)
    td_strict(td_order_check)
    target_link_libraries(td_core INTERFACE "$<LINK_LIBRARY:WHOLE_ARCHIVE,td_order_check>")
    target_link_options(td_core INTERFACE -Wl,--wrap=memcpy -Wl,--wrap=memmove -Wl,--wrap=memset)
endif()
if(TD_GAME_TRACE)
    # The game trace's calls, in every program (all of them link td_core); the game's files call them.
    add_library(td_game_trace STATIC src/dev/game_trace.c)
    td_strict(td_game_trace)
    target_link_libraries(td_core INTERFACE "$<LINK_LIBRARY:WHOLE_ARCHIVE,td_game_trace>")
endif()
# Visual Studio's compiler (cl, not clang-cl): src/slots.c relies on volatile loads and stores being ordered as its
# /volatile:ms option says, which is the default only on x86 and x64 (the file explains why).
set_source_files_properties(src/slots.c PROPERTIES COMPILE_OPTIONS "$<$<C_COMPILER_ID:MSVC>:/volatile:ms>")
# The decompilation's folder also holds the user's ROM, as baserom.z64, because the decompilation's own build needs it
# there. TD_DECOMP_ROM lets the program and the tests find it there without being given a path (rom_find in src/rom.c).
target_compile_definitions(td_core PRIVATE TD_DECOMP_ROM="${TD_DECOMP}/baserom.z64")

if(TD_GAME_CODE)
    # The game's variables (docs/game-code/how-the-port-runs-the-game.md, "The game's variables"). tools/game_vars.py
    # turns the decompilation's map of them, port/game_vars.tsv, into C in the build folder: game_vars.c defines every
    # variable the game files use, game_vars_link.txt holds the linker options that give some functions their old names
    # as well, and game_functions.c lists the functions that the game's address tables hold (td_game_functions, below).
    # CMake runs it now, while it configures, and again whenever the map or the tool changes. td_game_vars: that C and
    # src/game_vars.c, which fills the variables from the ROM.
    set(TD_VARS_C ${CMAKE_BINARY_DIR}/game_vars.c)
    set(TD_VARS_LINK ${CMAKE_BINARY_DIR}/game_vars_link.txt)
    set(TD_FUNCTIONS_C ${CMAKE_BINARY_DIR}/game_functions.c)
    execute_process(
        COMMAND ${Python3_EXECUTABLE} -B ${PROJECT_SOURCE_DIR}/tools/game_vars.py ${TD_DECOMP}/port/game_vars.tsv
                ${TD_VARS_C} ${TD_VARS_LINK} ${TD_FUNCTIONS_C}
        RESULT_VARIABLE td_vars_result
        ERROR_VARIABLE td_vars_error)
    if(NOT td_vars_result EQUAL 0)
        message(FATAL_ERROR "tools/game_vars.py could not write the game's variables:\n${td_vars_error}")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        ${TD_DECOMP}/port/game_vars.tsv ${PROJECT_SOURCE_DIR}/tools/game_vars.py)
    file(STRINGS ${TD_VARS_LINK} TD_VARS_LINK_OPTIONS ENCODING UTF-8)
    # Each line is "LINKER:--defsym=OLD=NEW", GNU ld's way to give a function a second name. Visual Studio's linker does
    # the same with /ALTERNATENAME:OLD=NEW (a name nothing defines is taken as the other one).
    if(MSVC)
        list(TRANSFORM TD_VARS_LINK_OPTIONS REPLACE "^LINKER:--defsym=" "/ALTERNATENAME:")
    endif()
    add_library(td_game_vars STATIC ${TD_VARS_C} src/game_vars.c)
    target_include_directories(td_game_vars PUBLIC src)
    target_link_libraries(td_game_vars PUBLIC td_core)
    td_strict(td_game_vars)

    # The game files this build uses so far, compiled in place from the decompilation
    # (docs/game-code/how-the-port-runs-the-game.md says what each one does): the game's ROM loader, then the functions
    # that turn a model, an effect sprite or a picture into display lists, which the viewer draws, and the game's two
    # heap functions. INTERFACE: whatever links td_game also links td_game_vars and td_core, which have the variables
    # and the port functions these files use, but the game files themselves do not see our headers: port.h declares
    # those functions for them.
    add_library(td_game STATIC
        ${TD_DECOMP}/src/main/initializeAssetSizeTable.c
        ${TD_DECOMP}/src/main/lookupResourceDescriptor.c
        ${TD_DECOMP}/src/main/func_80003684.c
        ${TD_DECOMP}/src/main/decompressLzss.c
        ${TD_DECOMP}/src/main/readRomSynchronousChunks.c
        ${TD_DECOMP}/src/main/func_8000486C.c
        ${TD_DECOMP}/src/main/buildVertexDisplayList.c
        ${TD_DECOMP}/src/main/buildObjectDisplayListTail.c
        ${TD_DECOMP}/src/main/buildCiTextureDisplayList.c
        ${TD_DECOMP}/src/main/func_80004E08.c
        ${TD_DECOMP}/src/main/convertRgba16ToGrayscale.c
        ${TD_DECOMP}/src/main/func_8000670C.c
        ${TD_DECOMP}/src/main/func_80007920.c
        ${TD_DECOMP}/src/main/buildCi4TextureDisplayList.c
        ${TD_DECOMP}/src/code_80090000/func_80096A6C.c
        ${TD_DECOMP}/src/code_80090000/func_80096D8C.c
        ${TD_DECOMP}/src/main/allocateHeap.c
        ${TD_DECOMP}/src/main/releaseHeapBlock.c)
    td_game_code(td_game)
    target_link_libraries(td_game INTERFACE td_game_vars)

    # Compiled with the game's settings but never linked: it stops the build if src/game.h and the decompilation's
    # port.h ever declare what they share differently (src/game_check.c explains how). td_game depends on it, so the
    # check also runs when only one program is built, as VS Code does before it starts the debugger.
    add_library(td_game_check OBJECT src/game_check.c)
    td_game_code(td_game_check)
    target_include_directories(td_game_check PRIVATE src)
    add_dependencies(td_game td_game_check)

    # Our code that calls the game's loader, used by the program and the rom_loader test. WHOLE_ARCHIVE: every game
    # file in td_game goes into each program that uses game code, even a file that nothing calls yet, so the link names
    # every function or variable that a game file needs and the build does not have yet. From a plain static library
    # the linker would take only the files that are called, and leave out what the others are missing.
    add_library(td_resources STATIC src/resources.c)
    target_link_libraries(td_resources PUBLIC "$<LINK_LIBRARY:WHOLE_ARCHIVE,td_game>")
    td_strict(td_resources)

    # Every game file that the game's boot reaches (the boot loop, the menus of overlay 1, the match of overlay 2),
    # compiled with the game's settings but not linked yet: td_game_all. The decompilation's tools/port_filelist.py works
    # out the list (its docs/port.md says how) by following the game's calls, including those through the tables of
    # function addresses in the game's data. That data comes from the ROM: the decompilation's build extracts it on its
    # first run. So the decompilation also keeps the list it last worked out, port/game_files.txt, and a build that has
    # no ROM (CI, releases) compiles the files that list names. The list holds only paths of the decompilation's C files.
    #
    # Where the tool can run, CMake runs it, compiles the list it writes, and warns when port/game_files.txt says
    # otherwise, since a build without the ROM would then compile another set. The tool also writes the paths of every
    # file it read; CMake configures again when one of those changes, so the list follows the decompilation. A game
    # file that stops compiling on the PC stops a full build. With neither list, configure says why and leaves
    # td_game_all out (docs/game-code/how-the-port-runs-the-game.md).
    set(TD_GAME_FILES ${TD_DECOMP}/port/game_files.txt)
    set(TD_MATCH_LIST ${CMAKE_BINARY_DIR}/game_match_files.txt)
    set(TD_MATCH_DEPENDS ${CMAKE_BINARY_DIR}/game_match_depends.txt)
    execute_process(
        COMMAND ${Python3_EXECUTABLE} -B ${TD_DECOMP}/tools/port_filelist.py --set boot
                --output ${TD_MATCH_LIST} --depends ${TD_MATCH_DEPENDS}
        WORKING_DIRECTORY ${TD_DECOMP}
        RESULT_VARIABLE td_match_result
        OUTPUT_QUIET
        ERROR_VARIABLE td_match_error)
    set(td_match_files "")
    set(td_committed_files "")
    set(td_game_list ${TD_GAME_FILES}) # the list file td_game_all compiles, which the test game_calls checks
    if(EXISTS ${TD_GAME_FILES})
        file(STRINGS ${TD_GAME_FILES} td_committed_files ENCODING UTF-8)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${TD_GAME_FILES})
    endif()
    if(td_match_result EQUAL 0)
        file(STRINGS ${TD_MATCH_LIST} td_match_files ENCODING UTF-8)
        set(td_game_list ${TD_MATCH_LIST})
        file(STRINGS ${TD_MATCH_DEPENDS} td_match_depends ENCODING UTF-8)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${td_match_depends})
        if(NOT td_committed_files STREQUAL td_match_files)
            message(WARNING "Game code: ${TD_GAME_FILES} is missing or out of date, so a build without the ROM (CI, "
                            "releases) would compile another set of files. This build compiles the list the tool "
                            "works out now. To update the file, run in the decompilation's folder:\n"
                            "  python3 tools/port_filelist.py --set boot > port/game_files.txt")
        endif()
    else()
        # CMake keeps watching what the tool reads, so that the next build configures again once the cause is fixed
        # (the decompilation's build run, or a game file mended): the files the last complete list depended on, the
        # tool and build.json, and the decompilation's folders, whose dates change when build.py creates its build/
        # and asm/ folders.
        string(STRIP "${td_match_error}" td_match_error)
        set(td_match_watch ${TD_DECOMP} ${TD_DECOMP}/build.json ${TD_DECOMP}/tools/port_filelist.py)
        foreach(dir build asm asm/data)
            if(IS_DIRECTORY ${TD_DECOMP}/${dir})
                list(APPEND td_match_watch ${TD_DECOMP}/${dir})
            endif()
        endforeach()
        if(EXISTS ${TD_MATCH_DEPENDS})
            file(STRINGS ${TD_MATCH_DEPENDS} td_match_depends ENCODING UTF-8)
            foreach(path IN LISTS td_match_depends)
                if(EXISTS ${path})
                    list(APPEND td_match_watch ${path})
                endif()
            endforeach()
        endif()
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${td_match_watch})
        set(td_match_files ${td_committed_files})
        if(NOT IS_DIRECTORY ${TD_DECOMP}/asm/data AND td_match_files)
            # The usual case without the ROM: the decompilation's build has never run, so the tool has no data.
            message(STATUS "Game code: the file list is port/game_files.txt, not checked (the decompilation's build "
                           "has not extracted the ROM's data, which tools/port_filelist.py needs)")
        elseif(td_match_files)
            message(WARNING "Game code: tools/port_filelist.py could not list the files, so this build compiles "
                            "port/game_files.txt, which it could not check "
                            "(docs/game-code/how-the-port-runs-the-game.md says what to do):\n"
                            "${td_match_error}")
        else()
            message(WARNING "Game code: td_game_all not built: the decompilation has no port/game_files.txt, and "
                            "tools/port_filelist.py could not list the files "
                            "(docs/game-code/how-the-port-runs-the-game.md says what to do):\n"
                            "${td_match_error}")
        endif()
    endif()
    if(td_match_files)
        list(TRANSFORM td_match_files PREPEND ${TD_DECOMP}/)
        list(LENGTH td_match_files td_match_count)
        add_library(td_game_all OBJECT ${td_match_files})
        td_game_code(td_game_all)
        message(STATUS "Game code: td_game_all compiles the game's ${td_match_count} files")

        # The functions that the game's address tables hold, by N64 address (game_functions.c, from tools/game_vars.py).
        # It names game functions, so only programs that link every game file use it.
        add_library(td_game_functions STATIC ${TD_FUNCTIONS_C})
        target_link_libraries(td_game_functions PUBLIC td_game_vars)
        td_strict(td_game_functions)

        # Extra Characters (src/extra_characters.h) and the championship's draw settings (src/championship_draw.h): the
        # work in the game's own tables, so they are compiled with the game's settings and headers, like
        # src/dev/dev_records.c. The game's files call their port.h functions, so they go wherever the SDK goes.
        add_library(td_extra_characters STATIC src/extra_characters.c src/championship_draw.c)
        td_game_code(td_extra_characters)
        target_include_directories(td_extra_characters PRIVATE src)
        target_compile_options(td_extra_characters PRIVATE ${TD_GAME_WARNINGS})
        target_link_libraries(td_extra_characters PUBLIC td_game_vars)

        # The SDK functions the developer program's files call and the port does not provide yet (src/game_sdk.c).
        add_library(td_game_sdk STATIC src/game_sdk.c)
        target_link_libraries(td_game_sdk PUBLIC td_core td_extra_characters td_game_vars)
        td_strict(td_game_sdk)
    endif()
endif()

add_executable(turnbuckle-dive src/main.c)
target_link_libraries(turnbuckle-dive PRIVATE td_core)
td_strict(turnbuckle-dive)
target_compile_definitions(turnbuckle-dive PRIVATE TD_VERSION="${PROJECT_VERSION}")
# The commit the program is built from (TD_COMMIT, in td_commit.h), worked out again at every build
# (cmake/commit.cmake), so the program and its splash screen always name the commit they were built from.
find_package(Git QUIET)
set(TD_COMMIT_HEADER ${CMAKE_CURRENT_BINARY_DIR}/commit/td_commit.h)
add_custom_target(td_commit
                  COMMAND ${CMAKE_COMMAND} -DGIT=${GIT_EXECUTABLE} -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}
                          -DOUT=${TD_COMMIT_HEADER} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/commit.cmake
                  BYPRODUCTS ${TD_COMMIT_HEADER}
                  COMMENT "Reading the commit the program is built from")
add_dependencies(turnbuckle-dive td_commit)
target_include_directories(turnbuckle-dive PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/commit)
if(TARGET td_game_all)
    # With every game file of the developer program, the program runs the game's ROM loader after the ROM check, and
    # with --dev-match runs a match (src/dev/dev_match.c). It links those files themselves rather than td_resources,
    # whose td_game holds some of the same files, so src/resources.c is compiled into it directly. The linker options
    # give some functions their old names (game_vars_link.txt); Linux keeps sqrtf in libm.
    # src/dev/dev_records.c reads the game's records by their types, src/dev/sound_player_game.c calls the game's
    # sound functions for the Sound Player, and src/dev/move_viewer_game.c runs the game's wrestler code for the Move
    # Viewer's own scene; src/frame_scene.c reads the frame's 3D blocks for the pictures between two frames. So they
    # are compiled with the game's settings.
    add_library(td_dev_records OBJECT src/dev/dev_records.c src/dev/sound_player_game.c src/dev/move_viewer_game.c
                src/frame_scene.c)
    td_game_code(td_dev_records)
    if(TD_GAME_TRACE)
        # The game trace notes the game's own functions (docs/TESTING.md, "The game trace"). The Move Viewer's file
        # runs game code for a scene of its own, with the trace paused (game_trace_pause), so its own functions are
        # left out as well: they are not part of the game's run.
        set_source_files_properties(src/dev/move_viewer_game.c PROPERTIES COMPILE_OPTIONS -fno-instrument-functions)
    endif()
    target_include_directories(td_dev_records PRIVATE src src/dev)
    target_compile_options(td_dev_records PRIVATE ${TD_GAME_WARNINGS})
    target_sources(turnbuckle-dive PRIVATE src/resources.c src/splash_faces.c src/audio/music_dump.c src/dev/dev_match.c
                   src/dev/dev_memory.c
                   src/dev/dev_boot.c
                   src/dev/dev_pads.c $<TARGET_OBJECTS:td_dev_records>
                   $<TARGET_OBJECTS:td_game_all>)
    target_link_libraries(turnbuckle-dive PRIVATE td_game_functions td_game_sdk $<$<PLATFORM_ID:Linux>:m>)
    target_link_options(turnbuckle-dive PRIVATE ${TD_VARS_LINK_OPTIONS})
    target_compile_definitions(turnbuckle-dive PRIVATE TD_GAME_CODE TD_DEV_MATCH)
elseif(TD_GAME_CODE)
    # With game code, the program runs the game's ROM loader after the ROM check (see src/main.c).
    target_link_libraries(turnbuckle-dive PRIVATE td_resources)
    target_compile_definitions(turnbuckle-dive PRIVATE TD_GAME_CODE)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(test_sha1 tests/test_sha1.c)
    target_link_libraries(test_sha1 PRIVATE td_core)
    td_strict(test_sha1)
    add_test(NAME sha1 COMMAND test_sha1)

    # The handle table behind port.h's PTR_TO_SLOT and SLOT_TO_PTR (tests/test_slots.c says what it checks). The three
    # other tests run the same program in a way that must stop it: each passes only when the output holds the table's
    # message, which shows that a handle never given out, one beyond the table's end, and one handle too many, really
    # stop the program.
    # The sound banks and the ADPCM decoder (tests/test_sound_bank.c says what it checks); skipped without the ROM.
    add_executable(test_sound_bank tests/test_sound_bank.c)
    target_link_libraries(test_sound_bank PRIVATE td_core)
    td_strict(test_sound_bank)
    add_test(NAME sound_bank COMMAND test_sound_bank)
    set_tests_properties(sound_bank PROPERTIES SKIP_RETURN_CODE 77)
    # The synthesizer, with the game's banks and reverb (tests/test_synth.c says what it checks); skipped without the ROM.
    add_executable(test_synth tests/test_synth.c)
    target_link_libraries(test_synth PRIVATE td_core)
    td_strict(test_synth)
    add_test(NAME synth COMMAND test_synth)
    set_tests_properties(synth PROPERTIES SKIP_RETURN_CODE 77)
    # The music player (tests/test_music.c says what it checks); skipped without the ROM.
    add_executable(test_music tests/test_music.c)
    target_link_libraries(test_music PRIVATE td_core)
    td_strict(test_music)
    add_test(NAME music COMMAND test_music)
    set_tests_properties(music PROPERTIES SKIP_RETURN_CODE 77)
    # The edited move profiles that port_res_loaded gives the game (src/move_set.h), with made-up profiles instead of
    # the ROM's (tests/test_move_set.c says what it checks).
    add_executable(test_move_set tests/test_move_set.c)
    target_link_libraries(test_move_set PRIVATE td_core)
    td_strict(test_move_set)
    add_test(NAME move_set COMMAND test_move_set)
    add_executable(test_slots tests/test_slots.c)
    target_link_libraries(test_slots PRIVATE td_core)
    td_strict(test_slots)
    add_test(NAME slots COMMAND test_slots)
    add_test(NAME slots_never_issued COMMAND test_slots --never-issued)
    set_tests_properties(slots_never_issued PROPERTIES
        PASS_REGULAR_EXPRESSION "Turnbuckle Dive stopped: SLOT_TO_PTR: handle 0x3039 was never issued")
    add_test(NAME slots_out_of_range COMMAND test_slots --out-of-range)
    set_tests_properties(slots_out_of_range PROPERTIES
        PASS_REGULAR_EXPRESSION "Turnbuckle Dive stopped: SLOT_TO_PTR: handle 0x80123456 was never issued")
    add_test(NAME slots_full COMMAND test_slots --full)
    set_tests_properties(slots_full PROPERTIES
        PASS_REGULAR_EXPRESSION "Turnbuckle Dive stopped: PTR_TO_SLOT: the handle table is full: all 0x100000 handles")

    # The program itself, started with a ROM that does not exist: it must start and say so. It needs no ROM, so it
    # runs on CI too, which must never have one. --headless: the player's launch would also show the message in a
    # message box, which nobody would close here.
    add_test(NAME rom_missing COMMAND turnbuckle-dive ${CMAKE_BINARY_DIR}/no-rom-here.z64 --headless)
    set_tests_properties(rom_missing PROPERTIES PASS_REGULAR_EXPRESSION "no-rom-here\\.z64: file not found")

    if(TD_GAME_CODE)
        # The game's ROM loader on the user's ROM (tests/rom_loader/main.c says what it checks). It needs the ROM, so
        # it is built only with game code, and CTest reports it as skipped when it finds no ROM (exit code 77).
        add_executable(rom_loader tests/rom_loader/main.c)
        target_link_libraries(rom_loader PRIVATE td_resources)
        td_strict(rom_loader)
        add_test(NAME rom_loader COMMAND rom_loader)
        set_tests_properties(rom_loader PROPERTIES SKIP_RETURN_CODE 77)
        # The same test with one byte of resource 0x123 changed after it is loaded: it must fail on the digest, which
        # shows that rom_loader's comparison really looks at the bytes of the resources.
        add_test(NAME rom_loader_detects_change COMMAND rom_loader --flip 0x123)
        set_tests_properties(rom_loader_detects_change PROPERTIES
            SKIP_RETURN_CODE 77
            PASS_REGULAR_EXPRESSION "FAIL: the digest of the 7657 resources of .* is [0-9a-f]+, expected")

        if(TARGET td_game_all)
            # The developer match (src/dev/dev_match.c) checks the G6 gate itself and exits with 1 when a check fails:
            # the match ends in phase 4 and never past it, within 20000 frames, its first loads are resources 0x126 to
            # 0x12A, no frame takes 3 seconds, and the heap does not grow after the match's first minute (a leak;
            # docs/game-code/the-match.md). It runs twice and writes the wrestler log both times;
            # dev_match_repeatable then compares the two logs with tools/wr_log.py, frame by frame, and
            # dev_match_detects_change compares the first with a run whose random seed starts elsewhere, which must
            # differ (it shows that the comparison sees a different match). Without a ROM all four are skipped (77).
            set(td_wrlog ${CMAKE_BINARY_DIR}/dev_match)
            add_test(NAME dev_match COMMAND turnbuckle-dive --dev-match --headless --wr-log ${td_wrlog}_a.wrlog)
            add_test(NAME dev_match_again COMMAND turnbuckle-dive --dev-match --headless --wr-log ${td_wrlog}_b.wrlog)
            add_test(NAME dev_match_other_seed
                COMMAND turnbuckle-dive --dev-match --headless --seed 0x1234567 --wr-log ${td_wrlog}_c.wrlog)
            set_tests_properties(dev_match dev_match_again dev_match_other_seed PROPERTIES
                SKIP_RETURN_CODE 77 FIXTURES_SETUP dev_match_logs)
            add_test(NAME dev_match_repeatable
                COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/wr_log.py diff ${td_wrlog}_a.wrlog
                        ${td_wrlog}_b.wrlog)
            add_test(NAME dev_match_detects_change
                COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/wr_log.py diff ${td_wrlog}_a.wrlog
                        ${td_wrlog}_c.wrlog)
            set_tests_properties(dev_match_repeatable dev_match_detects_change PROPERTIES
                SKIP_RETURN_CODE 77 FIXTURES_REQUIRED dev_match_logs)
            set_tests_properties(dev_match_detects_change PROPERTIES PASS_REGULAR_EXPRESSION "differs")

            # G9 (docs/game-code/boot-and-menus.md, "The developer boot"): the game from its boot loop to the main menu,
            # with Start pressed by a pad script, and no frame drawn (the menus build their display lists all the same).
            add_test(NAME dev_boot_menu
                COMMAND turnbuckle-dive --dev-boot 1100 --headless --pad-script
                        ${PROJECT_SOURCE_DIR}/tests/pads/boot_menu.txt)
            set_tests_properties(dev_boot_menu PROPERTIES SKIP_RETURN_CODE 77
                                 PASS_REGULAR_EXPRESSION "dev-boot: passed after 1100 frames")

            # G8 (docs/game-code/controllers.md, "Playing with a game pad or the keyboard"): Sting played on controller
            # 1 by the pad bot, every pad read recorded, then replayed into a second run whose wrestler log must equal
            # the first's; two matches in a row, the second as the first (but for the joints its first entry holds,
            # which the last match left); the pause menu's restart, by a pad script; and a match without a time limit
            # that ends in a pinfall.
            set(td_pads ${CMAKE_BINARY_DIR}/dev_match_bot.pads)
            add_test(NAME dev_match_pads_record
                COMMAND turnbuckle-dive --dev-match --headless --players 1 --pad-bot 7 --record-pads ${td_pads}
                        --wr-log ${td_wrlog}_bot_a.wrlog)
            add_test(NAME dev_match_pads_replay
                COMMAND turnbuckle-dive --dev-match --headless --players 1 --replay-pads ${td_pads}
                        --wr-log ${td_wrlog}_bot_b.wrlog)
            add_test(NAME dev_match_pads_replay_same
                COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/wr_log.py diff ${td_wrlog}_bot_a.wrlog
                        ${td_wrlog}_bot_b.wrlog)
            set_tests_properties(dev_match_pads_record PROPERTIES SKIP_RETURN_CODE 77 FIXTURES_SETUP dev_match_pads)
            set_tests_properties(dev_match_pads_replay PROPERTIES SKIP_RETURN_CODE 77 FIXTURES_REQUIRED dev_match_pads
                                 FIXTURES_SETUP dev_match_pads_replayed)
            set_tests_properties(dev_match_pads_replay_same PROPERTIES SKIP_RETURN_CODE 77
                                 FIXTURES_REQUIRED "dev_match_pads;dev_match_pads_replayed")
            add_test(NAME dev_match_two_matches
                COMMAND turnbuckle-dive --dev-match --headless --matches 2 --wr-log ${td_wrlog}_two.wrlog)
            add_test(NAME dev_match_two_matches_same
                COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/wr_log.py diff ${td_wrlog}_two.wrlog
                        ${td_wrlog}_two.wrlog.2 --from 1)
            set_tests_properties(dev_match_two_matches PROPERTIES SKIP_RETURN_CODE 77 FIXTURES_SETUP dev_match_two)
            set_tests_properties(dev_match_two_matches_same PROPERTIES SKIP_RETURN_CODE 77
                                 FIXTURES_REQUIRED dev_match_two)
            add_test(NAME dev_match_pause_restart
                COMMAND turnbuckle-dive --dev-match --headless --players 1
                        --pad-script ${PROJECT_SOURCE_DIR}/tests/pads/restart.txt)
            set_tests_properties(dev_match_pause_restart PROPERTIES SKIP_RETURN_CODE 77
                PASS_REGULAR_EXPRESSION "started again at frame [0-9]+.*\n(.*\n)*dev-match: passed")
            add_test(NAME dev_match_pinfall
                COMMAND turnbuckle-dive --dev-match --headless --players 1 --pad-bot 4 --time-limit 0)
            set_tests_properties(dev_match_pinfall PROPERTIES SKIP_RETURN_CODE 77
                PASS_REGULAR_EXPRESSION "state 39 \\(pinned\\).*\n(.*\n)*dev-match: passed")

            # A battle royal of four wrestlers, each on their own, with a 10-minute limit: twice as many frames as the
            # singles match, and four wrestlers' code at once. It runs twice; dev_match_royal_repeatable compares the
            # two wrestler logs frame by frame.
            add_test(NAME dev_match_royal COMMAND turnbuckle-dive --dev-match --headless --battle-royal --time-limit 10
                     --wr-log ${td_wrlog}_royal_a.wrlog)
            add_test(NAME dev_match_royal_again COMMAND turnbuckle-dive --dev-match --headless --battle-royal
                     --time-limit 10 --wr-log ${td_wrlog}_royal_b.wrlog)
            set_tests_properties(dev_match_royal dev_match_royal_again PROPERTIES
                SKIP_RETURN_CODE 77 FIXTURES_SETUP dev_match_royal_logs)
            add_test(NAME dev_match_royal_repeatable
                COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/wr_log.py diff ${td_wrlog}_royal_a.wrlog
                        ${td_wrlog}_royal_b.wrlog)
            set_tests_properties(dev_match_royal_repeatable PROPERTIES
                SKIP_RETURN_CODE 77 FIXTURES_REQUIRED dev_match_royal_logs)

            # The memory check must catch a leak: this match allocates 64 bytes at every frame and never frees them,
            # and must fail with the check's message. In the asan preset LeakSanitizer would report the same blocks
            # when the program ends, so it is off for this test.
            add_test(NAME dev_match_detects_leak COMMAND turnbuckle-dive --dev-match --headless --leak-per-frame 64)
            set_tests_properties(dev_match_detects_leak PROPERTIES SKIP_RETURN_CODE 77
                PASS_REGULAR_EXPRESSION "FAIL: the heap grew by [0-9]+ KiB after the match's first minute")
            if(TD_SANITIZE)
                set_tests_properties(dev_match_detects_leak PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
            endif()
            if(TD_ORDER_CHECK)
                # The byte-order check finds no read whose value differs from the N64's in the default match
                # (docs/TESTING.md, "The byte-order check"). About a minute: every access of the game's code is checked.
                add_test(NAME byte_order_match
                    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/order_check.py --run
                            $<TARGET_FILE:turnbuckle-dive> --dev-match --headless --no-watchdog)
                set_tests_properties(byte_order_match PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
            endif()
            if(TD_GAME_TRACE)
                # The game trace sees the boot build the four player slots' looks (Sting's) at frame 0 and the intro
                # build the look of its first character, Jackreen (0x903), at frame 1545 (docs/TESTING.md, "The game
                # trace"): the first and last runs of buildPlayerBodyParts in 1600 frames.
                add_test(NAME game_trace_intro
                    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/game_trace.py --find buildPlayerBodyParts
                            --run $<TARGET_FILE:turnbuckle-dive> --dev-boot 1600 --headless)
                set_tests_properties(game_trace_intro PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600
                    PASS_REGULAR_EXPRESSION "buildPlayerBodyParts: first ran at frame 0, last at frame 1545")
            endif()

            # The debug kit, checked without a person (docs/game-code/testing-and-debugging.md, "Debugging the match").
            # With gdb and a Debug build: gdb_knows_game_macros prints WR_FLAG_LEGAL, which needs the game's macros in
            # the debug information (-g3, td_game_code); gdb_prints_wrestlers loads tools/gdb/wrestler.py and prints a
            # wrestler record as one line, and a state by its name from the enum TdWrState. Both read the program file;
            # neither runs it.
            find_program(TD_GDB gdb)
            if(TD_GDB AND CMAKE_BUILD_TYPE STREQUAL "Debug")
                add_test(NAME gdb_knows_game_macros
                    COMMAND ${TD_GDB} -batch -nx -ex "list dev_records_read" -ex "print WR_FLAG_LEGAL"
                            $<TARGET_FILE:turnbuckle-dive>)
                set_tests_properties(gdb_knows_game_macros PROPERTIES PASS_REGULAR_EXPRESSION "[$]1 = 512")
                add_test(NAME gdb_prints_wrestlers
                    COMMAND ${TD_GDB} -batch -nx -ex "source ${PROJECT_SOURCE_DIR}/tools/gdb/wrestler.py"
                            -ex "print D_800F9D10[2]" -ex "print (enum TdWrState)0x45" $<TARGET_FILE:turnbuckle-dive>)
                set_tests_properties(gdb_prints_wrestlers PROPERTIES
                    PASS_REGULAR_EXPRESSION "wrestler 0: char 0x000, state 00 prematch.*TD_WR_TIED_UP")
            endif()
            if(TD_SANITIZE)
                # A planted read past the end of the wrestler records must be reported, with its line
                # (tests/sanitizer/main.c). It passes on the report, so it is left out of the rule at the end of this
                # file that fails a test on any sanitizer report.
                add_executable(test_sanitizer tests/sanitizer/main.c)
                target_link_libraries(test_sanitizer PRIVATE td_game_vars)
                td_strict(test_sanitizer)
                add_test(NAME sanitizer_catches_overflow COMMAND test_sanitizer)
                set_tests_properties(sanitizer_catches_overflow PROPERTIES
                    PASS_REGULAR_EXPRESSION "global-buffer-overflow.*tests/sanitizer/main.c:14")
            endif()

            # Every game file of the developer program linked with the game's variables and the SDK stand-ins, and a
            # check that the variables start as on the N64 (tests/game_vars/main.c says what it checks). The link
            # itself is the first check: it fails on any name a game file uses and the port lacks. Linux keeps the
            # C library's math functions (sqrtf, which nw2Sqrtf calls) in a library of their own, libm. The linker
            # options give some functions their old names as well (game_vars_link.txt). Like rom_loader, it needs the
            # ROM and is skipped without one.
            add_executable(game_vars_check tests/game_vars/main.c $<TARGET_OBJECTS:td_game_all>)
            target_link_libraries(game_vars_check PRIVATE td_game_functions td_game_sdk $<$<PLATFORM_ID:Linux>:m>)
            target_link_options(game_vars_check PRIVATE ${TD_VARS_LINK_OPTIONS})
            td_strict(game_vars_check)
            add_test(NAME game_vars COMMAND game_vars_check)
            set_tests_properties(game_vars PROPERTIES SKIP_RETURN_CODE 77)
            # The same check with one value left in the N64's byte order: it must fail, which shows that the
            # comparison really looks at the values.
            add_test(NAME game_vars_detects_change COMMAND game_vars_check --unswap)
            set_tests_properties(game_vars_detects_change PROPERTIES
                SKIP_RETURN_CODE 77
                PASS_REGULAR_EXPRESSION "FAIL: main\\.data: .* is 0x[0-9A-F]+ on PC, 0x[0-9A-F]+ in the ROM")

            # The call check (docs/TESTING.md, "The call check"): the decompilation's tools/port_calls.py has clang
            # read every game file that td_game_all compiles, and compares each call with the function it reaches, as
            # the N64, Linux and 64-bit Windows pass the arguments. It fails when a call would crash or pass a wrong
            # value on a PC, such as the 0 that two game files passed for a pointer, which crashed the Windows build
            # (2026-11-26). Under a minute; no ROM needed (without the ROM's data, the checker reads the two tables of
            # function addresses it follows from the decompilation's port/call_tables.txt, and with it, it checks that
            # file against the data). game_calls_detects_crash runs the checker on tests/calls,
            # a small stand-in for the decompilation in which that call is left as it was, and passes when the checker
            # rates it a crash: it shows that the check sees the mistake. The checker's answer is the same on any
            # machine, so the tests run it on Linux only (on Windows it would need clang and Python as well); the
            # release workflow runs it before it builds either file (docs/CI.md, "Releases").
            find_program(TD_CLANG clang)
            if(TD_CLANG AND NOT WIN32)
                add_test(NAME game_calls
                    COMMAND ${Python3_EXECUTABLE} -B ${TD_DECOMP}/tools/port_calls.py --clang ${TD_CLANG}
                            --files-from ${td_game_list}
                    WORKING_DIRECTORY ${TD_DECOMP})
                set_tests_properties(game_calls PROPERTIES TIMEOUT 600)
                add_test(NAME game_calls_detects_crash
                    COMMAND ${Python3_EXECUTABLE} -B ${TD_DECOMP}/tools/port_calls.py --clang ${TD_CLANG}
                            --decomp ${PROJECT_SOURCE_DIR}/tests/calls/decomp
                            --files-from ${PROJECT_SOURCE_DIR}/tests/calls/files.txt)
                set_tests_properties(game_calls_detects_crash PROPERTIES
                    PASS_REGULAR_EXPRESSION "poseCaller\\.c:[0-9]+: crash: poseModel \\(A3 ")
            elseif(NOT WIN32)
                message(STATUS "Game code: the call check (tests game_calls and game_calls_detects_crash) is left "
                               "out: it needs clang")
            endif()
        endif()
    endif()
endif()

if(TD_BUILD_HELLO)
    # Visual Studio's 32-bit compiler would only fail after vcpkg has spent minutes building 64-bit libraries, so stop
    # at once if it is the one in use.
    if(MSVC AND NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR "This is Visual Studio's 32-bit compiler. Delete the build folder, open the "
                            "\"x64 Native Tools Command Prompt for VS 2022\" and configure again.")
    endif()
    include(cmake/libultraship.cmake)

    # What the programs that open a LibUltraShip window share: its start-up (src/context.cpp), drawing and checking
    # the game's picture (src/frame.cpp), the debug menu (src/debug.cpp), a port of its own for each game pad
    # (src/pad_ports.cpp), the picture for the game's monitors (src/screen_copy.cpp), whether OpenGL can draw here
    # (src/opengl_check.cpp), the graphics settings (src/graphics_settings.cpp) and the pictures between two of the game's
    # frames (src/frame_blend.cpp). PUBLIC: what links td_window also gets LibUltraShip and these settings. LibUltraShip keeps
    # its GBI choice private; code that builds display lists must use the same one. Its headers include <windows.h> on
    # Windows, whose min and max macros would break std::min and std::max. f3d_o2r: the programs open f3d.o2r,
    # LibUltraShip's shaders, when they start.
    add_library(td_window STATIC src/context.cpp src/frame.cpp src/debug.cpp src/pad_ports.cpp src/screen_copy.cpp
        src/opengl_check.cpp src/graphics_settings.cpp src/frame_blend.cpp)
    target_link_libraries(td_window PUBLIC libultraship)
    target_include_directories(td_window PUBLIC src)
    target_compile_definitions(td_window PUBLIC F3DEX_GBI_2 $<$<PLATFORM_ID:Windows>:NOMINMAX>)
    td_strict(td_window)
    add_dependencies(td_window f3d_o2r)
    # SDL_GameControllerDB's list of game pads, which the programs give SDL when they start (src/context.cpp), and its
    # licence (zlib), beside the programs as f3d.o2r is; the releases ship both. lib/SDL_GameControllerDB holds the
    # list as of commit f510b74438d08d7dd55ed06673f473bd1cc28b85 of github.com/mdqinc/SDL_GameControllerDB; to update
    # it, replace the two files with those of a newer commit and change the commit here.
    configure_file(lib/SDL_GameControllerDB/gamecontrollerdb.txt ${CMAKE_BINARY_DIR}/gamecontrollerdb.txt COPYONLY)
    configure_file(lib/SDL_GameControllerDB/LICENSE ${CMAKE_BINARY_DIR}/gamecontrollerdb.LICENSE.txt COPYONLY)
    # libzip, which LibUltraShip reads .o2r archives with, also writes the game's archive (src/archive_write.c).
    find_package(libzip REQUIRED)

    add_executable(hello hello/main.cpp)
    target_link_libraries(hello PRIVATE td_window)
    td_strict(hello)

    # How the game pads are given controller ports (src/pad_ports.h), checked with SDL's virtual pads: no pad and no
    # window needed (tests/pad_ports/main.cpp says what it checks).
    add_executable(test_pad_ports tests/pad_ports/main.cpp)
    target_link_libraries(test_pad_ports PRIVATE td_window)
    td_strict(test_pad_ports)
    add_test(NAME pad_ports COMMAND test_pad_ports)

    # How a frame's display list is read for the monitors (src/screen_copy.h), with lists made by the test: no window
    # needed (tests/screen_copy/main.cpp says what it checks).
    add_executable(test_screen_copy tests/screen_copy/main.cpp)
    target_link_libraries(test_screen_copy PRIVATE td_window)
    td_strict(test_screen_copy)
    add_test(NAME screen_copy COMMAND test_screen_copy)

    # How the program finds out whether OpenGL can draw the game (src/opengl_check.h), where it cannot: no screen needed
    # (tests/opengl_check/main.cpp says what it checks).
    add_executable(test_opengl_check tests/opengl_check/main.cpp)
    target_link_libraries(test_opengl_check PRIVATE td_window)
    td_strict(test_opengl_check)
    add_test(NAME opengl_check COMMAND test_opengl_check)

    # The pictures between two of the game's frames (src/frame_blend.h), with frames made by the test: no window needed
    # (tests/frame_blend/main.cpp says what it checks).
    add_executable(test_frame_blend tests/frame_blend/main.cpp)
    target_link_libraries(test_frame_blend PRIVATE td_window)
    td_strict(test_frame_blend)
    add_test(NAME frame_blend COMMAND test_frame_blend)

    # The graphics settings' values in the settings file (src/graphics_settings.h): no screen needed
    # (tests/graphics_settings/main.cpp says what it checks). LUS_CVARS: LibUltraShip's own names for them, from its
    # cmake/cvars.cmake, which the test compares with the port's.
    add_executable(test_graphics_settings tests/graphics_settings/main.cpp)
    target_link_libraries(test_graphics_settings PRIVATE td_window)
    target_compile_definitions(test_graphics_settings PRIVATE
        "LUS_CVARS=\"${CVAR_INTERNAL_RESOLUTION}\",\"${CVAR_MSAA_VALUE}\",\"${CVAR_TEXTURE_FILTER}\",\"${CVAR_VSYNC_ENABLED}\",\"${CVAR_SDL_WINDOWED_FULLSCREEN}\"")
    td_strict(test_graphics_settings)
    add_test(NAME graphics_settings COMMAND test_graphics_settings)

    # The Move Viewer's file of move information (src/dev/move_info.h), td-move-info.json, written in a folder of the
    # test's own (SHIP_HOME): no window needed (tests/move_info/main.cpp says what it checks).
    add_executable(test_move_info tests/move_info/main.cpp src/dev/move_info.cpp)
    target_link_libraries(test_move_info PRIVATE td_window)
    td_strict(test_move_info)
    file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/move_info_home)
    add_test(NAME move_info COMMAND test_move_info)
    set_tests_properties(move_info PROPERTIES ENVIRONMENT "SHIP_HOME=${CMAKE_CURRENT_BINARY_DIR}/move_info_home")

    # td-extra-characters.json (src/dev/extra_file.h), the Extra Characters window's and the Profile Move Editor's
    # file, written in a folder of the test's own (SHIP_HOME) (tests/extra_file/main.cpp says what it checks).
    add_executable(test_extra_file tests/extra_file/main.cpp src/dev/extra_file.cpp)
    target_link_libraries(test_extra_file PRIVATE td_window)
    td_strict(test_extra_file)
    file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/extra_file_home)
    add_test(NAME extra_file COMMAND test_extra_file)
    set_tests_properties(extra_file PROPERTIES ENVIRONMENT "SHIP_HOME=${CMAKE_CURRENT_BINARY_DIR}/extra_file_home")

    if(TARGET td_game_all)
        # The developer match's window, the Match Inspector (src/dev/inspector.cpp): turnbuckle-dive --dev-match opens
        # it unless --headless is given, and the splash screen before the developer boot (src/splash.cpp). They need
        # LibUltraShip, so they come with td_window.
        target_sources(turnbuckle-dive PRIVATE src/dev/inspector.cpp src/dev/move_viewer.cpp
            src/dev/move_info.cpp src/dev/player_console.cpp src/dev/costume_colours.cpp
            src/dev/extra_characters_window.cpp src/dev/extra_file.cpp src/dev/profile_move_editor.cpp
            src/dev/sound_test.cpp src/dev/sound_player.cpp src/audio/sound_output.cpp src/splash.cpp)
        target_link_libraries(turnbuckle-dive PRIVATE td_window)
        target_compile_definitions(turnbuckle-dive PRIVATE TD_INSPECTOR)
        # The game's archive (src/archive.h): --extract writes it from the ROM with libzip and the game's LZSS, and
        # --archive runs from it, read through LibUltraShip; the player's launch writes it on the first launch and then
        # starts from it (src/first_launch.h).
        target_sources(turnbuckle-dive PRIVATE src/archive_write.c src/archive_read.cpp src/first_launch.cpp)
        target_link_libraries(turnbuckle-dive PRIVATE libzip::zip)
        target_compile_definitions(turnbuckle-dive PRIVATE TD_ARCHIVE)
    endif()

    if(TD_GAME_CODE)
        # The asset viewer (docs/VIEWER.md): it draws a model, an effect sprite and a picture from the ROM with the
        # game's own functions in td_game, so it needs game code as well as LibUltraShip, and CI, which has no game
        # code, never builds it.
        # viewer/viewer_game.c includes the game's headers, so it gets the game's settings, like src/game_check.c,
        # plus the warnings that the port's own code is held to (-Wpedantic is left out: the game's headers use GCC
        # extensions on purpose). The viewer's other files are port code with the port's strict settings.
        # td_resources brings the game's loader and every file in td_game.
        add_library(td_viewer_game OBJECT viewer/viewer_game.c)
        td_game_code(td_viewer_game)
        target_compile_options(td_viewer_game PRIVATE ${TD_GAME_WARNINGS})
        add_executable(viewer viewer/main.cpp viewer/viewer_rom.c $<TARGET_OBJECTS:td_viewer_game>)
        target_link_libraries(viewer PRIVATE td_window td_resources)
        td_strict(viewer)

        if(BUILD_TESTING)
            find_package(Python3 COMPONENTS Interpreter)
            if(Python3_FOUND)
                # The viewer's check (docs/VIEWER.md) in two tests. viewer_reference has tools/viewer_ref.py compute
                # from the user's ROM, without the game's code, what the head, the effect sprite and the picture must
                # look like, pixel by pixel, into the build folder (it holds data decoded from the game, so it is never
                # committed). viewer_check then draws them with the game's code, reads each back and compares. FIXTURES:
                # CTest runs viewer_reference first, also when only viewer_check is asked for. Both need the ROM, so
                # CTest reports them as skipped when there is none (exit code 77). The viewer opens a window; it runs in
                # the build folder, where it writes its log and settings.
                add_test(NAME viewer_reference
                    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/viewer_ref.py
                            --or-rom ${TD_DECOMP}/baserom.z64 --out ${CMAKE_BINARY_DIR}/viewer_ref.json)
                set_tests_properties(viewer_reference PROPERTIES FIXTURES_SETUP viewer_reference SKIP_RETURN_CODE 77)
                add_test(NAME viewer_check COMMAND viewer --check --reference ${CMAKE_BINARY_DIR}/viewer_ref.json
                    WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
                set_tests_properties(viewer_check PROPERTIES FIXTURES_REQUIRED viewer_reference SKIP_RETURN_CODE 77)
                if(TD_SANITIZE)
                    # In the asan preset the window's GPU driver and SDL's sound thread keep a few blocks to the end
                    # that the program cannot free (hello shows the same ones), and LeakSanitizer would report them
                    # and fail the test. So this test runs without LeakSanitizer; AddressSanitizer's memory errors
                    # and UndefinedBehaviorSanitizer still stop the viewer and fail it. docs/VIEWER.md says how to
                    # run the check with LeakSanitizer and read its report.
                    set_tests_properties(viewer_check PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
                endif()
            else()
                message(STATUS "viewer_check: not added (no Python 3, which computes its reference, was found)")
            endif()
        endif()

        # The game's archive against the ROM (tests/archive_check/main.c says what it checks). It needs the ROM, and
        # CTest reports it as skipped without one (exit code 77). archive_check_detects_change changes one byte of a
        # resource loaded from the archive, which must make it fail; archive_check_guard reads inside a packed resource
        # in the archive's ROM image, which port_rom_read must refuse.
        add_executable(archive_check tests/archive_check/main.c src/archive_write.c src/archive_read.cpp)
        target_link_libraries(archive_check PRIVATE td_window td_resources libzip::zip)
        td_strict(archive_check)
        if(BUILD_TESTING)
            add_test(NAME archive_check COMMAND archive_check)
            set_tests_properties(archive_check PROPERTIES SKIP_RETURN_CODE 77)
            add_test(NAME archive_check_detects_change COMMAND archive_check --flip 0x123)
            set_tests_properties(archive_check_detects_change PROPERTIES
                SKIP_RETURN_CODE 77
                PASS_REGULAR_EXPRESSION "FAIL: the resources loaded from the archive differ")
            add_test(NAME archive_check_guard COMMAND archive_check --read-inside)
            set_tests_properties(archive_check_guard PROPERTIES
                SKIP_RETURN_CODE 77
                PASS_REGULAR_EXPRESSION "inside the resources' data, which the game's archive keeps as files, not as ROM bytes, for a packed resource")
            # The player's launch (tests/first_launch/check.py says what it checks): the first launch writes the
            # archive, the next starts from it, a damaged one is written again. Skipped (77) with no ROM or off Linux.
            if(Python3_FOUND)
                add_test(NAME first_launch COMMAND ${Python3_EXECUTABLE} -B
                    ${PROJECT_SOURCE_DIR}/tests/first_launch/check.py $<TARGET_FILE:turnbuckle-dive>
                    ${CMAKE_BINARY_DIR}/first_launch_home)
                set_tests_properties(first_launch PROPERTIES SKIP_RETURN_CODE 77)
            endif()
        endif()
    endif()
endif()

# Every test in this file fails when its output holds a report of AddressSanitizer, LeakSanitizer or
# UndefinedBehaviorSanitizer (the asan preset), whatever its exit code: CTest ignores the exit code of a test that
# passes on its output, such as rom_missing, so such a test would otherwise pass with the report in it. These lines
# come last, after every add_test.
if(BUILD_TESTING)
    get_directory_property(TD_TESTS TESTS)
    list(REMOVE_ITEM TD_TESTS sanitizer_catches_overflow)
    set_tests_properties(${TD_TESTS} PROPERTIES
        FAIL_REGULAR_EXPRESSION "AddressSanitizer|LeakSanitizer|UndefinedBehaviorSanitizer|runtime error:")
endif()
