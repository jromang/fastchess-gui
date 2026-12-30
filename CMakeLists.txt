cmake_minimum_required(VERSION 3.24)

# macOS 13.3 (Ventura) and later, the first whose C++ library formats floating-point numbers (std::format). Before
# project(), where CMake reads it; nothing elsewhere. A universal binary: -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64".
set(CMAKE_OSX_DEPLOYMENT_TARGET "13.3" CACHE STRING "The oldest macOS version the programs run on")

project(fastchess_gui VERSION 0.6.20 LANGUAGES C CXX)

option(FCG_BUILD_GUI "Build the fastchess-gui desktop application" ON)
option(FCG_BUILD_TESTS "Build the fastchess-gui unit tests" ON)
option(FCG_STATIC_RUNTIME "Link libstdc++ and libgcc statically on Linux (release binaries)" OFF)
option(FCG_FUZZ "Build the libFuzzer targets in fuzz/ (clang), everything with AddressSanitizer and UBSan" OFF)
option(FCG_CCACHE "Compile through ccache when it is installed" ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ccache, when installed: a file compiled once with the same flags, in this build folder or another, is not compiled
# again. The paths below the sources are made relative to them (CCACHE_BASEDIR), so that the build folders of other
# worktrees of the repository hit the same cache. Not for a build whose compilations must all be seen (CodeQL,
# Coverity): -DFCG_CCACHE=OFF.
if(FCG_CCACHE AND NOT CMAKE_CXX_COMPILER_LAUNCHER)
    find_program(FCG_CCACHE_PROGRAM ccache)
    if(FCG_CCACHE_PROGRAM)
        set(CMAKE_C_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env CCACHE_BASEDIR=${CMAKE_CURRENT_SOURCE_DIR}
                                      ${FCG_CCACHE_PROGRAM})
        set(CMAKE_CXX_COMPILER_LAUNCHER ${CMAKE_C_COMPILER_LAUNCHER})
        # SDL's precompiled header would make every one of its files uncacheable (gcc): none.
        set(CMAKE_DISABLE_PRECOMPILE_HEADERS ON)
        message(STATUS "Compiling through ${FCG_CCACHE_PROGRAM}")
    endif()
endif()

if(FCG_STATIC_RUNTIME AND NOT WIN32 AND NOT APPLE)
    add_link_options(-static-libstdc++ -static-libgcc)
endif()

# Fuzzing: every library instrumented for libFuzzer's coverage and the sanitizers, the fuzz targets (at the end)
# linked with libFuzzer's main.
if(FCG_FUZZ)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "FCG_FUZZ needs clang (libFuzzer)")
    endif()
    add_compile_options(-fsanitize=fuzzer-no-link,address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

# Small release binaries: drop unused functions and strip symbols.
if(CMAKE_BUILD_TYPE STREQUAL "Release")
    add_compile_options(-ffunction-sections -fdata-sections)
    if(APPLE)
        # Apple's linker says it its own way: -dead_strip, and -S -x for the debug and local symbols.
        add_link_options(-Wl,-dead_strip -Wl,-S -Wl,-x)
    else()
        add_link_options(-Wl,--gc-sections -s)
    endif()
endif()

# ---------------------------------------------------------------------------
# fastchess core (everything from app/Makefile except main.cpp)
# ---------------------------------------------------------------------------

set(FC_APP ${CMAKE_CURRENT_SOURCE_DIR}/app)

set(FC_CORE_SOURCES
    ${FC_APP}/src/cli/cli.cpp
    ${FC_APP}/src/cli/sanitize.cpp
    ${FC_APP}/src/core/events/events.cpp
    ${FC_APP}/src/core/globals/globals.cpp
    ${FC_APP}/src/core/logger/logger.cpp
    ${FC_APP}/src/core/printing/printing.cpp
    ${FC_APP}/src/core/time/time.cpp
    ${FC_APP}/src/engine/uci_engine.cpp
    ${FC_APP}/src/game/book/epd_reader.cpp
    ${FC_APP}/src/game/book/opening_book.cpp
    ${FC_APP}/src/game/book/pgn_reader.cpp
    ${FC_APP}/src/game/pgn/pgn_builder.cpp
    ${FC_APP}/src/game/pgn/openings_data.cpp
    ${FC_APP}/src/game/timecontrol/timecontrol.cpp
    ${FC_APP}/src/matchmaking/syzygy.cpp
    ${FC_APP}/src/matchmaking/elo/elo_pentanomial.cpp
    ${FC_APP}/src/matchmaking/elo/elo_wdl.cpp
    ${FC_APP}/src/matchmaking/match/match.cpp
    ${FC_APP}/src/matchmaking/sprt/sprt.cpp
    ${FC_APP}/src/matchmaking/tournament/base/tournament.cpp
    ${FC_APP}/src/matchmaking/tournament/roundrobin/roundrobin.cpp
    ${FC_APP}/src/matchmaking/tournament/tournament_manager.cpp
    ${FC_APP}/third_party/pyrrhic/tbprobe.cpp
    ${FC_APP}/third_party/fmt/src/format.cc
)

add_library(fastchess_core STATIC ${FC_CORE_SOURCES})
# Pyrrhic reads the 32-bit words of the DTZ tables where they lie, unaligned: what x86-64 and ARM64 do without a
# fault, and what UBSan's alignment check reports when the Live view or the tests probe them. app/ stays as fastchess
# has it: the check is turned off for that file alone.
if(CMAKE_CXX_FLAGS MATCHES "sanitize=[^ ]*undefined" OR FCG_FUZZ)
    set_source_files_properties(${FC_APP}/third_party/pyrrhic/tbprobe.cpp PROPERTIES COMPILE_OPTIONS
                                                                                     -fno-sanitize=alignment)
endif()
set_target_properties(fastchess_core PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_include_directories(fastchess_core PUBLIC
    ${FC_APP}/src
    ${FC_APP}/third_party
    ${FC_APP}/third_party/fmt/include
)
target_compile_options(fastchess_core PRIVATE -Wall -Wextra)

find_package(Threads REQUIRED)
target_link_libraries(fastchess_core PUBLIC Threads::Threads)

if(NOT WIN32)
    # Same probes as app/configuration/spawn-check.mk, with -Werror as there: on macOS a function newer than the
    # oldest version supported is only a warning, and the program would not start on that version.
    include(CheckCXXSourceCompiles)
    set(CMAKE_REQUIRED_FLAGS -Werror)
    check_cxx_source_compiles([[
        #include <spawn.h>
        int main() { posix_spawn_file_actions_t fa; posix_spawn_file_actions_init(&fa);
                     return posix_spawn_file_actions_addchdir(&fa, "/"); }]] FC_HAVE_ADDCHDIR)
    check_cxx_source_compiles([[
        #include <spawn.h>
        int main() { posix_spawn_file_actions_t fa; posix_spawn_file_actions_init(&fa);
                     return posix_spawn_file_actions_addchdir_np(&fa, "/"); }]] FC_HAVE_ADDCHDIR_NP)
    unset(CMAKE_REQUIRED_FLAGS)
    if(FC_HAVE_ADDCHDIR)
        target_compile_definitions(fastchess_core PUBLIC HAVE_POSIX_SPAWN_FILE_ACTIONS_ADDCHDIR)
    elseif(FC_HAVE_ADDCHDIR_NP)
        target_compile_definitions(fastchess_core PUBLIC HAVE_POSIX_SPAWN_FILE_ACTIONS_ADDCHDIR_NP)
    endif()
endif()

find_package(Git QUIET)
if(GIT_FOUND)
    execute_process(COMMAND ${GIT_EXECUTABLE} rev-parse --short HEAD
                    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                    OUTPUT_VARIABLE FC_GIT_SHA OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(FC_GIT_SHA)
        target_compile_definitions(fastchess_core PRIVATE GIT_SHA="${FC_GIT_SHA}")
    endif()
endif()

# The upstream command line tool, built from the same core library.
add_executable(fastchess ${FC_APP}/src/main.cpp)
target_link_libraries(fastchess PRIVATE fastchess_core)
set_target_properties(fastchess PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
if(WIN32)
    target_link_options(fastchess PRIVATE -static -static-libgcc -static-libstdc++)
endif()

# ---------------------------------------------------------------------------
# Tournament layer: schedules, journal, results, runner (no UI)
# ---------------------------------------------------------------------------

file(GLOB FCG_TOURNAMENT_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tournament/src/tour/*.cpp)
add_library(fcg_tournament STATIC ${FCG_TOURNAMENT_SOURCES})
target_compile_features(fcg_tournament PUBLIC cxx_std_20)
target_include_directories(fcg_tournament PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/tournament/src)
target_compile_options(fcg_tournament PRIVATE -Wall -Wextra)
target_link_libraries(fcg_tournament PUBLIC fastchess_core)

if(FCG_BUILD_TESTS)
    # fastchess' own mock engine, so the integration tests play real (random) games.
    add_executable(fcg_random_mover ${CMAKE_CURRENT_SOURCE_DIR}/tournament/tests/mock/random_mover.cpp)
    target_include_directories(fcg_random_mover PRIVATE ${FC_APP}/third_party)
    set_target_properties(fcg_random_mover PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
    if(WIN32)
        target_link_options(fcg_random_mover PRIVATE -static -static-libgcc -static-libstdc++)
    endif()

    file(GLOB FCG_TOURNAMENT_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tournament/tests/*.cpp)
    add_executable(fcg-tournament-tests ${FCG_TOURNAMENT_TEST_SOURCES})
    target_link_libraries(fcg-tournament-tests PRIVATE fcg_tournament)
    add_dependencies(fcg-tournament-tests fcg_random_mover)
    target_compile_definitions(fcg-tournament-tests PRIVATE FCG_RANDOM_MOVER="$<TARGET_FILE_NAME:fcg_random_mover>")
    if(WIN32)
        target_link_options(fcg-tournament-tests PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
endif()

# ---------------------------------------------------------------------------
# GUI
# ---------------------------------------------------------------------------

if(FCG_BUILD_GUI)
    include(FetchContent)

    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
    # Only windows, OpenGL, events, dialogs, the 2D renderer and the audio are used. The renderer draws the window where
    # OpenGL 3.2 is missing (virtual machines, remote desktops): its software driver, its OpenGL 2.1 and ES 2 ones, and
    # Direct3D 11 on Windows, the one a remote desktop session has. The audio plays the move sounds, started only when
    # they are on; its Linux backends (PipeWire, PulseAudio, ALSA) are loaded when used, found when their headers are.
    foreach(sdl_off SDL_GPU SDL_CAMERA SDL_HAPTIC SDL_SENSOR SDL_POWER SDL_VULKAN SDL_HIDAPI SDL_RENDER_D3D
                    SDL_RENDER_D3D12 SDL_RENDER_METAL SDL_DISKAUDIO SDL_DUMMYAUDIO)
        set(${sdl_off} OFF CACHE BOOL "" FORCE)
    endforeach()
    set(SDL_RENDER ON CACHE BOOL "" FORCE)
    set(SDL_AUDIO ON CACHE BOOL "" FORCE)

    FetchContent_Declare(sdl3
        GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
        GIT_TAG release-3.4.18
        GIT_SHALLOW TRUE)
    FetchContent_Declare(imgui
        GIT_REPOSITORY https://github.com/ocornut/imgui.git
        GIT_TAG v1.92.9-docking
        SOURCE_SUBDIR fcg-no-cmake
        GIT_SHALLOW TRUE)
    FetchContent_Declare(implot
        GIT_REPOSITORY https://github.com/epezent/implot.git
        GIT_TAG v1.0
        SOURCE_SUBDIR fcg-no-cmake
        GIT_SHALLOW TRUE)
    FetchContent_Declare(nanosvg
        GIT_REPOSITORY https://github.com/memononen/nanosvg.git
        GIT_TAG 239e102ec2c691f2902e20ace2ed36ee4a35cfe6
        SOURCE_SUBDIR fcg-no-cmake)
    FetchContent_Declare(stb
        GIT_REPOSITORY https://github.com/nothings/stb.git
        GIT_TAG 2c980bb59875b0d32144a71867fbdebb2f77cd20
        SOURCE_SUBDIR fcg-no-cmake)

    # Fonts: Inter for the text (SIL OFL 1.1), Lucide for the icons (ISC).
    FetchContent_Declare(inter
        URL https://github.com/rsms/inter/releases/download/v4.1/Inter-4.1.zip
        URL_HASH SHA256=9883fdd4a49d4fb66bd8177ba6625ef9a64aa45899767dde3d36aa425756b11e
        SOURCE_SUBDIR fcg-no-cmake)
    FetchContent_Declare(lucide
        URL https://registry.npmjs.org/lucide-static/-/lucide-static-1.59.0.tgz
        URL_HASH SHA256=39e2f835692c193233ac7bcdf34eb0cc2da0f839fd9f3674c34d2751bccf37f0
        SOURCE_SUBDIR fcg-no-cmake)

    # The guide's Markdown, parsed in the guide panel: md4c (MIT), its parser compiled in.
    FetchContent_Declare(md4c
        URL https://github.com/mity/md4c/archive/refs/tags/release-0.5.2.tar.gz
        URL_HASH SHA256=55d0111d48fb11883aaee91465e642b8b640775a4d6993c2d0e7a8092758ef21
        SOURCE_SUBDIR fcg-no-cmake)

    # SOURCE_SUBDIR points nowhere for the header/source-only dependencies,
    # so MakeAvailable only downloads them.
    FetchContent_MakeAvailable(sdl3 imgui implot nanosvg stb inter lucide md4c)
    # SDL's sources are not ours: the warnings a newer compiler finds in them (clang's unused-but-set-global) are left
    # out of the build's output.
    if(NOT MSVC)
        foreach(sdl_target SDL3-static SDL_uclibc)
            if(TARGET ${sdl_target})
                target_compile_options(${sdl_target} PRIVATE -w)
            endif()
        endforeach()
    endif()

    # The patches below are run by FetchContent once after the download, and again on the same sources whenever their
    # command changes, never otherwise: the command has the script's hash, so that a script changed is run again, and
    # the configuration runs again when one changes. Each script can run on sources it patched already.
    foreach(patch mbedtls libssh2)
        set(script ${CMAKE_CURRENT_SOURCE_DIR}/cmake/patch_${patch}.cmake)
        file(SHA256 ${script} hash)
        set(FCG_PATCH_${patch} ${CMAKE_COMMAND} -DFCG_PATCH_SHA256=${hash} -P ${script})
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${script})
    endforeach()

    # TLS for the lichess broadcasts: Mbed TLS (long term support branch), static, its libraries only.
    FetchContent_Declare(mbedtls
        URL https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-4.1.2/mbedtls-4.1.2.tar.bz2
        URL_HASH SHA256=392215e5e4846df04e2f4c4516079303bd73edde837d8f3e68fb4d4d7ddf0126
        PATCH_COMMAND ${FCG_PATCH_mbedtls})
    set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
    set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
    set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
    set(TF_PSA_CRYPTO_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
    set(DISABLE_PACKAGE_CONFIG_AND_INSTALL ON CACHE BOOL "" FORCE)
    # Thread-safe: the lichess relay and the SSH tunnel use it at the same time.
    set(TF_PSA_CRYPTO_USER_CONFIG_FILE ${CMAKE_CURRENT_SOURCE_DIR}/cmake/tf_psa_crypto_user_config.h
        CACHE FILEPATH "" FORCE)
    set(LINK_WITH_PTHREAD ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(mbedtls)

    # SSH for the web page's tunnel: libssh2 (BSD-3-Clause), compiled here with a cryptography backend of our own on
    # Mbed TLS 4's PSA API (gui/libssh2-psa): its released versions do not build with Mbed TLS 4. A commit of its
    # master branch, the latest when this was written. Patched: a channel's data packets are appended to the one it
    # holds for the channel, so that what it keeps is about the bytes received, not a block of memory for each packet
    # however small; a forwarded connection's window, which bounds what each viewer makes it hold, is 128 KiB instead
    # of 2 MiB; a session whose connection is over can be freed whole, though a packet was left half sent (see
    # cmake/patch_libssh2.cmake). The tunnel does not compile with libssh2's sources not patched so
    # (FETCHCONTENT_SOURCE_DIR_LIBSSH2 included).
    FetchContent_Declare(libssh2
        URL https://github.com/libssh2/libssh2/archive/e75fa9a539d21e82d4920c126662e36984e97d61.tar.gz
        URL_HASH SHA256=3d4fd0016ec56945f911fd223a43d048622f80c4510cdf3e73de6e47a31c3b1b
        PATCH_COMMAND ${FCG_PATCH_libssh2}
        SOURCE_SUBDIR fcg-no-cmake)
    FetchContent_MakeAvailable(libssh2)

    # Ed25519 signatures for the SSH client, which Mbed TLS 4 does not implement: Monocypher (CC0 or BSD-2-Clause,
    # audited by Cure53 in 2020), its core and its optional Ed25519 (SHA-512) compiled in. It signs with the user's
    # Ed25519 key and verifies a server's Ed25519 host key (gui/libssh2-psa).
    FetchContent_Declare(monocypher
        URL https://github.com/LoupVaillant/Monocypher/archive/refs/tags/4.0.2.tar.gz
        URL_HASH SHA256=bc1ca30b1b2654e4e7daf2492c0d204200e55137f23fda6b7142fd7d523bd6b4
        SOURCE_SUBDIR fcg-no-cmake)
    FetchContent_MakeAvailable(monocypher)

    # QR codes of the web page's public address: Nayuki's QR Code generator (MIT), its C++ version compiled in.
    FetchContent_Declare(qrcodegen
        URL https://github.com/nayuki/QR-Code-generator/archive/refs/tags/v1.8.0.tar.gz
        URL_HASH SHA256=2ec0a4d33d6f521c942eeaf473d42d5fe139abcfa57d2beffe10c5cf7d34ae60
        SOURCE_SUBDIR fcg-no-cmake)
    FetchContent_MakeAvailable(qrcodegen)

    # The translations: .po files read by tinygettext, UTF-8 only (no iconv).
    FetchContent_Declare(tinygettext
        GIT_REPOSITORY https://github.com/tinygettext/tinygettext.git
        GIT_TAG 0ebef71ef7aa07ec6d026164fbe9472e6f82a583)
    set(TINYGETTEXT_UTF8_ONLY ON CACHE BOOL "" FORCE)
    set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(tinygettext)

    add_library(imgui_lib STATIC
        ${imgui_SOURCE_DIR}/imgui.cpp
        ${imgui_SOURCE_DIR}/imgui_draw.cpp
        ${imgui_SOURCE_DIR}/imgui_tables.cpp
        ${imgui_SOURCE_DIR}/imgui_widgets.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer3.cpp
        ${implot_SOURCE_DIR}/implot.cpp
        ${implot_SOURCE_DIR}/implot_items.cpp
    )
    target_include_directories(imgui_lib PUBLIC
        ${imgui_SOURCE_DIR}
        ${imgui_SOURCE_DIR}/backends
        ${implot_SOURCE_DIR}
    )
    set_target_properties(imgui_lib PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
    # ImPlot instantiates every plot function for every numeric type unless told otherwise.
    target_compile_definitions(imgui_lib PUBLIC "IMPLOT_CUSTOM_NUMERIC_TYPES=(float)(double)" IMGUI_DISABLE_DEMO_WINDOWS)
    target_link_libraries(imgui_lib PUBLIC SDL3::SDL3-static)
    if(WIN32)
        target_link_libraries(imgui_lib PUBLIC opengl32)
    endif()

    # The 3D board: gui/src/board3d, a path tracer in OpenGL 3.3, and its pieces baked by tools/board3d/bake.cpp. Its
    # viewer (tools/board3d/viewer.cpp) reads the shaders from the sources, for working on them.
    file(GLOB FCG_BOARD3D_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/gui/src/board3d/*.cpp)
    option(FCG_BOARD3D_VIEWER "Build fcg-board3d, the 3D board's viewer" OFF)
    if(FCG_BOARD3D_VIEWER)
        add_executable(fcg-board3d ${CMAKE_CURRENT_SOURCE_DIR}/tools/board3d/viewer.cpp ${FCG_BOARD3D_SOURCES})
        target_compile_features(fcg-board3d PRIVATE cxx_std_20)
        target_include_directories(fcg-board3d PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/gui/src)
        target_include_directories(fcg-board3d SYSTEM PRIVATE ${stb_SOURCE_DIR})
        target_link_libraries(fcg-board3d PRIVATE imgui_lib)
        target_compile_definitions(fcg-board3d PRIVATE FCG_BOARD3D_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        target_compile_options(fcg-board3d PRIVATE -Wall -Wextra)
    endif()

    add_library(fcg_md4c STATIC ${md4c_SOURCE_DIR}/src/md4c.c)
    target_include_directories(fcg_md4c SYSTEM PUBLIC ${md4c_SOURCE_DIR}/src)

    # libssh2's sources, but its own cryptography backends: ours instead of its mbedtls.c (see libssh2_config.h).
    # The other backends' files compile to nothing without their define.
    set(FCG_LIBSSH2_SOURCES)
    foreach(file agent bcrypt_pbkdf chacha channel cipher-chachapoly comp crypt global hostkey keepalive kex knownhost
                 mac misc packet pem poly1305 publickey scp session sftp transport userauth userauth_kbd_packet version)
        list(APPEND FCG_LIBSSH2_SOURCES ${libssh2_SOURCE_DIR}/src/${file}.c)
    endforeach()
    add_library(fcg_monocypher STATIC ${monocypher_SOURCE_DIR}/src/monocypher.c
                ${monocypher_SOURCE_DIR}/src/optional/monocypher-ed25519.c)
    target_include_directories(fcg_monocypher SYSTEM PUBLIC ${monocypher_SOURCE_DIR}/src
                               ${monocypher_SOURCE_DIR}/src/optional)
    add_library(fcg_libssh2 STATIC ${FCG_LIBSSH2_SOURCES} ${CMAKE_CURRENT_SOURCE_DIR}/gui/libssh2-psa/mbedtls_psa.c)
    target_include_directories(fcg_libssh2 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/gui/libssh2-psa ${libssh2_SOURCE_DIR}/src)
    target_include_directories(fcg_libssh2 SYSTEM PUBLIC ${libssh2_SOURCE_DIR}/include)
    # LIBSSH2DEBUG for libssh2_trace(): the tunnel reads libssh2's errors as they come, the first one often the only
    # one to tell why a call failed (a host key's signature, say). Nothing is traced but the errors.
    target_compile_definitions(fcg_libssh2 PRIVATE HAVE_CONFIG_H LIBSSH2_MBEDTLS LIBSSH2_MBEDTLS_H LIBSSH2DEBUG)
    set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/gui/libssh2-psa/mbedtls_psa.c PROPERTIES
                                COMPILE_OPTIONS "-Wall;-Wextra")
    target_link_libraries(fcg_libssh2 PRIVATE tfpsacrypto fcg_monocypher)
    if(WIN32)
        target_link_libraries(fcg_libssh2 PUBLIC ws2_32)
    endif()

    # Piece artwork, embedded as string literals: the piece sets of gui/assets/pieces (their authors and licenses in
    # gui/assets/ATTRIBUTION.md), the default one first.
    set(FCG_PIECE_SETS cburnett chessnut celtic fantasy)
    set(FCG_ASSET_CPP ${CMAKE_CURRENT_BINARY_DIR}/generated/piece_svgs.cpp)
    set(FCG_PIECE_SVGS)
    foreach(set ${FCG_PIECE_SETS})
        file(GLOB svgs ${CMAKE_CURRENT_SOURCE_DIR}/gui/assets/pieces/${set}/*.svg)
        list(APPEND FCG_PIECE_SVGS ${svgs})
    endforeach()
    string(REPLACE ";" "|" FCG_PIECE_SET_LIST "${FCG_PIECE_SETS}")
    add_custom_command(
        OUTPUT ${FCG_ASSET_CPP}
        COMMAND ${CMAKE_COMMAND} -DOUT=${FCG_ASSET_CPP}
                -DDIR=${CMAKE_CURRENT_SOURCE_DIR}/gui/assets/pieces
                "-DSETS=${FCG_PIECE_SET_LIST}"
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_pieces.cmake
        DEPENDS ${FCG_PIECE_SVGS} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_pieces.cmake
        COMMENT "Embedding piece SVGs"
        VERBATIM)

    # The fonts, embedded as byte arrays.
    set(FCG_FONT_CPPS)
    foreach(font IN ITEMS "inter_regular|${inter_SOURCE_DIR}/extras/ttf/Inter-Regular.ttf"
                          "inter_semibold|${inter_SOURCE_DIR}/extras/ttf/Inter-SemiBold.ttf"
                          "inter_italic|${inter_SOURCE_DIR}/extras/ttf/Inter-Italic.ttf"
                          "lucide_icons|${lucide_SOURCE_DIR}/font/lucide.ttf")
        string(REPLACE "|" ";" font "${font}")
        list(GET font 0 symbol)
        list(GET font 1 ttf)
        set(cpp ${CMAKE_CURRENT_BINARY_DIR}/generated/${symbol}.cpp)
        add_custom_command(
            OUTPUT ${cpp}
            COMMAND ${CMAKE_COMMAND} -DIN=${ttf} -DOUT=${cpp} -DSYMBOL=${symbol}
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_binary.cmake
            DEPENDS ${ttf} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_binary.cmake
            COMMENT "Embedding ${symbol}")
        list(APPEND FCG_FONT_CPPS ${cpp})
    endforeach()

    # The 3D board's shaders and pieces, embedded as byte arrays.
    set(FCG_BOARD3D_CPPS)
    foreach(asset IN ITEMS "board3d_trace|gui/src/board3d/shaders/trace.frag"
                           "board3d_prepare|gui/src/board3d/shaders/prepare.frag"
                           "board3d_atrous|gui/src/board3d/shaders/atrous.frag"
                           "board3d_display|gui/src/board3d/shaders/display.frag"
                           "board3d_pieces|gui/assets/board3d/pieces.bin")
        string(REPLACE "|" ";" asset "${asset}")
        list(GET asset 0 symbol)
        list(GET asset 1 file)
        set(file ${CMAKE_CURRENT_SOURCE_DIR}/${file})
        set(cpp ${CMAKE_CURRENT_BINARY_DIR}/generated/${symbol}.cpp)
        add_custom_command(
            OUTPUT ${cpp}
            COMMAND ${CMAKE_COMMAND} -DIN=${file} -DOUT=${cpp} -DSYMBOL=${symbol}
                    -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_binary.cmake
            DEPENDS ${file} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_binary.cmake
            COMMENT "Embedding ${symbol}")
        list(APPEND FCG_BOARD3D_CPPS ${cpp})
    endforeach()

    # The translations, embedded with their language codes (gui/i18n/<code>.po).
    file(GLOB FCG_PO_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/gui/i18n/*.po)
    set(FCG_PO_CPP ${CMAKE_CURRENT_BINARY_DIR}/generated/translations.cpp)
    string(REPLACE ";" "|" FCG_PO_LIST "${FCG_PO_FILES}")
    add_custom_command(
        OUTPUT ${FCG_PO_CPP}
        COMMAND ${CMAKE_COMMAND} -DOUT=${FCG_PO_CPP} "-DFILES=${FCG_PO_LIST}"
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_po.cmake
        DEPENDS ${FCG_PO_FILES} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_po.cmake
        COMMENT "Embedding translations"
        VERBATIM)

    # The user guide, its translations and its pictures (docs/guide.md, docs/guide.<code>.md), embedded under their
    # names: the guide panel shows them, for the version that runs, without a network.
    file(GLOB FCG_GUIDES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/docs/guide*.md)
    set(FCG_GUIDE_PICTURES screenshots/appearance.png)
    set(FCG_DOC_LIST "")
    set(FCG_DOC_DEPENDS "")
    foreach(guide IN LISTS FCG_GUIDES)
        get_filename_component(name ${guide} NAME)
        list(APPEND FCG_DOC_LIST "${name}=${guide}")
        list(APPEND FCG_DOC_DEPENDS ${guide})
    endforeach()
    foreach(picture IN LISTS FCG_GUIDE_PICTURES)
        list(APPEND FCG_DOC_LIST "${picture}=${CMAKE_CURRENT_SOURCE_DIR}/docs/${picture}")
        list(APPEND FCG_DOC_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/docs/${picture})
    endforeach()
    string(REPLACE ";" "|" FCG_DOC_LIST "${FCG_DOC_LIST}")
    set(FCG_DOC_CPP ${CMAKE_CURRENT_BINARY_DIR}/generated/docs.cpp)
    add_custom_command(
        OUTPUT ${FCG_DOC_CPP}
        COMMAND ${CMAKE_COMMAND} -DOUT=${FCG_DOC_CPP} "-DFILES=${FCG_DOC_LIST}"
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_docs.cmake
        DEPENDS ${FCG_DOC_DEPENDS} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_docs.cmake
        COMMENT "Embedding the guide"
        VERBATIM)

    file(GLOB FCG_GUI_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/gui/src/*.cpp)
    list(REMOVE_ITEM FCG_GUI_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/gui/src/main.cpp)

    # Everything except main(), so the unit tests can link it too.
    add_library(fcg_lib STATIC ${FCG_GUI_SOURCES} ${FCG_BOARD3D_SOURCES} ${FCG_ASSET_CPP} ${FCG_FONT_CPPS}
                ${FCG_BOARD3D_CPPS} ${FCG_PO_CPP} ${FCG_DOC_CPP} ${qrcodegen_SOURCE_DIR}/cpp/qrcodegen.cpp)
    target_compile_features(fcg_lib PUBLIC cxx_std_20)
    target_include_directories(fcg_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/gui/src)
    # Header-only libraries compiled in our files: their warnings are not ours to fix.
    target_include_directories(fcg_lib SYSTEM PUBLIC
        ${nanosvg_SOURCE_DIR}/src
        ${stb_SOURCE_DIR}
        ${qrcodegen_SOURCE_DIR}/cpp
    )
    target_compile_options(fcg_lib PRIVATE -Wall -Wextra)
    target_compile_definitions(fcg_lib PUBLIC FCG_VERSION="${PROJECT_VERSION}")
    target_link_libraries(fcg_lib PUBLIC fcg_tournament imgui_lib PRIVATE mbedtls fcg_libssh2 fcg_monocypher tinygettext fcg_md4c)
    if(WIN32)
        # shell32: the Recycle Bin (trash.cpp).
        target_link_libraries(fcg_lib PUBLIC ws2_32 shell32)
    elseif(APPLE)
        # The Trash (trash.cpp): NSFileManager, through the Objective-C runtime.
        target_link_libraries(fcg_lib PUBLIC "-framework Foundation" "-framework CoreFoundation" objc)
        # Keeping the machine awake while a tournament plays (keep_awake.cpp): an IOKit power assertion.
        target_link_libraries(fcg_lib PUBLIC "-framework IOKit")
    else()
        # libdbus loaded when needed (keep_awake.cpp).
        target_link_libraries(fcg_lib PUBLIC ${CMAKE_DL_LIBS})
    endif()

    set(FCG_PLATFORM_SOURCES "")
    if(WIN32)
        enable_language(RC)
        set(FCG_PLATFORM_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/gui/win/fastchess-gui.rc)
    elseif(APPLE)
        # The application's icon (written by the test "logo: the macOS icon is the logo drawn"), in the bundle.
        set(FCG_PLATFORM_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/gui/mac/fastchess-gui.icns)
        set_source_files_properties(${FCG_PLATFORM_SOURCES} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    endif()

    # On macOS an application bundle, fastchess-gui.app.
    add_executable(fastchess-gui WIN32 MACOSX_BUNDLE ${CMAKE_CURRENT_SOURCE_DIR}/gui/src/main.cpp
                   ${FCG_PLATFORM_SOURCES})
    target_link_libraries(fastchess-gui PRIVATE fcg_lib)
    if(WIN32)
        target_link_options(fastchess-gui PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
    if(APPLE)
        set_target_properties(fastchess-gui PROPERTIES
            MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/gui/mac/Info.plist.in
            MACOSX_BUNDLE_BUNDLE_NAME fastchess-gui
            MACOSX_BUNDLE_GUI_IDENTIFIER io.github.jromang.fastchess-gui
            MACOSX_BUNDLE_ICON_FILE fastchess-gui.icns
            MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
            MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION})
    endif()

    if(FCG_BUILD_TESTS)
        file(GLOB FCG_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/gui/tests/*.cpp)
        add_executable(fastchess-gui-tests ${FCG_TEST_SOURCES})
        # Mbed TLS too: the SSH tests play the server's part with its cryptography. And the libssh2 backend's
        # functions, which they call directly.
        target_link_libraries(fastchess-gui-tests PRIVATE fcg_lib mbedtls fcg_libssh2 fcg_monocypher)
        target_include_directories(fastchess-gui-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/gui/libssh2-psa)
        target_include_directories(fastchess-gui-tests SYSTEM PRIVATE ${libssh2_SOURCE_DIR}/src)
        # A WinBoard engine for the tests of the adapter.
        add_executable(fcg_wb_mover ${CMAKE_CURRENT_SOURCE_DIR}/gui/tests/mock/wb_mover.cpp)
        set_target_properties(fcg_wb_mover PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
        if(WIN32)
            target_link_options(fcg_wb_mover PRIVATE -static -static-libgcc -static-libstdc++)
        endif()

        # The program itself too: the tests start tournament processes (--run ... --control stdio).
        add_dependencies(fastchess-gui-tests fcg_random_mover fcg_wb_mover fastchess-gui)
        target_compile_definitions(fastchess-gui-tests PRIVATE FCG_RANDOM_MOVER="$<TARGET_FILE_NAME:fcg_random_mover>"
                                                              FCG_WB_MOVER="$<TARGET_FILE_NAME:fcg_wb_mover>"
                                                              FCG_GUI_PROGRAM="$<TARGET_FILE:fastchess-gui>"
                                                              FCG_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        if(WIN32)
            target_link_options(fastchess-gui-tests PRIVATE -static -static-libgcc -static-libstdc++)
        endif()
    endif()

    if(FCG_FUZZ)
        # What others send the program: a web request, the tunnel server's text, a TLCS datagram, a PGN book (to
        # Polyglot), an EPD book or suite; and what fastchess' own readers take of them through the program: a PGN
        # book, an engine's info line. Each target fuzz_<name> from fuzz/<name>.cpp, its seeds in fuzz/corpus/<name>.
        foreach(name web_request tunnel_text tlcs_message pgn_book epd_book app_pgn engine_info)
            add_executable(fuzz_${name} ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/${name}.cpp
                                        ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/version.cpp)
            target_link_libraries(fuzz_${name} PRIVATE fcg_lib)
            target_link_options(fuzz_${name} PRIVATE -fsanitize=fuzzer)
        endforeach()
    endif()
endif()

# cmake --build build --target check: the test programs built, then their test cases run side by side, each in a
# process of its own (tools/run_tests.py; its options there for a part of them only).
if(FCG_BUILD_TESTS AND NOT CMAKE_CROSSCOMPILING)
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        set(FCG_TEST_PROGRAMS fcg-tournament-tests)
        if(FCG_BUILD_GUI)
            list(PREPEND FCG_TEST_PROGRAMS fastchess-gui-tests)
        endif()
        set(FCG_TEST_FILES)
        foreach(program IN LISTS FCG_TEST_PROGRAMS)
            list(APPEND FCG_TEST_FILES $<TARGET_FILE:${program}>)
        endforeach()
        add_custom_target(check
            COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/tools/run_tests.py ${FCG_TEST_FILES}
            DEPENDS ${FCG_TEST_PROGRAMS}
            USES_TERMINAL
            COMMENT "Running the tests")
    endif()
endif()
