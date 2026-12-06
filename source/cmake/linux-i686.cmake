# Toolchain file for the 32-bit x86 Linux build on a 64-bit x86 Linux system (multilib):
#   cmake -S source -B temp/out/cmake-linux -DCMAKE_TOOLCHAIN_FILE=source/cmake/linux-i686.cmake -DCMAKE_BUILD_TYPE=Release
# Needs gcc-multilib/g++-multilib (or clang) and the i386 SDL3 development files
# (Debian/Ubuntu: dpkg --add-architecture i386; apt install libsdl3-dev:i386 once packaged,
# otherwise SDL3 built with -m32 and installed into a prefix given as -DSDL3_DIR=<prefix>/lib/cmake/SDL3).
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR i686)
set(CMAKE_C_FLAGS_INIT "-m32")
set(CMAKE_CXX_FLAGS_INIT "-m32")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-m32")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-m32")
set(CMAKE_MODULE_LINKER_FLAGS_INIT "-m32")
# 32-bit libraries and their CMake/pkg-config files
set(CMAKE_LIBRARY_ARCHITECTURE i386-linux-gnu)
list(APPEND CMAKE_PREFIX_PATH /usr/lib/i386-linux-gnu/cmake /usr/lib32/cmake)
set(ENV{PKG_CONFIG_LIBDIR} "/usr/lib/i386-linux-gnu/pkgconfig:/usr/lib32/pkgconfig:/usr/share/pkgconfig")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
