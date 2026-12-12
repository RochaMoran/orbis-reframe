# CMake toolchain for the Windows build: Windows x64 (UCRT) programs
# cross-compiled on Linux with Debian's MinGW-w64 GCC (g++-mingw-w64-ucrt64)
# against MSYS2's UCRT64 libraries unpacked into a sysroot
# (scripts/windows_sysroot.py), with Qt's host tools of the same Qt version
# (scripts/build_qt_host_tools.sh). scripts/build.sh --windows sets it up;
# docs/dev-environment.md, "The Windows build".
#
#   ORBIS_WINDOWS_SYSROOT   the sysroot (default third_party/windows/sysroot)
#   QT_HOST_PATH            the host tools (default third_party/windows/qt-host-*)
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)

set(_orbis_root "${CMAKE_CURRENT_LIST_DIR}/..")
cmake_path(NORMAL_PATH _orbis_root)
if(NOT ORBIS_WINDOWS_SYSROOT)
    set(ORBIS_WINDOWS_SYSROOT "${_orbis_root}third_party/windows/sysroot")
endif()
if(NOT QT_HOST_PATH)
    file(GLOB _orbis_qt_host LIST_DIRECTORIES true "${_orbis_root}third_party/windows/qt-host-*")
    if(_orbis_qt_host)
        list(SORT _orbis_qt_host COMPARE NATURAL ORDER DESCENDING)
        list(GET _orbis_qt_host 0 QT_HOST_PATH)
    endif()
endif()
# Try-compiles run in their own projects: hand these on.
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES ORBIS_WINDOWS_SYSROOT QT_HOST_PATH)

set(CMAKE_C_COMPILER x86_64-w64-mingw32ucrt-gcc)
set(CMAKE_CXX_COMPILER x86_64-w64-mingw32ucrt-g++)
set(CMAKE_RC_COMPILER x86_64-w64-mingw32ucrt-windres)

# The sysroot, and third_party/ for what's built for Windows from source
# (ncnn: NCNN_ROOT points into it).
set(CMAKE_FIND_ROOT_PATH "${ORBIS_WINDOWS_SYSROOT}/ucrt64" "${_orbis_root}third_party")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER) # glslangValidator is the host's
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# FFmpeg is found through pkg-config: the sysroot's .pc files, located by
# where they are (MSYS2's say prefix=/ucrt64). PKG_CONFIG_PATH, searched
# first, points at our own FFmpeg (scripts/build_ffmpeg.sh --windows).
set(ENV{PKG_CONFIG_LIBDIR} "${ORBIS_WINDOWS_SYSROOT}/ucrt64/lib/pkgconfig")
set(PKG_CONFIG_ARGN --define-prefix)

set(QT_HOST_PATH_CMAKE_DIR "${QT_HOST_PATH}/lib/cmake")

# Tests and build-time helpers run under Wine.
set(CMAKE_CROSSCOMPILING_EMULATOR "${_orbis_root}scripts/wine_run.sh")
