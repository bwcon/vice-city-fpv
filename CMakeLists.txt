cmake_minimum_required(VERSION 3.24)
project(vice_city_fpv CXX)

# Build in an MSYS2 MINGW64 shell (x86_64 MinGW-w64):
#   cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build && cmake --build build --target deploy
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "The game is 64-bit: use a x86_64 MinGW compiler")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(LIBFPV_DIR "${CMAKE_SOURCE_DIR}/../libfpv" CACHE PATH "libfpv source checkout")
set(LIBFPV_DLL "${LIBFPV_DIR}/build/win/libfpv.dll" CACHE FILEPATH "libfpv x86_64 build")
set(LARPCITY_DIR "" CACHE PATH
    "LarpCity's folder, the one with bin and mods (set with -DLARPCITY_DIR=...)")

# ViceHook.dll's import library, made from its export list: the mod links
# against the DLL LarpCity's plugin host has already loaded.
find_program(DLLTOOL NAMES dlltool x86_64-w64-mingw32-dlltool REQUIRED)
set(VICEHOOK_IMPLIB "${CMAKE_BINARY_DIR}/libvicehook.a")
add_custom_command(OUTPUT "${VICEHOOK_IMPLIB}"
  COMMAND "${DLLTOOL}" --def "${CMAKE_SOURCE_DIR}/third_party/vicehook/ViceHook.def" --dllname ViceHook.dll
          --output-lib "${VICEHOOK_IMPLIB}"
  DEPENDS "${CMAKE_SOURCE_DIR}/third_party/vicehook/ViceHook.def"
  VERBATIM)
add_custom_target(vicehook_implib DEPENDS "${VICEHOOK_IMPLIB}")

# ViceCityFPV.asi: loader that owns the ViceHook script and the ReShade
# add-on registration, and hot-reloads the core.
add_library(vicecity_fpv_loader SHARED src/loader.cpp src/shv.cpp src/log.cpp)
set_target_properties(vicecity_fpv_loader PROPERTIES PREFIX "" OUTPUT_NAME "ViceCityFPV" SUFFIX ".asi")

# ViceCityFPV.core.dll: the mod itself.
add_library(vicecity_fpv_core SHARED
  src/core.cpp
  src/keys.cpp
  src/audio.cpp
  src/drone.cpp
  src/dvr.cpp
  src/fpvapi.cpp
  src/gear.cpp
  src/lens.cpp
  src/world.cpp
  src/osd.cpp
  src/peds.cpp
  src/racewatch.cpp
  src/race.cpp
  src/radio.cpp
  src/render.cpp
  src/tab.cpp
  src/shv.cpp
  src/log.cpp
)
set_target_properties(vicecity_fpv_core PROPERTIES PREFIX "" OUTPUT_NAME "ViceCityFPV.core")
target_link_libraries(vicecity_fpv_core PRIVATE winmm)
# The core appends to the log the loader started.
target_compile_definitions(vicecity_fpv_core PRIVATE FPVLOG_APPEND)

foreach(target vicecity_fpv_loader vicecity_fpv_core)
  target_include_directories(${target} PRIVATE src "${LIBFPV_DIR}/include")
  # ViceHook's SDK (MIT; natives.h is CC BY 4.0, see third_party/vicehook/README.md)
  target_include_directories(${target} SYSTEM PRIVATE third_party/vicehook/inc)
  add_dependencies(${target} vicehook_implib)
  target_link_libraries(${target} PRIVATE "${VICEHOOK_IMPLIB}")
  # Vendored ReShade 6.8.0 + ImGui 1.92.5 headers; SYSTEM hides their MSVC-only warnings.
  target_include_directories(${target} SYSTEM PRIVATE third_party/reshade/include third_party/reshade/imgui)
  # libfpv.dll is loaded at runtime; the header is only used for declarations.
  target_compile_definitions(${target} PRIVATE LIBFPV_STATIC)
  target_compile_options(${target} PRIVATE -Wall -Wextra -Wno-unused-parameter)
  target_link_options(${target} PRIVATE -static)
endforeach()

# Copies the mod into the game folder. The running game hot-reloads the core;
# the loader and libfpv.dll are locked while it runs and only change rarely.
# The mod as it goes into LarpCity's folder (build/install, copied by hand or
# by `deploy`): ViceCityFPV.asi in mods, where ViceHook loads it; the core and
# libfpv.dll in mods\ViceCityFPV, because LarpCity loads every .dll directly
# in mods as a mod of its own; the lens effect in ReShade's folders under bin.
set(INSTALL_TREE "${CMAKE_BINARY_DIR}/install")
find_package(Python3 REQUIRED COMPONENTS Interpreter)  # with Pillow and NumPy, for the OSD font
# Betaflight's default font (GPL-3.0) gives the OSD font its icons
set(OSD_FONT_BASE "${LIBFPV_DIR}/assets/fonts/betaflight-default.mcm")
# The icon sheets' cells to Betaflight glyph slots (tools/osd_icons_prompt.txt);
# sheet 1 follows the font tool's own ICON_SLOTS
set(OSD_ARROWS "1=0x60,2=0x61,3=0x62,4=0x63,5=0x64,6=0x65,7=0x66,8=0x67,9=0x68,10=0x69,11=0x6A,12=0x6B,13=0x6C,14=0x6D,15=0x6E,16=0x6F")
set(OSD_SYMBOLS "1=0x90,2=0x91,3=0x92,4=0x93,5=0x94,6=0x95,7=0x96,8=0x24,9=0x71,10=0x1E+0x1F,11=0x75,12=0x76,13=0x02,14=0x03,15=0x14,16=0x15")
add_custom_target(package
  COMMAND ${CMAKE_COMMAND} -E make_directory "${INSTALL_TREE}/mods/ViceCityFPV"
          "${INSTALL_TREE}/bin/reshade-shaders/Shaders" "${INSTALL_TREE}/bin/reshade-shaders/Textures"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:vicecity_fpv_loader> "${INSTALL_TREE}/mods/"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:vicecity_fpv_core> "${INSTALL_TREE}/mods/ViceCityFPV/"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${LIBFPV_DLL}" "${INSTALL_TREE}/mods/ViceCityFPV/"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/shaders/ViceCityFPV_Lens.fx"
          "${INSTALL_TREE}/bin/reshade-shaders/Shaders/"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/shaders/ViceCityFPV_Bezel.png"
          "${INSTALL_TREE}/bin/reshade-shaders/Textures/"
  # the OSD font (libfpv copies it from here into its data folder's fonts)
  COMMAND Python3::Interpreter -I "${CMAKE_SOURCE_DIR}/tools/make_osd_font.py" "${OSD_FONT_BASE}"
          "${CMAKE_BINARY_DIR}/osd-font/VICE_CITY_NEON"
          "${CMAKE_BINARY_DIR}/osd-font/preview.png" "${CMAKE_SOURCE_DIR}/assets/osd/OSD Icon Sheet 1.jpeg" -
          --more "${CMAKE_SOURCE_DIR}/assets/osd/OSD Icon Sheet 2.jpeg" "${OSD_ARROWS}"
          --more "${CMAKE_SOURCE_DIR}/assets/osd/OSD Icon Sheet 3.jpeg" "${OSD_SYMBOLS}"
          --package "${INSTALL_TREE}/mods/ViceCityFPV/fonts"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/assets/osd/fonts/TiltNeon-OFL.txt"
          "${CMAKE_SOURCE_DIR}/assets/osd/fonts/Yellowtail-LICENSE.txt" "${INSTALL_TREE}/mods/ViceCityFPV/fonts/VICE_CITY_NEON/"
  # an Art Deco look: Oswald SemiBold letters, the same icons and logo
  COMMAND Python3::Interpreter -I "${CMAKE_SOURCE_DIR}/tools/make_osd_font.py" "${OSD_FONT_BASE}"
          "${CMAKE_BINARY_DIR}/osd-font/VICE_CITY_DECO"
          "${CMAKE_BINARY_DIR}/osd-font/preview-deco.png" "${CMAKE_SOURCE_DIR}/assets/osd/OSD Icon Sheet 1.jpeg" -
          --more "${CMAKE_SOURCE_DIR}/assets/osd/OSD Icon Sheet 2.jpeg" "${OSD_ARROWS}"
          --more "${CMAKE_SOURCE_DIR}/assets/osd/OSD Icon Sheet 3.jpeg" "${OSD_SYMBOLS}"
          --font "${CMAKE_SOURCE_DIR}/assets/osd/fonts/Oswald[wght].ttf@600"
          "Oswald by Vernon Adams and the Oswald Project Authors (SIL Open Font License 1.1, Oswald-OFL.txt)"
          --package "${INSTALL_TREE}/mods/ViceCityFPV/fonts"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/assets/osd/fonts/Oswald-OFL.txt"
          "${CMAKE_SOURCE_DIR}/assets/osd/fonts/Yellowtail-LICENSE.txt" "${INSTALL_TREE}/mods/ViceCityFPV/fonts/VICE_CITY_DECO/"
  DEPENDS vicecity_fpv_loader vicecity_fpv_core
  VERBATIM)

# Copies build/install into LarpCity. The running game hot-reloads the core;
# the loader and libfpv.dll are locked while it runs and only change rarely.
add_custom_target(deploy
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${INSTALL_TREE}" "${LARPCITY_DIR}"
  DEPENDS package
  VERBATIM)
if(NOT LARPCITY_DIR)
  message(STATUS "LARPCITY_DIR not set: the deploy target needs it")
endif()

# The pedestrian hit maths against LarpFPV's published numbers.
enable_testing()
add_executable(peds_check tests/peds_check.cpp)
add_test(NAME peds_check COMMAND peds_check)

# The race gate tracker (add a races.txt to fly the real courses).
add_executable(gates_check tests/gates_check.cpp)
add_test(NAME gates_check COMMAND gates_check)
