cmake_minimum_required(VERSION 3.16)
project(nsmb-recomp LANGUAGES C CXX)

# The version shown in the log and, later, the launcher and the updater.
set(NSMB_VERSION "0.1.0")
# A letter for each playtest build between releases (shown in the window title), so a new one is easy to tell apart.
set(NSMB_PLAYTEST "v")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

# The melonDS core is the hardware: its own frontend, JIT, GDB stub and OpenGL
# renderer are not built.
set(BUILD_QT_SDL OFF CACHE BOOL "" FORCE)
set(ENABLE_OGLRENDERER OFF CACHE BOOL "" FORCE)
set(ENABLE_JIT OFF CACHE BOOL "" FORCE)
set(ENABLE_GDBSTUB OFF CACHE BOOL "" FORCE)
set(ENABLE_LTO_RELEASE OFF CACHE BOOL "" FORCE)
add_subdirectory(melonDS EXCLUDE_FROM_ALL)

find_package(SDL2 REQUIRED)
find_package(ZLIB REQUIRED)
find_package(Threads REQUIRED)
find_package(OpenGL REQUIRED)

# The build's commit and date, for the log.
find_package(Git QUIET)
set(NSMB_BUILD_COMMIT "unknown")
if(GIT_FOUND)
    execute_process(COMMAND ${GIT_EXECUTABLE} rev-parse --short HEAD WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                    OUTPUT_VARIABLE NSMB_BUILD_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(NOT NSMB_BUILD_COMMIT)
        set(NSMB_BUILD_COMMIT "unknown")
    endif()
endif()
string(TIMESTAMP NSMB_BUILD_DATE "%Y-%m-%d" UTC)
configure_file(runtime/build_info.h.in ${CMAKE_CURRENT_BINARY_DIR}/build_info.h @ONLY)

# Dear ImGui (MIT, third_party/imgui): the launcher and the in-game menu.
add_library(imgui STATIC
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/backends/imgui_impl_sdl2.cpp
    third_party/imgui/backends/imgui_impl_opengl3.cpp)
target_include_directories(imgui PUBLIC third_party/imgui)
target_link_libraries(imgui PUBLIC SDL2::SDL2)

# The game itself: src/ and pc/game, compiled for this computer by tools/pc/build.py. It goes into the program as it is.
get_filename_component(NSMB_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/.. ABSOLUTE)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_target(game-program ALL
    COMMAND ${Python3_EXECUTABLE} ${NSMB_ROOT}/tools/pc/build.py -o ${CMAKE_CURRENT_BINARY_DIR}/game.elf
    BYPRODUCTS ${CMAKE_CURRENT_BINARY_DIR}/game.elf
    WORKING_DIRECTORY ${NSMB_ROOT} USES_TERMINAL)

# Runs the game without a window (for work on pc/host and pc/game).
add_executable(boot-test EXCLUDE_FROM_ALL host/boot_test.cpp host/game_host.cpp frontend/platform.cpp)
target_include_directories(boot-test PRIVATE melonDS/src frontend host)
target_link_libraries(boot-test PRIVATE core ZLIB::ZLIB Threads::Threads)
target_link_options(boot-test PRIVATE -static-libgcc -static-libstdc++)

if(NSMB_WHOLE_PROGRAM)
add_executable(nsmb-recomp
    frontend/main.cpp
    frontend/platform.cpp
    frontend/setup.cpp
    frontend/ui.cpp
    frontend/hotkeys.cpp
    frontend/savestate.cpp
    runtime/rc_host.cpp
    runtime/crash.cpp
    render/capture.cpp
    game/widescreen.cpp
    game/state.cpp
    game/title.cpp
    game/level.cpp
    game/bottom.cpp
    render/gl_renderer.cpp
    render/gl3d.cpp
    render/overlay.cpp
    melonDS/src/OpenGLSupport.cpp
    melonDS/src/frontend/glad/glad.c
    runtime/log.c)
target_include_directories(nsmb-recomp PRIVATE melonDS/src frontend runtime render game ${CMAKE_CURRENT_BINARY_DIR})
# melonDS's GL code includes its GL loader through this (PlatformOGL.h).
target_compile_definitions(nsmb-recomp PRIVATE "MELONDS_GL_HEADER=\"frontend/glad/glad.h\"")
if(TARGET SDL2::SDL2main)
    target_link_libraries(nsmb-recomp PRIVATE SDL2::SDL2main)
endif()
target_link_libraries(nsmb-recomp PRIVATE core imgui SDL2::SDL2 ZLIB::ZLIB Threads::Threads OpenGL::GL)
if(WIN32)
    # the ROM's file dialog, opening the user folder
    target_link_libraries(nsmb-recomp PRIVATE comdlg32 shell32)
endif()
if(NOT WIN32)
    target_link_libraries(nsmb-recomp PRIVATE ${CMAKE_DL_LIBS})
endif()
if(WIN32)
    # A window program: no console opens with it (the log is user/logs; from a console, main()
    # sends what it prints there).
    set_target_properties(nsmb-recomp PROPERTIES WIN32_EXECUTABLE TRUE)
endif()
if(MINGW)
    # One program with no MSYS2 DLLs beside it for the C and C++ runtimes.
    target_link_options(nsmb-recomp PRIVATE -static-libgcc -static-libstdc++)
endif()

# rc_layout.h for tools/recomp.py: where this build's melonDS keeps what the game library reads.
add_custom_command(TARGET nsmb-recomp POST_BUILD
    COMMAND $<TARGET_FILE:nsmb-recomp> --write-layout ${CMAKE_CURRENT_BINARY_DIR}/rc_layout.h
    COMMENT "Writing rc_layout.h")
endif()
