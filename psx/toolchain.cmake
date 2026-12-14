# The PS1 build's compiler (docs/PS1.md, "Building"): GCC for 32-bit little-endian MIPS, as Ubuntu and Debian package it
# (gcc-mipsel-linux-gnu), or any other mipsel GCC given by TD_PSX_PREFIX. The flags that make its code run on the
# PS1's R3000 (no FPU, no PIC, no small-data section) are set by psx/CMakeLists.txt.
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR mipsel)

set(TD_PSX_PREFIX "mipsel-linux-gnu-" CACHE STRING "Prefix of the mipsel GCC's programs (mipsel-linux-gnu-gcc, ...)")

set(CMAKE_C_COMPILER ${TD_PSX_PREFIX}gcc)
set(CMAKE_ASM_COMPILER ${TD_PSX_PREFIX}gcc)
set(CMAKE_AR ${TD_PSX_PREFIX}ar CACHE FILEPATH "")
set(CMAKE_RANLIB ${TD_PSX_PREFIX}ranlib CACHE FILEPATH "")
set(CMAKE_NM ${TD_PSX_PREFIX}nm CACHE FILEPATH "")

# The compiler test would link a Linux program; a static library needs no C library of the target.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
