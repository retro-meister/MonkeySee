cmake_minimum_required(VERSION 3.16)
project(MonkeySee C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_library(monkeysee_core STATIC
    src/card.c
    src/replay.c
    src/iso.c
    src/stage.c
    src/models.c
    src/mathutil.c
    src/sim.c
    src/sim_ball.c
    src/sim_collide.c
    src/sim_stage.c
    src/sim_objects.c
    src/sim_camera.c
    src/recover.c
    src/jitter.c
    src/input.c
    src/motion.c
    src/sim_ape.c
    src/session.c
    src/playback.c
)

target_include_directories(monkeysee_core PUBLIC src)
add_executable(monkeysee src/main.c src/library.c src/video.c)
set(MONKEYSEE_VERSION "dev" CACHE STRING "Build number shown by the CLI and viewer")
target_compile_definitions(monkeysee PRIVATE MONKEYSEE_VERSION="${MONKEYSEE_VERSION}")
target_link_libraries(monkeysee PRIVATE monkeysee_core)

if(MSVC)
    target_compile_options(monkeysee_core PRIVATE /W4 /fp:precise)
    target_compile_options(monkeysee PRIVATE /W4)
    target_compile_definitions(monkeysee_core PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(monkeysee_core PRIVATE -Wall -Wextra -ffp-contract=off -fno-fast-math)
    target_compile_options(monkeysee PRIVATE -Wall -Wextra)
    if(NOT EMSCRIPTEN AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(i.86|x86|x86_64|AMD64|amd64)$" AND CMAKE_SIZEOF_VOID_P EQUAL 4)
        target_compile_options(monkeysee_core PRIVATE -msse2 -mfpmath=sse)
    endif()
    target_link_libraries(monkeysee_core PUBLIC m)
endif()

option(MONKEYSEE_DOLPHIN "Build the bundled headless Dolphin used by the video command" OFF)
set(DOLPHIN_CMAKE_ARGS "" CACHE STRING "Extra CMake arguments for the bundled Dolphin build")
if(MONKEYSEE_DOLPHIN)
    include(ExternalProject)
    if(WIN32)
        set(DOLPHIN_NOGUI DolphinNoGUI.exe)
    else()
        set(DOLPHIN_NOGUI dolphin-emu-nogui)
    endif()
    ExternalProject_Add(dolphin
        SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/dolphin
        BINARY_DIR ${CMAKE_CURRENT_BINARY_DIR}/dolphin
        CMAKE_ARGS -DCMAKE_BUILD_TYPE=Release -DENABLE_QT=OFF -DENABLE_NOGUI=ON -DENABLE_TESTS=OFF
                   -DENABLE_ANALYTICS=OFF -DENABLE_AUTOUPDATE=OFF -DENABLE_CLI_TOOL=OFF
                   -DUSE_RETRO_ACHIEVEMENTS=OFF -DUSE_DISCORD_PRESENCE=OFF
                   ${DOLPHIN_CMAKE_ARGS}
        BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --target dolphin-nogui --parallel
        BUILD_ALWAYS ON
        EXCLUDE_FROM_ALL ON
        INSTALL_COMMAND ${CMAKE_COMMAND} -E copy <BINARY_DIR>/Binaries/${DOLPHIN_NOGUI}
                        ${CMAKE_CURRENT_BINARY_DIR}
    )
endif()

option(MONKEYSEE_VIEWER "Build the Sokol playback viewer" ON)
if(MONKEYSEE_VIEWER)
    target_sources(monkeysee PRIVATE src/viewer.c src/browser.c src/settings.c src/native.c src/ui.c src/panel.c src/render.c src/stick_overlay.c src/offscreen.c src/sokol.c)
    target_include_directories(monkeysee PRIVATE third_party/sokol)
    target_compile_definitions(monkeysee PRIVATE MONKEYSEE_VIEWER SOKOL_NO_ENTRY)
    if(NOT EMSCRIPTEN)
        target_sources(monkeysee PRIVATE src/export.c)
        set(MONKEYSEE_ICON_PIXELS "${CMAKE_CURRENT_SOURCE_DIR}/assets/monkeysee-icon.rgba")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${MONKEYSEE_ICON_PIXELS}")
        file(READ "${MONKEYSEE_ICON_PIXELS}" MONKEYSEE_ICON_HEX HEX)
        string(LENGTH "${MONKEYSEE_ICON_HEX}" MONKEYSEE_ICON_LENGTH)
        if(NOT MONKEYSEE_ICON_LENGTH EQUAL 131072)
            message(FATAL_ERROR "Expected a 128x128 RGBA8 MonkeySee icon")
        endif()
        string(REPEAT "." 32 MONKEYSEE_ICON_ROW)
        string(REGEX REPLACE "(${MONKEYSEE_ICON_ROW})" "\\1\n" MONKEYSEE_ICON_HEX "${MONKEYSEE_ICON_HEX}")
        string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," MONKEYSEE_ICON_BYTES "${MONKEYSEE_ICON_HEX}")
        configure_file(src/app_icon.h.in generated/app_icon.h @ONLY)
        target_include_directories(monkeysee PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
    endif()
    if(EMSCRIPTEN)
        target_compile_definitions(monkeysee PRIVATE SOKOL_GLES3)
        target_link_options(monkeysee PRIVATE "-sUSE_WEBGL2=1" "-sALLOW_MEMORY_GROWTH=1" "-sSTACK_SIZE=1048576"
            "-sFORCE_FILESYSTEM=1" "-sEXPORTED_FUNCTIONS=_main,_native_web_files,_free"
            "-sEXPORTED_RUNTIME_METHODS=FS,stringToNewUTF8,UTF8ToString" "--shell-file=${CMAKE_CURRENT_SOURCE_DIR}/src/shell.html")
        set_target_properties(monkeysee PROPERTIES SUFFIX ".html")
        set_property(TARGET monkeysee APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/shell.html")
        configure_file(assets/monkeysee-icon.svg monkeysee-icon.svg COPYONLY)
        configure_file(assets/monkeysee-icon.ico monkeysee-icon.ico COPYONLY)
        add_custom_target(serve COMMAND ${EMSCRIPTEN_ROOT_PATH}/emrun --port 8000 $<TARGET_FILE:monkeysee>
                          DEPENDS monkeysee USES_TERMINAL)
    elseif(APPLE)
        enable_language(OBJC)
        set_source_files_properties(src/sokol.c src/offscreen.c src/native.c PROPERTIES LANGUAGE OBJC COMPILE_FLAGS "-fobjc-arc")
        target_compile_definitions(monkeysee PRIVATE SOKOL_METAL)
        target_link_libraries(monkeysee PRIVATE "-framework Cocoa" "-framework QuartzCore" "-framework Metal" "-framework MetalKit")
    elseif(WIN32)
        enable_language(RC)
        configure_file(assets/monkeysee-icon.rc.in generated/monkeysee-icon.rc @ONLY)
        set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/generated/monkeysee-icon.rc" PROPERTIES
            OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/monkeysee-icon.ico")
        target_sources(monkeysee PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated/monkeysee-icon.rc")
        target_compile_definitions(monkeysee PRIVATE SOKOL_D3D11)
        target_link_libraries(monkeysee PRIVATE d3d11 dxgi user32 gdi32 shell32 ole32 comdlg32)
    else()
        find_package(X11 REQUIRED)
        find_package(OpenGL REQUIRED)
        find_package(Threads REQUIRED)
        target_compile_definitions(monkeysee PRIVATE SOKOL_GLCORE)
        target_link_libraries(monkeysee PRIVATE X11::X11 X11::Xi X11::Xcursor OpenGL::GL Threads::Threads ${CMAKE_DL_LIBS})
    endif()
endif()
