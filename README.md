# Vice City FPV - libfpv for LarpCity

![Vice City FPV](docs/logo.jpg)

Fly an FPV drone through Vice City with your own radio. Press F3 and a quad
launches from the street in front of you. The drone runs on
[libfpv](https://github.com/hammerill/libfpv), which embeds real Betaflight
firmware: rates, angle mode, air mode, arming and turtle mode work as they do
on a real quad.

The mod runs in [LarpCity](https://github.com/larpcity/larp)
(tested with v1.3.0 and game build 1.0.2.1) and loads as a
[ViceHook](https://github.com/0x000NULL/vicehook) script. It uses a fork of
libfpv, [bwcon/libfpv](https://github.com/bwcon/libfpv), which adds
Betaflight 2026.12.1, the HD OSD canvas, goggle fonts and an LED strip.

This is an early release, ported from the author's GTA V mod. The
flying, the OSD and the goggles view work. The mod's own drone models, the
pilot's goggles and radio, and the race gates are not in Vice City yet.

## Features

- Real Betaflight in the loop, with your rates, modes and tuning. Set up your
  radio once in the setup wizard, then fine-tune each channel (source, type,
  inverted, range) on the Radio page. Betaflight Configurator can connect too.
- Three cameras: FPV (the goggles view), chase, and line of sight from where
  you launched.
- Betaflight OSD in two styles: the analog 30x16 canvas or the HD 53x20
  canvas, in the mod's own fonts (VICE_CITY_NEON, or VICE_CITY_DECO in an Art
  Deco style) or any Betaflight font.
- Goggles view: a fisheye lens, a Vice City goggles bezel around the picture,
  and a video look for each style (analog noise and breakup, digital blocks
  and freezes).
- A simulated ExpressLRS radio link: range, walls and trees cost signal, down
  to RXLOSS and failsafe.
- Pedestrians notice the drone: the nearest person who can see it turns to
  look. A hit takes health by its energy: a whoop barely hurts, and a 5" at
  speed hurts a lot. Drones of 250 g and up knock people over. Story and
  mission characters are left alone.
- Collision with the world: buildings, the road, cars, people and props.
  A car can knock a parked drone around.
- Pink LED strip on the arms, lighting the ground around the drone.
- Motor sound from the libfpv synthesizer.
- Your default Betaflight setup for every new quad (`defaults.diff.txt`),
  with separate OSD layouts for analog and HD quads.

## Controls

| Key | Action |
|---|---|
| F3 | Launch the drone, or land and return to the player |
| C | Cycle cameras: FPV, chase, line of sight |
| R | Respawn the drone at its launch point, repaired |
| Y | Move the player to the drone |
| O | Switch the OSD style: analog or HD |
| G | Show or hide the goggles bezel |
| P | New propellers, where the drone is |

Every key can be changed on the Keys page of the ViceCityFPV tab. The mod
refuses keys that LarpCity or ViceHook use (F2, F6, F7, F9, F10, Insert, `,
Esc) and warns about Kerosene's.

All libfpv settings (radio, rates, OSD layout, fonts, LEDs, camera and quad)
are in ReShade: press Home and open the ViceCityFPV tab. The goggles view has
its own settings on ReShade's Home page, under the "ViceCityFPV lens" effect:
the goggles frame, its size, the camera FOV and the video signal look.

Without a radio, the keyboard works: Enter arms, W and S are throttle, A and
D are yaw, and the arrow keys are pitch and roll. A gamepad works too.

## Requirements

- LarpCity v1.3.0 or later, story mode.
- ViceHook 0.3.2 or later in LarpCity's `mods` folder.
- ReShade 6.x with full add-on support.
- Windows 10 or 11.
- Optional: an FPV radio in USB joystick mode.

Turn off frame generation for FPV flying: it adds input latency.

## Installing

Close the game, then copy the files from the release (or from
`build/install` after building) into the LarpCity folder:

```
mods\ViceCityFPV.asi
mods\ViceCityFPV\ViceCityFPV.core.dll
mods\ViceCityFPV\libfpv.dll
mods\ViceCityFPV\fonts\VICE_CITY_NEON\...
bin\reshade-shaders\Shaders\ViceCityFPV_Lens.fx
bin\reshade-shaders\Textures\ViceCityFPV_Bezel.png
```

The `.asi` goes directly in `mods`, where ViceHook loads it. Everything else
in `mods` goes in the `ViceCityFPV` folder, because LarpCity loads every
`.dll` directly in `mods` as a mod of its own.

Optional: `mods\ViceCityFPV\defaults.diff.txt`, your own Betaflight `diff`
(modes, rates, OSD layout, LEDs) for every new quad. Lines between
`# if digital` and `# endif` go only to HD quads, those between `# if analog`
and `# endif` only to analog ones.

### Files the mod writes

- `mods\ViceCityFPV\ViceCityFPV.ini`: keys, view, drone, pedestrian and
  font settings.
- `mods\ViceCityFPV\ViceCityFPV.log`: the mod's log.
- `%APPDATA%\libfpv`: libfpv's data, shared with other libfpv games (radio
  setup, quads, Betaflight configurations, fonts).

### Settings worth knowing

- `[View] LensEffect`: the goggles view effect on (1) or off (0). Switching
  the effect in ReShade while flying saves it here.
- `[View] BezelRect`: where the picture sits inside the goggles bezel. Delete
  the line after changing the bezel image, so the mod writes the default.
- `[View] OsdFont`: this game's OSD font. A font picked in the overlay is
  saved here.
- `[Peds]`: `Enabled`, `Look`, `Damage` and `KnockOver`, each 1 or 0.

## Tune it in Betaflight Configurator

libfpv runs a Betaflight Configurator connection while the drone flies:
connect Configurator to `ws://localhost:5761`. Modes, rates, OSD, LEDs and
the CLI work as on a real quad. Name the USER1 mode RESPAWN and put it on a
switch to respawn from the radio.

## Building

Needs MSYS2's MinGW-w64 toolchain, CMake, Ninja and Python 3 with Pillow and
NumPy (for the OSD font).

```
# libfpv: bwcon/libfpv's sync-1.6.1 branch, in a checkout next to this one
git clone --recurse-submodules -b sync-1.6.1 https://github.com/bwcon/libfpv ../libfpv
cmake -S ../libfpv -B ../libfpv/build/win -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/mingw-w64-x86_64.cmake
cmake --build ../libfpv/build/win

# this mod
cmake -S . -B build -G Ninja -DLIBFPV_DIR=../libfpv
cmake --build build --target package
```

`package` fills `build/install` with the files above. `ctest` in `build`
runs the pedestrian hit maths check.

## Credits

- [libfpv](https://github.com/hammerill/libfpv) by hammerill: the simulator,
  Betaflight and the settings window.
- Based on Noclip FPV Drone by NoclipFPV
  ([noclip-fpv-drone](https://github.com/noclipfpv/noclip-fpv-drone), GPL-3.0).
- Pedestrians that notice the drone and get hurt by its hits: after
  [LarpFPV](https://github.com/Printathan/LarpFPV) by Printathan, with
  [schuberty](https://github.com/schuberty)'s knock-over (GPL-3.0). Ported
  from its `peds.rs` to ViceHook calls.
- [ViceHook](https://github.com/0x000NULL/vicehook): the script host. Its
  native list is the NativeDB from ScriptHook VI (CC BY 4.0).
- [Betaflight](https://github.com/betaflight/betaflight) and
  [SimITL](https://github.com/AJ92/SimITL) by AJ92, through libfpv.
- Fonts: Tilt Neon by Andy Clymer (SIL OFL 1.1) in the VICE_CITY_NEON OSD
  font, Oswald (SIL OFL 1.1) in VICE_CITY_DECO, Yellowtail by Astigmatic
  (Apache 2.0) and Federo by Cyreal (SIL OFL 1.1) for titles.

## License

GPL-3.0 (see `LICENSE`). The fonts keep their own licences, in
`assets/osd/fonts`.
