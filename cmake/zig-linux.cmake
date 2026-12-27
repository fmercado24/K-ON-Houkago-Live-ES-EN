# zig 0.15.2 as the C/C++ compiler for the Linux desktop build (x86_64).
#
# The release kit is built with the same compiler that the player's PC uses to
# build the game (recomp/zig), so every static library and the game objects
# share zig's libc++ and target an old glibc that current distributions run:
#
#   cmake -S . -B build/linux -G Ninja \
#       -DCMAKE_TOOLCHAIN_FILE=cmake/zig-linux.cmake -DCMAKE_BUILD_TYPE=Release
#
# KON_ZIG (cache or environment) points at the zig executable; by default it is
# third_party/toolchain/zig-x86_64-linux-0.15.2/zig.

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

set(KON_ZIG_TARGET "x86_64-linux-gnu.2.31" CACHE STRING "zig target triple (glibc version included)")
if(NOT KON_ZIG)
    if(DEFINED ENV{KON_ZIG})
        set(KON_ZIG "$ENV{KON_ZIG}")
    else()
        set(KON_ZIG "${CMAKE_CURRENT_LIST_DIR}/../third_party/toolchain/zig-x86_64-linux-0.15.2/zig")
    endif()
endif()
get_filename_component(KON_ZIG "${KON_ZIG}" ABSOLUTE)
if(NOT EXISTS "${KON_ZIG}")
    message(FATAL_ERROR "zig not found at ${KON_ZIG} (set KON_ZIG)")
endif()
set(KON_ZIG "${KON_ZIG}" CACHE FILEPATH "zig executable" FORCE)
# try_compile projects read the toolchain file again and need both values.
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES KON_ZIG KON_ZIG_TARGET)

# CMake wants one program per tool: small wrapper scripts call zig with the
# subcommand and the target.
set(KON_ZIG_WRAPPERS "${CMAKE_CURRENT_LIST_DIR}/../build/zig-linux-wrappers")
file(MAKE_DIRECTORY "${KON_ZIG_WRAPPERS}")
foreach(tool IN ITEMS cc c++ ar ranlib)
    if(tool STREQUAL "cc" OR tool STREQUAL "c++")
        set(command "exec \"${KON_ZIG}\" ${tool} -target ${KON_ZIG_TARGET} \"$@\"")
    else()
        set(command "exec \"${KON_ZIG}\" ${tool} \"$@\"")
    endif()
    file(WRITE "${KON_ZIG_WRAPPERS}/zig-${tool}" "#!/bin/sh\n${command}\n")
    file(CHMOD "${KON_ZIG_WRAPPERS}/zig-${tool}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
endforeach()

set(CMAKE_C_COMPILER "${KON_ZIG_WRAPPERS}/zig-cc")
set(CMAKE_CXX_COMPILER "${KON_ZIG_WRAPPERS}/zig-c++")
set(CMAKE_AR "${KON_ZIG_WRAPPERS}/zig-ar" CACHE FILEPATH "" FORCE)
set(CMAKE_RANLIB "${KON_ZIG_WRAPPERS}/zig-ranlib" CACHE FILEPATH "" FORCE)

# zig brings its own libc headers for the target: never mix in the host's.
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
