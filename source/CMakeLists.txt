# The game as a 32-bit x86 program with the SDL3 host (source/host/host-platform-sdl.c), for Windows
# and Linux. See docs/building.md.
#
#   Windows:  cmake -S source -B temp/out/cmake-sdl -A Win32 -DSDL3_DIR=<SDL3 for x86>/cmake
#             cmake --build temp/out/cmake-sdl --config Release
#   Linux:    cmake -S source -B temp/out/cmake-linux -DCMAKE_TOOLCHAIN_FILE=source/cmake/linux-i686.cmake -DCMAKE_BUILD_TYPE=Release
#             cmake --build temp/out/cmake-linux
#
# Steps: SR (source/third_party/SR) translates the builder's own JA.EXE into an x86 listing, the patch
# scripts (source/patches, PowerShell 7) change it, NASM assembles it, the C host is compiled and
# everything is linked with libADLMIDI (source/third_party/libADLMIDI) and SDL3.
cmake_minimum_required(VERSION 3.21)
project(JaggedAllianceHost C CXX)

set(JA_EXE "" CACHE FILEPATH "The original JA.EXE (English GOG version 1.13). Default: $ENV{JA_EXE}, else D:/Games/Jagged Alliance/JA.EXE")
set(JA_SR_EXECUTABLE "" CACHE FILEPATH "An already built SR recompiler; empty: build it from source/third_party/SR")
option(JA_LISTING_EXTERNAL "Use the listing already in temp/out/ (made by source/build/build-and-probe.ps1) instead of making it" OFF)
set(JA_ADLMIDI_DIR "" CACHE PATH "An already built libADLMIDI (folder with the library); empty: build source/third_party/libADLMIDI")

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "The listing is 32-bit x86: configure a 32-bit build (Windows: -A Win32; Linux: -DCMAKE_TOOLCHAIN_FILE=source/cmake/linux-i686.cmake).")
endif()

set(SOURCE ${CMAKE_CURRENT_SOURCE_DIR})
get_filename_component(ROOT ${SOURCE} DIRECTORY)   # the repository: game/, temp/
set(HOST ${SOURCE}/host)
set(LISTING_SOURCE ${SOURCE}/listing)
set(SUPPORT ${SOURCE}/third_party/SR/SR/x86-support)
# The patch scripts read and write the listing in <repository>/out (fixed in every script).
set(LISTING ${ROOT}/temp/out)

if(WIN32)
    set(NASM_FORMAT win32)
    set(OBJ .obj)
else()
    set(NASM_FORMAT elf32)
    set(OBJ .o)
endif()

find_program(NASM_EXECUTABLE nasm HINTS ${SOURCE}/third_party/nasm REQUIRED)
find_program(PWSH_EXECUTABLE pwsh REQUIRED)
find_package(SDL3 3.4 REQUIRED CONFIG COMPONENTS SDL3)

# ---- SR, the static recompiler (runs on the build machine) ---------------------------------------
if(JA_SR_EXECUTABLE)
    set(SR_COMMAND ${JA_SR_EXECUTABLE})
    set(SR_DEPENDS ${JA_SR_EXECUTABLE})
elseif(NOT JA_LISTING_EXTERNAL)
    file(GLOB SR_SOURCES ${SOURCE}/third_party/SR/SR/*.c ${SOURCE}/third_party/SR/SR/*.cpp
                         ${SOURCE}/third_party/SR/SR/udis86-1.6/libudis86/*.c)
    add_executable(sr ${SR_SOURCES})
    target_include_directories(sr PRIVATE ${SOURCE}/third_party/SR/SR/udis86-1.6)
    set_target_properties(sr PROPERTIES CXX_STANDARD 20 OUTPUT_NAME SR RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/sr)
    if(MSVC)
        target_compile_definitions(sr PRIVATE _CRT_SECURE_NO_WARNINGS)
        target_compile_options(sr PRIVATE /EHsc)
    endif()
    set(SR_COMMAND $<TARGET_FILE:sr>)
    set(SR_DEPENDS sr)
endif()

# ---- the listing: SR + fix-ups + patches (source/build/build-and-probe.ps1 -ListingOnly) ------------
set(LISTING_FILES ${LISTING}/ja.asm ${LISTING}/seg01.inc ${LISTING}/seg02.inc)
if(NOT JA_LISTING_EXTERNAL)
    set(JA_EXE_PATH "${JA_EXE}")
    if(NOT JA_EXE_PATH)
        if(DEFINED ENV{JA_EXE})
            set(JA_EXE_PATH "$ENV{JA_EXE}")
        else()
            set(JA_EXE_PATH "D:/Games/Jagged Alliance/JA.EXE")
        endif()
    endif()
    if(NOT EXISTS "${JA_EXE_PATH}")
        message(FATAL_ERROR "JA.EXE not found at ${JA_EXE_PATH}; set -DJA_EXE=<path to your JA.EXE>.")
    endif()
    file(GLOB PATCH_SCRIPTS ${SOURCE}/patches/*)
    file(GLOB LISTING_PROFILE ${LISTING_SOURCE}/*)
    add_custom_command(
        OUTPUT ${LISTING_FILES}
        COMMAND ${CMAKE_COMMAND} -E env "JA_EXE=${JA_EXE_PATH}"
                ${PWSH_EXECUTABLE} -NoProfile -File ${SOURCE}/build/build-and-probe.ps1 -ListingOnly -SR ${SR_COMMAND}
        DEPENDS ${SR_DEPENDS} ${PATCH_SCRIPTS} ${LISTING_PROFILE} ${SOURCE}/build/build-and-probe.ps1 "${JA_EXE_PATH}"
        COMMENT "Translating JA.EXE and applying the patches"
        VERBATIM)
endif()

# ---- NASM ---------------------------------------------------------------------------------------------
# The listing and startup.asm name their C counterparts with the Win32 leading underscore
# (_HostTickImpl, _guest_entry). For ELF, a pre-included file maps each such name to the plain C name.
set(ASM_FLAGS -I${SUPPORT}/ -I${LISTING_SOURCE}/)
set(NAME_DEPENDS)
if(NASM_FORMAT STREQUAL "elf32")
    set(ELF_NAMES ${CMAKE_BINARY_DIR}/elf-names.inc)
    add_custom_command(
        OUTPUT ${ELF_NAMES}
        COMMAND ${CMAKE_COMMAND} -DOUTPUT=${ELF_NAMES}
                "-DINPUTS=${LISTING}/ja.asm;${LISTING}/seg01.inc;${LISTING}/seg02.inc;${LISTING_SOURCE}/extern.inc;${HOST}/startup.asm"
                -P ${SOURCE}/cmake/elf-names.cmake
        DEPENDS ${LISTING_FILES} ${HOST}/startup.asm ${LISTING_SOURCE}/extern.inc ${SOURCE}/cmake/elf-names.cmake
        COMMENT "Mapping Win32 symbol names to ELF names"
        VERBATIM)
    list(APPEND ASM_FLAGS -P${ELF_NAMES})
    set(NAME_DEPENDS ${ELF_NAMES})
endif()

function(assemble output source optimise)
    add_custom_command(
        OUTPUT ${output}
        COMMAND ${NASM_EXECUTABLE} ${optimise} -f ${NASM_FORMAT} ${ASM_FLAGS} -o ${output} ${source}
        DEPENDS ${source} ${NAME_DEPENDS} ${ARGN}
        WORKING_DIRECTORY ${LISTING}
        COMMENT "Assembling ${source}"
        VERBATIM)
endfunction()

set(ASM_OBJECTS ${CMAKE_BINARY_DIR}/ja${OBJ} ${CMAKE_BINARY_DIR}/startup${OBJ})
assemble(${CMAKE_BINARY_DIR}/ja${OBJ} ${LISTING}/ja.asm -O1 ${LISTING_FILES} ${LISTING_SOURCE}/extern.inc
         ${LISTING_SOURCE}/misc.inc ${LISTING_SOURCE}/macros.inc)
assemble(${CMAKE_BINARY_DIR}/startup${OBJ} ${HOST}/startup.asm -Ox)
foreach(part asm_int asm_inout asm_movmem)
    assemble(${CMAKE_BINARY_DIR}/${part}${OBJ} ${SUPPORT}/${part}.asm -Ox)
    list(APPEND ASM_OBJECTS ${CMAKE_BINARY_DIR}/${part}${OBJ})
endforeach()
set_source_files_properties(${ASM_OBJECTS} PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)

# ---- libADLMIDI (music) ----------------------------------------------------------------------------
if(JA_ADLMIDI_DIR)
    find_library(ADLMIDI_LIBRARY ADLMIDI PATHS ${JA_ADLMIDI_DIR} NO_DEFAULT_PATH REQUIRED)
    add_library(ADLMIDI UNKNOWN IMPORTED)
    set_target_properties(ADLMIDI PROPERTIES IMPORTED_LOCATION ${ADLMIDI_LIBRARY}
                          INTERFACE_INCLUDE_DIRECTORIES ${SOURCE}/third_party/libADLMIDI/include)
else()
    # the options of the build in use since 2026-11-28 (source/build/build-adlmidi.cmd)
    set(libADLMIDI_SHARED ON CACHE BOOL "" FORCE)
    set(libADLMIDI_STATIC OFF CACHE BOOL "" FORCE)
    foreach(emulator DOSBOX ESFMU JAVA MAME OPAL)
        set(USE_${emulator}_EMULATOR OFF CACHE BOOL "" FORCE)
    endforeach()
    set(WITH_MIDIPLAY OFF CACHE BOOL "" FORCE)
    set(WITH_VLC_PLUGIN OFF CACHE BOOL "" FORCE)
    add_subdirectory(${SOURCE}/third_party/libADLMIDI ${CMAKE_BINARY_DIR}/adlmidi EXCLUDE_FROM_ALL)
endif()

# ---- the host ------------------------------------------------------------------------------------
set(HOST_SOURCE_LIST "${SOURCE}/build/host-sources.txt")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${HOST_SOURCE_LIST}")
file(STRINGS "${HOST_SOURCE_LIST}" HOST_SOURCES)
list(APPEND HOST_SOURCES host-platform-sdl.c)
if(WIN32)
    list(APPEND HOST_SOURCES host-platform-os-win32.c japlus.rc)
else()
    list(APPEND HOST_SOURCES host-platform-os-posix.c)
endif()
list(TRANSFORM HOST_SOURCES PREPEND ${HOST}/)

file(GLOB LUA_SOURCES CONFIGURE_DEPENDS "${SOURCE}/third_party/lua/*.c")
add_executable(ja-host WIN32 ${HOST_SOURCES} ${LUA_SOURCES} ${ASM_OBJECTS})
target_include_directories(ja-host PRIVATE ${HOST} ${SOURCE}/third_party/libADLMIDI/include)
target_link_libraries(ja-host PRIVATE SDL3::SDL3 ADLMIDI)
if(MSVC)
    target_link_options(ja-host PRIVATE /MANIFEST:NO)   # japlus.rc brings its own (japlus.manifest)
endif()
if(UNIX)
    target_link_libraries(ja-host PRIVATE m)
endif()
set_target_properties(ja-host PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)

# The commit count used for the build suffix is captured when CMake configures.
# -DJA_BUILD_NUMBER=<n> overrides the commit count.
if(NOT DEFINED JA_BUILD_NUMBER)
    set(JA_BUILD_NUMBER 0)
    find_package(Git QUIET)
    if(GIT_FOUND)
        execute_process(COMMAND ${GIT_EXECUTABLE} -C ${ROOT} rev-list --count HEAD
                        OUTPUT_VARIABLE JA_GIT_COUNT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        if(JA_GIT_COUNT MATCHES "^[0-9]+$")
            set(JA_BUILD_NUMBER ${JA_GIT_COUNT})
        endif()
    endif()
endif()
target_compile_definitions(ja-host PRIVATE JA_BUILD_NUMBER=${JA_BUILD_NUMBER})

if(MSVC)
    target_compile_options(ja-host PRIVATE /W4 /O2)
    set_property(TARGET ja-host PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")
    # As source/build/build-host.cmd: preferred base, no SafeSEH (NASM objects), the translated code
    # section writable, main() as the entry of a window program.
    target_link_options(ja-host PRIVATE /BASE:0x10000000 /SAFESEH:NO /SECTION:cseg01,ERW
                        /ENTRY:mainCRTStartup /MAP:$<TARGET_FILE_DIR:ja-host>/ja-host.map)
    # user32 ... winmm: the Windows OS layer (host-platform-os-win32.c: dialogs, shell, registry, timer resolution)
    target_link_libraries(ja-host PRIVATE user32 shell32 advapi32 gdi32 ole32 uuid winmm)
elseif(WIN32)
    message(FATAL_ERROR "On Windows the build is tested with MSVC (Visual Studio, -A Win32) only.")
else()
    # Linux, as SR's own Linux runtimes link the x86 listing: 32-bit, not position independent (the
    # listing holds absolute addresses), no executable stack. The translated code section is made
    # writable at start (HostOsPrepareCode), so the linker's RWX warning does not apply.
    target_compile_options(ja-host PRIVATE -O2 -Wall -fno-pie -fno-strict-aliasing)
    target_compile_definitions(ja-host PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
    target_link_options(ja-host PRIVATE -no-pie -Wl,-z,noexecstack -Wl,-Map=$<TARGET_FILE_DIR:ja-host>/ja-host.map)
    include(CheckLinkerFlag)
    check_linker_flag(C "-Wl,--no-warn-rwx-segments" HAVE_NO_WARN_RWX)
    if(HAVE_NO_WARN_RWX)
        target_link_options(ja-host PRIVATE -Wl,--no-warn-rwx-segments)
    endif()
    target_link_libraries(ja-host PRIVATE m dl pthread)
    # the program finds libADLMIDI next to itself
    set_target_properties(ja-host PROPERTIES BUILD_RPATH "$ORIGIN" INSTALL_RPATH "$ORIGIN")
endif()

# The libraries next to the program (SDL3, ADLMIDI), so it runs from the build folder.
if(WIN32)
    add_custom_command(TARGET ja-host POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:ja-host> $<TARGET_FILE_DIR:ja-host>
        COMMAND_EXPAND_LISTS)
elseif(NOT JA_ADLMIDI_DIR)
    add_custom_command(TARGET ja-host POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:ADLMIDI_shared> $<TARGET_FILE_DIR:ja-host>)
endif()
