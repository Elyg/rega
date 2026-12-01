cmake_minimum_required(VERSION 3.25)

# Version comes only from git tags (vX.Y.Z); "dev" when untagged.
execute_process(COMMAND git describe --tags --abbrev=0
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    OUTPUT_VARIABLE _GIT_TAG OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
string(REGEX REPLACE "^v" "" _APP_VERSION "${_GIT_TAG}")
if(DEFINED REGA_VERSION)
    set(_APP_VERSION "${REGA_VERSION}") # nix builds have no .git
elseif(NOT _APP_VERSION)
    set(_APP_VERSION "dev")
endif()
set(PROJECT_VERSION_STRING "${_APP_VERSION}")

project(rega LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF) # -std=c++20, not gnu++20
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(REGA_BUILD_TESTS "Build unit tests" ON)
# rega --gui: the same app in a window of its own (SDL3). Off for the static
# musl build, which can't load a display's libraries.
option(REGA_GUI "Build the --gui window (SDL3)" ON)

# Dependencies come from conan (dev) or nixpkgs (nix build); target names differ slightly.
find_package(ftxui REQUIRED)
find_package(spdlog REQUIRED)
find_package(OpenEXR REQUIRED)
find_package(ZLIB REQUIRED)
find_package(libdeflate REQUIRED)
find_package(TIFF REQUIRED)
find_package(CLI11 REQUIRED)
find_package(OpenColorIO REQUIRED)
find_package(Threads REQUIRED)
# FFmpeg: conan's CMake targets, else pkg-config (nixpkgs). --static flags either way:
# nix/package.nix builds the same trimmed FFmpeg for shared and static alike.
find_package(ffmpeg QUIET COMPONENTS avformat avcodec swscale avutil)
if(TARGET ffmpeg::avformat)
    set(REGA_FFMPEG ffmpeg::avformat ffmpeg::avcodec ffmpeg::swscale ffmpeg::avutil)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(FFMPEG REQUIRED libavformat libavcodec libswscale libavutil)
    add_library(rega_ffmpeg INTERFACE)
    target_include_directories(rega_ffmpeg INTERFACE ${FFMPEG_INCLUDE_DIRS})
    # "-framework X" stays one item: split in two, CMake drops the repeated -framework.
    string(REPLACE "-framework;" "-framework " _FFMPEG_LINK "${FFMPEG_STATIC_LDFLAGS}")
    target_link_libraries(rega_ffmpeg INTERFACE ${_FFMPEG_LINK})
    set(REGA_FFMPEG rega_ffmpeg)
endif()
if(TARGET ftxui::ftxui)
    set(REGA_FTXUI ftxui::ftxui)
else()
    set(REGA_FTXUI ftxui::component ftxui::dom ftxui::screen)
endif()
# conan: libdeflate::libdeflate; libdeflate's own config: _static / _shared.
if(TARGET libdeflate::libdeflate)
    set(REGA_LIBDEFLATE libdeflate::libdeflate)
elseif(TARGET libdeflate::libdeflate_static)
    set(REGA_LIBDEFLATE libdeflate::libdeflate_static)
else()
    set(REGA_LIBDEFLATE libdeflate::libdeflate_shared)
endif()
find_package(stb QUIET)
if(NOT TARGET stb::stb)
    find_path(STB_INCLUDE_DIR stb_image.h PATH_SUFFIXES stb REQUIRED)
    add_library(stb::stb INTERFACE IMPORTED)
    target_include_directories(stb::stb INTERFACE ${STB_INCLUDE_DIR})
endif()
# nanosvg (SVG): header-only, its implementation compiled in SvgLoader.cpp. nixpkgs'
# also ships prebuilt libraries under another target name; only its headers are used.
find_package(nanosvg QUIET)
if(NOT TARGET nanosvg::nanosvg)
    find_path(NANOSVG_INCLUDE_DIR nanosvg.h PATH_SUFFIXES nanosvg REQUIRED)
    add_library(nanosvg::nanosvg INTERFACE IMPORTED)
    target_include_directories(nanosvg::nanosvg INTERFACE ${NANOSVG_INCLUDE_DIR})
endif()

configure_file(cmake/BuildInfo.h.in ${CMAKE_BINARY_DIR}/generated/BuildInfo.h @ONLY)

# Sources listed by hand (no globbing): adding a file means adding it here.
add_library(rega_core STATIC
    src/app/Annotations.cpp
    src/app/AnnotationsPane.cpp
    src/app/App.cpp
    src/app/AppContext.cpp
    src/app/ColourPane.cpp
    src/app/Browser.cpp
    src/app/FileWatcher.cpp
    src/app/FilesPane.cpp
    src/app/HelpKeys.cpp
    src/app/InspectorPane.cpp
    src/app/LayersPane.cpp
    src/app/LineEditor.cpp
    src/app/MetaPane.cpp
    src/app/Playbar.cpp
    src/app/Player.cpp
    src/app/Recent.cpp
    src/app/Sheet.cpp
    src/app/StartScreen.cpp
    src/app/Tour.cpp
    src/app/Tutorial.cpp
    src/app/Viewer.cpp
    src/app/ViewerState.cpp
    src/image/Colour.cpp
    src/image/ExrLoader.cpp
    src/image/ImageBuffer.cpp
    src/image/ImageService.cpp
    src/image/Loader.cpp
    src/image/MovieLoader.cpp
    src/image/Overlay.cpp
    src/image/Render.cpp
    src/image/Sequence.cpp
    src/image/StbLoader.cpp
    src/image/SvgLoader.cpp
    src/image/TiffLoader.cpp
    src/term/BitmapSlot.cpp
    src/term/Caps.cpp
    src/term/Doctor.cpp
    src/term/ImageView.cpp
    src/term/Kitty.cpp
    src/term/LinkMeter.cpp
    src/term/Native.cpp
    src/term/Output.cpp
    src/util/Clipboard.cpp
    src/util/Fuzzy.cpp
    src/util/Log.cpp
    src/util/Parallel.cpp
    src/util/Paths.cpp
    src/util/Sandbox.cpp
    src/util/Tmux.cpp
    src/util/Ui.cpp)
target_include_directories(rega_core PUBLIC src ${CMAKE_BINARY_DIR}/generated)
target_link_libraries(rega_core PUBLIC
    ${REGA_FTXUI} spdlog::spdlog OpenEXR::OpenEXR OpenColorIO::OpenColorIO
    stb::stb nanosvg::nanosvg TIFF::TIFF ZLIB::ZLIB ${REGA_FFMPEG}
    ${REGA_LIBDEFLATE} Threads::Threads)

if(MINGW)
    # One rega.exe with nothing beside it: libc++, libunwind and winpthreads in it.
    # bcrypt: minizip-ng's (through OCIO), which its conan package doesn't list.
    target_link_options(rega_core INTERFACE -static)
    target_link_libraries(rega_core PUBLIC bcrypt)
endif()

add_executable(rega src/main.cpp)
target_link_libraries(rega PRIVATE rega_core CLI11::CLI11)

if(REGA_GUI)
    find_package(SDL3 REQUIRED CONFIG)
    # nixpkgs: SDL3::SDL3 (shared); conan: SDL3::SDL3-static as well.
    if(TARGET SDL3::SDL3-static)
        set(REGA_SDL3 SDL3::SDL3-static)
    else()
        set(REGA_SDL3 SDL3::SDL3)
    endif()
    include(cmake/Embed.cmake)
    rega_embed(${CMAKE_BINARY_DIR}/generated/Fonts.cpp
        FONT_REGULAR ${CMAKE_SOURCE_DIR}/assets/fonts/JetBrainsMonoNL-Regular.ttf
        FONT_BOLD ${CMAKE_SOURCE_DIR}/assets/fonts/JetBrainsMonoNL-Bold.ttf
        ICON_PNG ${CMAKE_SOURCE_DIR}/assets/icons/rega.png)
    add_library(rega_gui STATIC
        src/gui/Font.cpp
        src/gui/Gui.cpp
        src/gui/Input.cpp
        src/gui/Settings.cpp
        ${CMAKE_BINARY_DIR}/generated/Fonts.cpp)
    target_link_libraries(rega_gui PUBLIC rega_core ${REGA_SDL3})
    target_compile_definitions(rega PRIVATE REGA_GUI=1)
    target_link_libraries(rega PRIVATE rega_gui)
    if(WIN32)
        # A window, never a console: --help / --version attach to the one
        # they were typed in (main.cpp).
        set_target_properties(rega PROPERTIES WIN32_EXECUTABLE TRUE)
        # The exe's icon (Explorer, the taskbar, the Start menu).
        enable_language(RC)
        configure_file(cmake/rega.rc.in ${CMAKE_BINARY_DIR}/generated/rega.rc @ONLY)
        target_sources(rega PRIVATE ${CMAKE_BINARY_DIR}/generated/rega.rc)
    endif()
endif()

# Only add the bucket render demo tool if the source file exists
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/bucket-render.cpp")
    add_executable(rega_buckets EXCLUDE_FROM_ALL tools/bucket-render.cpp)
    target_link_libraries(rega_buckets PRIVATE OpenEXR::OpenEXR)
endif()


if(REGA_BUILD_TESTS)
    find_package(GTest REQUIRED)
    enable_testing()
    add_executable(rega_tests
        tests/test_annotations.cpp
        tests/test_browser.cpp
        tests/test_colour.cpp
        tests/test_file_watcher.cpp
        tests/test_help_keys.cpp
        tests/test_image.cpp
        tests/test_line_editor.cpp
        tests/test_link_meter.cpp
        tests/test_log.cpp
        tests/test_movie.cpp
        tests/test_native.cpp
        tests/test_panes.cpp
        tests/test_playbar.cpp
        tests/test_player.cpp
        tests/test_sequence_kitty.cpp
        tests/test_sheet.cpp
        tests/test_start.cpp
        tests/test_tour.cpp
        tests/test_tutorial.cpp
        tests/test_util_ui.cpp
        tests/test_viewer.cpp)
    if(NOT WIN32)
        # The terminal's: tmux / OSC 52 copy, the seccomp sandbox, kitty's
        # file and shared-memory transfers. Windows has only the window.
        target_sources(rega_tests PRIVATE
            tests/test_clipboard.cpp
            tests/test_sandbox.cpp
            tests/test_tmux.cpp
            tests/test_transfer.cpp)
    endif()
    target_link_libraries(rega_tests PRIVATE rega_core GTest::gtest_main)
    if(REGA_GUI)
        target_sources(rega_tests PRIVATE tests/test_gui.cpp)
        target_link_libraries(rega_tests PRIVATE rega_gui)
    endif()
    target_compile_definitions(rega_tests PRIVATE
        REGA_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
    include(GoogleTest)
    # Cross-compiled (Windows from Linux): the tests can't run here to list
    # themselves at build time; ctest asks them on the machine that runs them.
    if(CMAKE_CROSSCOMPILING)
        gtest_discover_tests(rega_tests DISCOVERY_MODE PRE_TEST)
    else()
        gtest_discover_tests(rega_tests)
    endif()
endif()

# libFuzzer targets for the loaders, one per format (clang only): `just fuzz`.
option(REGA_BUILD_FUZZERS "Build the loader fuzz targets" OFF)
if(REGA_BUILD_FUZZERS)
    foreach(_ext exr tif png jpg svg mov)
        add_executable(rega_fuzz_${_ext} tests/fuzz/fuzz_loader.cpp)
        target_link_libraries(rega_fuzz_${_ext} PRIVATE rega_core)
        target_compile_definitions(rega_fuzz_${_ext} PRIVATE REGA_FUZZ_EXT=".${_ext}")
        target_compile_options(rega_fuzz_${_ext} PRIVATE -fsanitize=fuzzer,address,undefined)
        target_link_options(rega_fuzz_${_ext} PRIVATE -fsanitize=fuzzer,address,undefined)
    endforeach()
    # rega's own code instrumented too, so the fuzzer sees its coverage.
    target_compile_options(rega_core PUBLIC -fsanitize=fuzzer-no-link,address,undefined
        -fno-omit-frame-pointer -g)
    target_link_options(rega_core PUBLIC -fsanitize=address,undefined)
endif()

install(TARGETS rega RUNTIME DESTINATION bin)
