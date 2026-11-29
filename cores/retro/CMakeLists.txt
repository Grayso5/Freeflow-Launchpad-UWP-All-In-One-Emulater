# FreeFlow Launchpad: the classic consoles core (ff_core_retro.dll) and the libretro emulators
# that build from plain source lists (Snes9x, SameBoy, Mesen, melonDS wrappers live in
# subfolders). mGBA builds with its own CMake (see tools\build.ps1).
#
#   cmake -S cores/retro -B build/retro -G "Visual Studio 17 2022" -A x64 \
#         -DCMAKE_SYSTEM_NAME=WindowsStore -DCMAKE_SYSTEM_VERSION=10.0
cmake_minimum_required(VERSION 3.25)
project(ff_retro C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

get_filename_component(FF_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(FF_HOST_CORE "${FF_ROOT}/apps/FreeFlowLaunchpad/core")
set(FF_IMGUI "${FF_ROOT}/apps/FreeFlowLaunchpad/third_party/imgui")
set(FF_NEW "${FF_ROOT}/emulaters/new")
set(FF_OUT "${CMAKE_BINARY_DIR}/out")

# WindowsStore projects turn on /sdl, which makes the POSIX-name deprecations errors; the emulators
# are portable C/C++ that use those names.
add_compile_options(/utf-8 /MP /bigobj /sdl- /Zi)
# Symbols and a map file, so a crash offset from a console's crash report can be looked up.
add_link_options(/DEBUG /MAP /OPT:REF /OPT:ICF)
add_compile_definitions(_CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE NOMINMAX WIN32_LEAN_AND_MEAN)
# A desktop (Win32) build presents to an HWND and loads libretro cores from the install folder.
if(NOT CMAKE_SYSTEM_NAME STREQUAL "WindowsStore")
  add_compile_definitions(FF_TARGET_WIN32)
endif()

# ------------------------------------------------------------------ ff_core_retro
add_library(ff_core_retro SHARED
  frontend/FFRetro.cpp
  frontend/Video.cpp
  frontend/Audio.cpp
  frontend/Systems.cpp
  ${FF_IMGUI}/imgui.cpp
  ${FF_IMGUI}/imgui_draw.cpp
  ${FF_IMGUI}/imgui_tables.cpp
  ${FF_IMGUI}/imgui_widgets.cpp
  ${FF_IMGUI}/backends/imgui_impl_dx11.cpp)
target_include_directories(ff_core_retro PRIVATE include frontend ${FF_HOST_CORE} ${FF_IMGUI} ${FF_IMGUI}/backends)
target_link_libraries(ff_core_retro PRIVATE d3d11 dxgi d3dcompiler xaudio2 windowscodecs)
set_target_properties(ff_core_retro PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${FF_OUT}"
  RUNTIME_OUTPUT_DIRECTORY_RELEASE "${FF_OUT}")

# ------------------------------------------------------------------ snes9x_libretro
set(S9X "${FF_NEW}/snes9x-master")
if(EXISTS "${S9X}/libretro/libretro.cpp")
  set(S9X_SOURCES
    apu/apu.cpp apu/bapu/dsp/sdsp.cpp apu/bapu/smp/smp.cpp apu/bapu/smp/smp_state.cpp
    bsx.cpp c4.cpp c4emu.cpp cheats.cpp cheats2.cpp clip.cpp conffile.cpp controls.cpp cpu.cpp
    cpuexec.cpp cpuops.cpp crosshairs.cpp dma.cpp dsp.cpp dsp1.cpp dsp2.cpp dsp3.cpp dsp4.cpp
    fxinst.cpp fxemu.cpp gfx.cpp globals.cpp memmap.cpp obc1.cpp msu1.cpp ppu.cpp stream.cpp
    sa1.cpp sa1cpu.cpp screenshot.cpp sdd1.cpp sdd1emu.cpp seta.cpp seta010.cpp seta011.cpp
    seta018.cpp snapshot.cpp snes9x.cpp spc7110.cpp srtc.cpp tile.cpp tileimpl-n1x1.cpp
    tileimpl-n2x1.cpp tileimpl-h2x1.cpp sha256.cpp bml.cpp movie.cpp fscompat.cpp
    libretro/libretro.cpp filter/snes_ntsc.c)
  list(TRANSFORM S9X_SOURCES PREPEND "${S9X}/")
  add_library(snes9x_libretro SHARED ${S9X_SOURCES})
  target_include_directories(snes9x_libretro PRIVATE
    ${S9X}/libretro ${S9X}/libretro/libretro-common/include ${S9X} ${S9X}/apu ${S9X}/apu/bapu)
  target_compile_definitions(snes9x_libretro PRIVATE __WIN32__ __LIBRETRO__ GIT_VERSION="FreeFlow")
  target_compile_options(snes9x_libretro PRIVATE /Zc:__cplusplus /W0)
  set_target_properties(snes9x_libretro PROPERTIES CXX_STANDARD 17 PREFIX ""
    RUNTIME_OUTPUT_DIRECTORY "${FF_OUT}/libretro" RUNTIME_OUTPUT_DIRECTORY_RELEASE "${FF_OUT}/libretro")
endif()

# ------------------------------------------------------------------ mesen_libretro
# Mesen 2 (MesenCE) built whole (all its consoles share one Emulator class), with FreeFlow's
# libretro wrapper in place of its desktop UI, renderer and sound output.
set(MESEN "${FF_NEW}/MesenCE-master")
if(EXISTS "${MESEN}/Core/Shared/Emulator.cpp")
  file(GLOB_RECURSE MESEN_CORE CONFIGURE_DEPENDS "${MESEN}/Core/*.cpp")
  file(GLOB_RECURSE MESEN_UTIL CONFIGURE_DEPENDS "${MESEN}/Utilities/*.cpp" "${MESEN}/Utilities/*.c")
  list(FILTER MESEN_UTIL EXCLUDE REGEX "UPnPPortMapper\\.cpp$")
  file(GLOB MESEN_7Z CONFIGURE_DEPENDS "${MESEN}/SevenZip/*.c")
  set(MESEN_LUA auxiliar buffer compat except inet io lapi lauxlib lbaselib lbitlib lcode lcorolib lctype
    ldblib ldebug ldo ldump lfunc lgc linit liolib llex lmathlib lmem loadlib lobject lopcodes loslib
    lparser lstate lstring lstrlib ltable ltablib ltm luasocket lundump lutf8lib lvm lzio mime options
    select tcp timeout udp usocket wsocket)
  list(TRANSFORM MESEN_LUA PREPEND "${MESEN}/Lua/")
  list(TRANSFORM MESEN_LUA APPEND ".c")
  add_library(mesen_lua STATIC ${MESEN_LUA})
  target_compile_definitions(mesen_lua PRIVATE _WINSOCK_DEPRECATED_NO_WARNINGS)
  target_compile_options(mesen_lua PRIVATE /W0)
  add_library(mesen_7z STATIC ${MESEN_7Z})
  target_compile_options(mesen_7z PRIVATE /W0)

  add_library(mesen_libretro SHARED ${MESEN_CORE} ${MESEN_UTIL} mesen/MesenLibretro.cpp mesen/UPnPStub.cpp)
  target_include_directories(mesen_libretro PRIVATE ${MESEN}/Core ${MESEN} ${MESEN}/Utilities include mesen)
  target_compile_options(mesen_libretro PRIVATE /W0 /Zc:__cplusplus)
  target_link_libraries(mesen_libretro PRIVATE mesen_lua mesen_7z ws2_32)
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "WindowsStore")
    # Mesen calls timeBeginPeriod; declared in a small header, see mesen/winmm_compat.h.
    target_compile_options(mesen_libretro PRIVATE "/FI${CMAKE_CURRENT_SOURCE_DIR}/mesen/winmm_compat.h")
  endif()
  set_target_properties(mesen_libretro PROPERTIES CXX_STANDARD 17 PREFIX ""
    RUNTIME_OUTPUT_DIRECTORY "${FF_OUT}/libretro" RUNTIME_OUTPUT_DIRECTORY_RELEASE "${FF_OUT}/libretro")
endif()

# ------------------------------------------------------------------ melonds_libretro
# melonDS's core library (interpreter; the JIT needs executable-memory work for UWP) with
# FreeFlow's libretro wrapper and Platform layer.
set(MELON "${FF_NEW}/melonDS-master/src")
if(EXISTS "${MELON}/NDS.cpp")
  set(MELON_SOURCES ARCodeFile.cpp ARDatabaseDAT.cpp AREngine.cpp ARM.cpp ARMInterpreter.cpp
    ARMInterpreter_ALU.cpp ARMInterpreter_Branch.cpp ARMInterpreter_LoadStore.cpp CP15.cpp CRC32.cpp
    DMA.cpp DMA_Timings.cpp DSi.cpp DSi_AES.cpp DSi_Camera.cpp DSi_DSP.cpp DSi_I2C.cpp DSi_I2S.cpp
    DSi_NAND.cpp DSi_NDMA.cpp DSi_NWifi.cpp DSi_SD.cpp DSi_SPI_TSC.cpp FATIO.cpp FATStorage.cpp
    GBACart.cpp GBACartMotionPak.cpp GPU.cpp GPU_Soft.cpp GPU2D.cpp GPU2D_Soft.cpp GPU3D.cpp
    GPU3D_Soft.cpp GPU3D_Texcache.cpp Mic.cpp NDS.cpp NDSCart.cpp ROMList.cpp FreeBIOS.cpp RTC.cpp
    Savestate.cpp SPI.cpp SPI_Firmware.cpp SPU.cpp Utils.cpp Wifi.cpp WifiAP.cpp
    DSP_HLE/UcodeBase.cpp DSP_HLE/AACUcode.cpp DSP_HLE/G711Ucode.cpp DSP_HLE/GraphicsUcode.cpp
    NDSCart/CartCommon.cpp NDSCart/CartRetail.cpp NDSCart/CartRetailNAND.cpp NDSCart/CartRetailIR.cpp
    NDSCart/CartRetailBT.cpp NDSCart/CartSD.cpp NDSCart/CartHomebrew.cpp NDSCart/CartR4.cpp
    fatfs/ff.c fatfs/ffsystem.c fatfs/ffunicode.c sha1/sha1.c tiny-AES-c/aes.c xxhash/xxhash.c
    blip-buf/blip_buf.c)
  list(TRANSFORM MELON_SOURCES PREPEND "${MELON}/")
  file(GLOB MELON_TEAKRA CONFIGURE_DEPENDS "${MELON}/teakra/src/*.cpp")
  list(FILTER MELON_TEAKRA EXCLUDE REGEX "(test|main|coff_reader|dsp1_reader|makedsp1|_c\\.cpp$)")
  set(MELON_GEN "${CMAKE_BINARY_DIR}/melonds_gen")
  file(WRITE "${MELON_GEN}/version.h" "#pragma once\n#define MELONDS_URL \"https://melonds.kuribo64.net\"\n#define MELONDS_VERSION_BASE \"1.1\"\n#define MELONDS_VERSION_SUFFIX \"\"\n#define MELONDS_VERSION MELONDS_VERSION_BASE MELONDS_VERSION_SUFFIX\n")
  add_library(melonds_libretro SHARED ${MELON_SOURCES} ${MELON_TEAKRA} melonds/MelonDSLibretro.cpp)
  target_include_directories(melonds_libretro PRIVATE ${MELON} ${MELON}/teakra/include ${MELON}/teakra/src ${MELON_GEN} include)
  target_compile_options(melonds_libretro PRIVATE /W0 /Zc:__cplusplus /Zc:preprocessor "/FI${CMAKE_CURRENT_SOURCE_DIR}/melonds/msvc_compat.h")
  target_compile_definitions(melonds_libretro PRIVATE _USE_MATH_DEFINES)
  # sha1.c cannot detect MSVC's byte order; x64 is little-endian.
  set_source_files_properties("${MELON}/sha1/sha1.c" PROPERTIES COMPILE_DEFINITIONS "LITTLE_ENDIAN=1234;BIG_ENDIAN=4321;PDP_ENDIAN=3412;BYTE_ORDER=1234")
  target_link_libraries(melonds_libretro PRIVATE ws2_32)
  set_target_properties(melonds_libretro PROPERTIES CXX_STANDARD 20 PREFIX ""
    RUNTIME_OUTPUT_DIRECTORY "${FF_OUT}/libretro" RUNTIME_OUTPUT_DIRECTORY_RELEASE "${FF_OUT}/libretro")
endif()
