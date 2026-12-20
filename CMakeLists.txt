cmake_minimum_required(VERSION 3.24)
project(vice_city_fpv VERSION 1.1.0 LANGUAGES CXX)
add_compile_definitions(VICECITYFPV_NUMBER="${PROJECT_VERSION}")  # for the forms on GitHub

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
# The mod's own models: drone.pack from tools/models/models.py, and the folder of vicerpf 0.3.3
# (github.com/0x000NULL/vicerpf) that puts them together on the player's computer.
set(DRONE_PACK "" CACHE FILEPATH "drone.pack for the package")
set(VICERPF_DIR "" CACHE PATH "the unpacked vicerpf release for the package")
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
  src/gamehud.cpp
  src/marker.cpp
  src/models.cpp
  src/modelpack.cpp
  src/online.cpp
  src/osd.cpp
  src/peds.cpp
  src/peoplelog.cpp
  src/racepack.cpp
  src/racesound.cpp
  src/racestate.cpp
  src/standin.cpp
  src/wind.cpp
  src/racewatch.cpp
  src/race.cpp
  src/radio.cpp
  src/render.cpp
  src/tab.cpp
  src/trackmenu.cpp
  src/trainer.cpp
  src/tricks.cpp
  src/hud.cpp
  src/ui.cpp
  src/o4osd.cpp
  src/nav.cpp
  src/menu.cpp
  src/phone.cpp
  src/shv.cpp
  src/log.cpp
)
set_target_properties(vicecity_fpv_core PROPERTIES PREFIX "" OUTPUT_NAME "ViceCityFPV.core")
target_link_libraries(vicecity_fpv_core PRIVATE winmm psapi winhttp bcrypt shell32 ole32 windowscodecs gdiplus)
# The core appends to the log the loader started.
target_compile_definitions(vicecity_fpv_core PRIVATE FPVLOG_APPEND "VICECITYFPV_VERSION=\"VERSION ${PROJECT_VERSION}\"")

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
  # -s: no symbols, so no build paths in the released files
  target_link_options(${target} PRIVATE -static -s)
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
# The icon sheets' cells to Betaflight glyph slots (docs/dev/osd-icons-prompt.txt);
# sheet 1 follows the font tool's own ICON_SLOTS
set(OSD_ARROWS "1=0x60,2=0x61,3=0x62,4=0x63,5=0x64,6=0x65,7=0x66,8=0x67,9=0x68,10=0x69,11=0x6A,12=0x6B,13=0x6C,14=0x6D,15=0x6E,16=0x6F")
set(OSD_SYMBOLS "1=0x90,2=0x91,3=0x92,4=0x93,5=0x94,6=0x95,7=0x96,8=0x24,9=0x71,10=0x1E+0x1F,11=0x75,12=0x76,13=0x02,14=0x03,15=0x14,16=0x15")
file(GLOB UI_PICTURES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/assets/ui/*.png" "${CMAKE_SOURCE_DIR}/assets/ui/fonts/Saira-OFL.txt")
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
  # the pictures of the menu and the combos, and the licences of their letters
  COMMAND ${CMAKE_COMMAND} -E rm -rf "${INSTALL_TREE}/mods/ViceCityFPV/ui"
  COMMAND ${CMAKE_COMMAND} -E make_directory "${INSTALL_TREE}/mods/ViceCityFPV/ui"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${UI_PICTURES} "${INSTALL_TREE}/mods/ViceCityFPV/ui/"
  COMMAND ${CMAKE_COMMAND} -E make_directory "${INSTALL_TREE}/mods/ViceCityFPV/licenses"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/assets/ui/fonts/Saira-OFL.txt"
          "${CMAKE_SOURCE_DIR}/assets/ui/fonts/OpenSans-OFL.txt" "${CMAKE_SOURCE_DIR}/assets/ui/fonts/Goldman-OFL.txt"
          "${CMAKE_SOURCE_DIR}/assets/ui/fonts/ChakraPetch-OFL.txt" "${INSTALL_TREE}/mods/ViceCityFPV/licenses/"
  # the tracks from players
  COMMAND ${CMAKE_COMMAND} -E rm -rf "${INSTALL_TREE}/mods/ViceCityFPV/tracks"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/tracks" "${INSTALL_TREE}/mods/ViceCityFPV/tracks"
  # this mod's own drones, for libfpv's list
  COMMAND ${CMAKE_COMMAND} -E rm -rf "${INSTALL_TREE}/mods/ViceCityFPV/drones"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/drones" "${INSTALL_TREE}/mods/ViceCityFPV/drones"
  COMMAND ${CMAKE_COMMAND} -E rm -rf "${INSTALL_TREE}/mods/ViceCityFPV/spots"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/spots" "${INSTALL_TREE}/mods/ViceCityFPV/spots"
  # the lessons of the trick trainer
  COMMAND ${CMAKE_COMMAND} -E rm -rf "${INSTALL_TREE}/mods/ViceCityFPV/tricks"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/tricks" "${INSTALL_TREE}/mods/ViceCityFPV/tricks"
  # the player's guide and every licence that the binaries need
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/README.md" "${CMAKE_SOURCE_DIR}/CHANGELOG.md"
          "${CMAKE_SOURCE_DIR}/THIRD_PARTY.md" "${CMAKE_SOURCE_DIR}/LICENSE" "${INSTALL_TREE}/mods/ViceCityFPV/"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/third_party/libfpv-licenses"
          "${INSTALL_TREE}/mods/ViceCityFPV/licenses"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/vicehook/LICENSE"
          "${INSTALL_TREE}/mods/ViceCityFPV/licenses/vicehook.txt"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/third_party/reshade/LICENSE.md"
          "${INSTALL_TREE}/mods/ViceCityFPV/licenses/reshade.txt"
  DEPENDS vicecity_fpv_loader vicecity_fpv_core
  VERBATIM)
if(DRONE_PACK AND VICERPF_DIR)
  add_custom_command(TARGET package POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${INSTALL_TREE}/mods/ViceCityFPV/models"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${DRONE_PACK}" "${INSTALL_TREE}/mods/ViceCityFPV/models/drone.pack"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${VICERPF_DIR}/vicerpf.exe" "${INSTALL_TREE}/mods/ViceCityFPV/models/"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${VICERPF_DIR}/LICENSE" "${INSTALL_TREE}/mods/ViceCityFPV/licenses/vicerpf.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${VICERPF_DIR}/THIRD_PARTY_NOTICES.md"
            "${INSTALL_TREE}/mods/ViceCityFPV/licenses/vicerpf-notices.md"
    VERBATIM)
else()
  message(STATUS "DRONE_PACK or VICERPF_DIR not set: the package has no drone models, the mod flies the game's drone")
endif()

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

# The LED color of the F1 menu.
add_executable(leds_check tests/leds_check.cpp)
target_include_directories(leds_check PRIVATE "${LIBFPV_DIR}/include")
add_test(NAME leds_check COMMAND leds_check)

# The wind from the game's weather, its mapping.
add_executable(wind_check tests/wind_check.cpp)
add_test(NAME wind_check COMMAND wind_check)

# The race gate tracker (add a races.txt to fly the real courses).
add_executable(gates_check tests/gates_check.cpp)
add_test(NAME gates_check COMMAND gates_check)

# Freestyle tricks flown through the detector, and the combo score.
add_executable(tricks_check tests/tricks_check.cpp)
target_link_options(tricks_check PRIVATE -static)
target_compile_definitions(tricks_check PRIVATE _GLIBCXX_ASSERTIONS)  # an empty list stops the test
add_test(NAME tricks_check COMMAND tricks_check)

# The trick trainer: the files of tricks, and tries flown through the judge.
add_executable(lesson_check tests/lesson_check.cpp)
target_link_options(lesson_check PRIVATE -static)
target_compile_definitions(lesson_check PRIVATE _GLIBCXX_ASSERTIONS TRICKS_DIR="${CMAKE_SOURCE_DIR}/tricks")
add_test(NAME lesson_check COMMAND lesson_check)
add_executable(trainer_check tests/trainer_check.cpp)
target_compile_definitions(trainer_check PRIVATE VICEHOOK_BUILDING LIBFPV_STATIC TRICKS_DIR="${CMAKE_SOURCE_DIR}/tricks")
target_include_directories(trainer_check PRIVATE src "${LIBFPV_DIR}/include")
target_include_directories(trainer_check SYSTEM PRIVATE third_party/vicehook/inc third_party/reshade/include third_party/reshade/imgui)
target_link_options(trainer_check PRIVATE -static)
add_test(NAME trainer_check COMMAND trainer_check)

# The main menu: keys in, the state and the letters out. It takes menu.cpp in.
add_executable(mainmenu_check tests/mainmenu_check.cpp)
target_compile_definitions(mainmenu_check PRIVATE LIBFPV_STATIC FPVLOG_APPEND VICECITYFPV_VERSION="TEST" TRICKS_DIR="${CMAKE_SOURCE_DIR}/tricks")
target_include_directories(mainmenu_check PRIVATE src "${LIBFPV_DIR}/include")
target_include_directories(mainmenu_check SYSTEM PRIVATE third_party/vicehook/inc third_party/reshade/include third_party/reshade/imgui)
target_link_options(mainmenu_check PRIVATE -static)
add_test(NAME mainmenu_check COMMAND mainmenu_check)

# The text of tracks: the share code, the form's address; and the same code in
# the checker for submitted tracks.
add_executable(track_check tests/track_check.cpp)
target_link_options(track_check PRIVATE -static)
add_test(NAME track_check COMMAND track_check)
add_executable(spot_check tests/spot_check.cpp)
target_link_options(spot_check PRIVATE -static)
add_test(NAME spot_check COMMAND spot_check)
add_test(NAME spots_tool COMMAND Python3::Interpreter -I "${CMAKE_SOURCE_DIR}/tools/spots/spots.py")
add_test(NAME tracks_tool COMMAND Python3::Interpreter -I "${CMAKE_SOURCE_DIR}/tools/tracks/tracks.py")

# One of our own races, from the pad to the finish, with the game stubbed out.
add_executable(race_check tests/race_check.cpp src/race.cpp src/racesound.cpp src/marker.cpp)
target_compile_definitions(race_check PRIVATE VICEHOOK_BUILDING LIBFPV_STATIC)
target_include_directories(race_check PRIVATE src "${LIBFPV_DIR}/include")
target_include_directories(race_check SYSTEM PRIVATE third_party/vicehook/inc)
target_link_libraries(race_check PRIVATE psapi)
target_link_options(race_check PRIVATE -static)
add_test(NAME race_check COMMAND race_check)

# The track menu: keys in, text out. `menu_check pages.txt` keeps what it drew.
add_executable(menu_check tests/menu_check.cpp src/trackmenu.cpp src/online.cpp src/race.cpp src/racesound.cpp src/marker.cpp)
target_compile_definitions(menu_check PRIVATE VICEHOOK_BUILDING LIBFPV_STATIC)
target_include_directories(menu_check PRIVATE src "${LIBFPV_DIR}/include")
target_include_directories(menu_check SYSTEM PRIVATE third_party/vicehook/inc)
target_link_libraries(menu_check PRIVATE psapi winhttp)
target_link_options(menu_check PRIVATE -static)
add_test(NAME menu_check COMMAND menu_check)

# The recipe that makes the model files on the player's computer.
add_executable(models_check tests/models_check.cpp src/modelpack.cpp)
target_link_libraries(models_check PRIVATE bcrypt shell32)
target_link_options(models_check PRIVATE -static)
add_test(NAME models_check COMMAND models_check)
