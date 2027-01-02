# Linux desktop port (x86_64), included from CMakeLists.txt when KON_LINUX.
#
# The structure mirrors Windows: the port's own code is a set of static
# libraries (kon_host, kon_native_media, psprecomp_core) that the release kit
# ships, and the player's launcher links them with the game code that
# psp_recomp translates on their PC. A development build can also link the game
# directly from a generated corpus (KON_FULL_AOT=ON, KON_CORPUS_DIR=...).
#
# Window, keyboard, controllers and audio use SDL3 (zlib licence). FFmpeg is
# loaded at run time from the package (third_party/ffmpeg/lib), as on Windows.
#
#   cmake -S . -B build/linux -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/zig-linux.cmake \
#       -DCMAKE_BUILD_TYPE=Release -DKON_SDL3_DIR=<prefix> -DKON_FFMPEG_DIR=<prefix>
#
# KON_SDL3_DIR and KON_FFMPEG_DIR are install prefixes (include/ and lib/).

set(KON_SDL3_DIR "" CACHE PATH "SDL3 install prefix (include/SDL3/SDL.h and lib/libSDL3.so)")
set(KON_FFMPEG_DIR "" CACHE PATH "FFmpeg install prefix (include/libavcodec/avcodec.h)")
set(KON_STB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/stb" CACHE PATH "Folder with stb_truetype.h (menu and launcher text)")

if(NOT EXISTS "${KON_SDL3_DIR}/include/SDL3/SDL.h")
    message(FATAL_ERROR "The Linux build needs SDL3: set KON_SDL3_DIR to a prefix with include/SDL3/SDL.h")
endif()
find_library(KON_SDL3_LIBRARY NAMES SDL3 PATHS "${KON_SDL3_DIR}/lib" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
if(NOT KON_SDL3_LIBRARY)
    message(FATAL_ERROR "libSDL3.so not found in ${KON_SDL3_DIR}/lib")
endif()
if(NOT EXISTS "${KON_FFMPEG_DIR}/include/libavcodec/avcodec.h")
    message(FATAL_ERROR "The Linux build needs the FFmpeg headers: set KON_FFMPEG_DIR to a prefix with include/libavcodec/avcodec.h")
endif()

if(NOT EXISTS "${KON_STB_DIR}/stb_truetype.h")
    message(FATAL_ERROR "stb_truetype.h not found in ${KON_STB_DIR}")
endif()

add_library(kon_sdl3 INTERFACE)
target_include_directories(kon_sdl3 SYSTEM INTERFACE "${KON_SDL3_DIR}/include" "${KON_STB_DIR}")
target_link_libraries(kon_sdl3 INTERFACE "${KON_SDL3_LIBRARY}")
target_compile_definitions(kon_sdl3 INTERFACE KON_LINUX=1)

# Media decoders (ATRAC3, ATRAC3+, H.264) through FFmpeg loaded at run time.
add_library(kon_native_media STATIC src/native_media.cpp)
target_include_directories(kon_native_media SYSTEM PRIVATE "${KON_FFMPEG_DIR}/include")
target_link_libraries(kon_native_media PUBLIC dl)

# The port's own code (runtime, renderer, audio, online...), without any of the
# game's: the release kit ships it and the launcher links it with the game.
add_library(kon_host STATIC
    src/boot_probe.cpp
    src/native_network.cpp
    src/native_adhoc.cpp
    src/native_online.cpp
    src/native_controls.cpp
    src/host_headphones.cpp
    src/native_display_linux.cpp)
target_include_directories(kon_host PRIVATE src)
target_link_libraries(kon_host PUBLIC psprecomp_core kon_native_media kon_sdl3 dl pthread)
# Same host-only SSE4.1 flags as Windows (floor/ceil/round inlined, no FMA).
set_source_files_properties(src/boot_probe.cpp PROPERTIES COMPILE_OPTIONS "-msse4.1")

# Development game: the same library with a corpus generated here.
if(KON_FULL_AOT)
    add_executable(kon_game ${KON_GUEST_SOURCES})
    target_include_directories(kon_game PRIVATE "${KON_CORPUS_DIR}")
    target_link_libraries(kon_game PRIVATE kon_host)
    # The generated units are huge single functions; keep the sanitizer
    # flags out and optimize them like the release build does.
    set_source_files_properties(${KON_GUEST_SOURCES} PROPERTIES COMPILE_OPTIONS "-O2;-fno-sanitize=undefined")
    set_target_properties(kon_game PROPERTIES BUILD_RPATH "${KON_SDL3_DIR}/lib")
endif()

# The player's program: installs from the ISO, builds the game and starts it.
# In the package (KON_LINUX_RELEASE) it finds SDL3 in lib/ next to itself and
# carries no symbols: zig's own sources would bring the build machine's paths.
option(KON_LINUX_RELEASE "Build the launcher for the release package (tools/make_release_linux.py)" OFF)
add_executable(kon_launcher src/launcher_linux.cpp)
target_include_directories(kon_launcher PRIVATE src)
target_link_libraries(kon_launcher PRIVATE psprecomp_core kon_sdl3 pthread)
if(KON_LINUX_RELEASE)
    # Only $ORIGIN/lib: the build RPATH would add this machine's SDL3 folder.
    set_target_properties(kon_launcher PROPERTIES BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "$ORIGIN/lib")
    target_link_options(kon_launcher PRIVATE -s)
else()
    set_target_properties(kon_launcher PROPERTIES BUILD_RPATH "${KON_SDL3_DIR}/lib")
endif()

# Portable tests (no window, no device): the same checks the Windows build runs.
enable_testing()
foreach(test IN ITEMS host_clock_test kernel_mutex_test kernel_signals_test native_wait_test
        native_audio_mixer_test native_render_timeline_test native_logic_rate_test
        native_build_policy_test native_auto_video_test native_upscale_test native_gamepad_test
        native_sha256_test native_process_test native_osk_text_test native_uvr_test)
    add_executable(${test} src/${test}.cpp)
    target_include_directories(${test} PRIVATE src)
    add_test(NAME linux_${test} COMMAND ${test})
endforeach()
foreach(test IN ITEMS ge_queue_test scratchpad_memory_test native_renderer_test native_geometry_test
        native_geometry_equivalence_test native_parallel_raster_test native_controls_test
        native_texture_test native_vram_ownership_test native_render_worker_test guest_arena_test
        thread_abi_test kernel_lwmutex_test native_disc_integrity_test native_menu_model_test)
    add_executable(${test} src/${test}.cpp)
    target_include_directories(${test} PRIVATE src)
    target_link_libraries(${test} PRIVATE psprecomp_core)
    add_test(NAME linux_${test} COMMAND ${test})
endforeach()
