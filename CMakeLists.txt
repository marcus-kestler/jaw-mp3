cmake_minimum_required(VERSION 3.22)
project(jaw-mp3 VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# libmp3lame
#
# Two ways in. A parent project that has already located LAME (this is built as a
# subproject of JAW AI, which needs the same library resolved for its own
# packaging steps) hands the answer down through these two cache variables, so the
# detection below is not repeated and cannot disagree with the parent's result.
# Standing alone, we find it ourselves: vcpkg's port exports a config package,
# Homebrew's does not.
# ---------------------------------------------------------------------------
set(JAWMP3_LAME_LIBRARY     "" CACHE FILEPATH "Path to libmp3lame (skips detection)")
set(JAWMP3_LAME_INCLUDE_DIR "" CACHE PATH     "Directory containing lame/lame.h (skips detection)")

if(JAWMP3_LAME_LIBRARY AND JAWMP3_LAME_INCLUDE_DIR)
    add_library(jawmp3_lame INTERFACE)
    target_link_libraries(jawmp3_lame INTERFACE "${JAWMP3_LAME_LIBRARY}")
    target_include_directories(jawmp3_lame INTERFACE "${JAWMP3_LAME_INCLUDE_DIR}")
elseif(WIN32)
    find_package(mp3lame CONFIG REQUIRED)
    add_library(jawmp3_lame INTERFACE)
    target_link_libraries(jawmp3_lame INTERFACE mp3lame::mp3lame)
else()
    find_library(JAWMP3_FOUND_LAME NAMES mp3lame libmp3lame
        HINTS /opt/homebrew/opt/lame/lib /opt/homebrew/lib
              /usr/local/opt/lame/lib   /usr/local/lib)
    find_path(JAWMP3_FOUND_LAME_INCLUDE NAMES lame/lame.h
        HINTS /opt/homebrew/opt/lame/include /opt/homebrew/include
              /usr/local/opt/lame/include   /usr/local/include)
    if(NOT JAWMP3_FOUND_LAME OR NOT JAWMP3_FOUND_LAME_INCLUDE)
        message(FATAL_ERROR "libmp3lame not found. Install it with: brew install lame")
    endif()
    add_library(jawmp3_lame INTERFACE)
    target_link_libraries(jawmp3_lame INTERFACE "${JAWMP3_FOUND_LAME}")
    target_include_directories(jawmp3_lame INTERFACE "${JAWMP3_FOUND_LAME_INCLUDE}")
endif()

add_executable(jaw-mp3 main.cpp)
target_link_libraries(jaw-mp3 PRIVATE jawmp3_lame)

if(MSVC)
    target_compile_options(jaw-mp3 PRIVATE /W4)
else()
    target_compile_options(jaw-mp3 PRIVATE -Wall -Wextra)
endif()

# No POST_BUILD DLL staging on Windows, deliberately. libmp3lame.dll has to sit
# beside this executable (there is no rpath; the loader searches the executable's
# own directory), but vcpkg's applocal deployment already puts it there when the
# exe is linked. $<TARGET_RUNTIME_DLLS:jaw-mp3> could not do the job anyway: vcpkg
# declares mp3lame::mp3lame as UNKNOWN IMPORTED pointing at the *import* library,
# which that generator expression cannot follow to a DLL, so it expands to nothing.
