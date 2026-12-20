# Third-party work

Vice City FPV is GPL-3.0 (see `LICENSE`). It uses the work below. Every license here works with GPL-3.0.

## Code in this mod

| Work | By | License | Used for |
|---|---|---|---|
| [Noclip FPV Drone](https://github.com/noclipfpv/noclip-fpv-drone) | NoclipFPV | GPL-3.0 | The idea to bring an FPV mod to this game, and the options of the collision check |
| [LarpFPV](https://github.com/Printathan/LarpFPV) | Printathan | GPL-3.0 | People notice the drone and get hurt, camera distance from walls, controller in the hand |
| [LarpFPV fork](https://github.com/schuberty/LarpFPV) | schuberty | GPL-3.0 | Knock-over |
| [LeonidaFPV](https://github.com/0x-denzel/LeonidaFPV) | DeraFPV (Chidera Okonkwo) | GPL-3.0 | The trick detector and the combo rules and pictures, the O4 style OSD, the compass, the saved spots, the original menu design, the phone app |
| [gtaiv-fpv](https://github.com/hammerill/gtaiv-fpv) | hammerill | GPL-3.0 | The base of this mod, through its port [gtave-fpv](https://github.com/bwcon/gtave-fpv) by bwcon |
| [ViceHook](https://github.com/0x000NULL/vicehook) SDK | Ethan Aldrich | MIT | Script host headers, `third_party/vicehook` |
| Native list (NativeDB) from ScriptHook VI (`github.com/modpapi/scripthook-vi`, not online any more) | ScriptHook VI contributors | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) | `natives.h`, changed by ViceHook into C++ wrappers |
| [ReShade](https://github.com/crosire/reshade) 6.8.0 headers | Patrick Mours | BSD-3-Clause or MIT | Settings tab and lens effect, `third_party/reshade` |
| [Dear ImGui](https://github.com/ocornut/imgui) 1.92.5 headers | Omar Cornut | MIT | Settings tab |
| [vicerpf](https://github.com/0x000NULL/vicerpf) 0.3.3 | Ethan Aldrich | MIT, its own notices in `licenses` | `models\vicerpf.exe`, unchanged: reads two files of the player's game for the drone models |
| winpthreads (MinGW-w64) | MinGW-w64 project | MIT and BSD-3-Clause | Part of the built files |

## libfpv.dll

The source is the `sync-1.6.1` branch of [bwcon/libfpv](https://github.com/bwcon/libfpv), a fork of
[hammerill/libfpv](https://github.com/hammerill/libfpv) (GPL-3.0). The DLL contains:

| Work | License |
|---|---|
| [Betaflight](https://github.com/betaflight/betaflight) | GPL-3.0 |
| [SimITL](https://github.com/AJ92/SimITL) by AJ92 | GPL-3.0 |
| [SDL](https://github.com/libsdl-org/SDL) | Zlib |
| [libwebsockets](https://github.com/warmcat/libwebsockets) | MIT |
| [fmt](https://github.com/fmtlib/fmt) | MIT |
| [Dear ImGui](https://github.com/ocornut/imgui) | MIT |
| [JSON for Modern C++](https://github.com/nlohmann/json) | MIT |
| [stb_image](https://github.com/nothings/stb) | MIT or public domain |

The license texts are in `third_party/libfpv-licenses`. In a release they are in `mods\ViceCityFPV\licenses`.

## Fonts and pictures

| Work | By | License |
|---|---|---|
| Tilt Neon (OSD font VICE_CITY_NEON) | Andy Clymer | SIL OFL 1.1 |
| Oswald (OSD font VICE_CITY_DECO) | Vernon Adams and the Oswald Project Authors | SIL OFL 1.1 |
| Goldman (the titles in the menu; changed: slanted 10 degrees, with a wider space) | The Goldman Project Authors | SIL OFL 1.1 |
| Chakra Petch (the menu) | The Chakra Petch Project Authors | SIL OFL 1.1 |
| Saira (the O4 style OSD, the combos) | Omnibus-Type | SIL OFL 1.1 |
| Open Sans (the O4 style OSD) | The Open Sans Project Authors | SIL OFL 1.1 |
| Yellowtail (logo text in the OSD fonts) | Astigmatic | Apache-2.0 |
| Federo (letters in the spare logo) | Cyreal | SIL OFL 1.1 |
| OSD symbols without a new icon | Betaflight's default font | GPL-3.0 |
| Banner and cover (`docs/media/banner.jpg`, `cover.jpg`), icon (`icon.png`, the phone app), OSD icon sheets and goggles bezel | Made with AI tools for this mod | GPL-3.0, as the mod |
| Screenshots in `docs/media` | Taken in the game with this mod | They show the game, which belongs to its owners |
| Spare logo and goggles sticker | Drawn for this mod (`assets/logo`, `assets/bezel/sticker.html`) | GPL-3.0, as the mod |
| Betaflight logo, unchanged in the spare logo | [Betaflight Configurator](https://github.com/betaflight/betaflight-configurator) | File: GPL-3.0. The logo belongs to Betaflight |
| EdgeTX logo, unchanged in the spare logo | [EdgeTX](https://github.com/EdgeTX/edgetx) | File: GPL-2.0. The logo belongs to EdgeTX |

The font licenses are in `assets/osd/fonts` and `assets/ui/fonts`, and in a release in `licenses` and beside each OSD font in the release.

## Linked videos

The lessons of the trick trainer (`tricks`) open tutorials on YouTube in the browser: by [headmazta](https://www.youtube.com/@headmazta).
The mod contains no part of the videos, and the texts of the lessons are its own.

## Names

This is a fan project. Betaflight, EdgeTX, the runners and the game belong to their owners, and they did not approve this mod.
The Betaflight and EdgeTX names and logos only show which software the mod works with.
The mod contains no game files.

## Own models (tools/models, src/models.cpp)

- The Leonida Lightning (`vcfpv_frame5`), the Bayside Buzz (`vcfpv_whoop65`, `vcfpv_whoop75`), their propellers, the goggles and the
  pilot's radio: made with [Meshy](https://www.meshy.ai) AI, free plan, licensed under
  [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Credit: Meshy. Changed for this mod: new sizes, parts taken apart, fewer
  triangles, other colors, marks removed. CC BY 4.0 also covers these models in `drone.pack` and in `assets/ui/quads.png`.
- How a loose model file is put together and given to the game: LarpFPV by Printathan (https://github.com/Printathan/LarpFPV, GPL-3.0), `tools/zdr`, `loader/src/quad_cache.rs` and `mod/src/native_quad.rs`. Parts of `tools/zdr` come from vise-skate by xdyujx (MIT, `third_party/libfpv-licenses/vise-skate.txt`).
- The other look (`vcfpv_l5`, `vcfpv_l65`, `vcfpv_l75`): the quads of LeonidaFPV by DeraFPV and LarpFPV by Printathan (GPL-3.0). The 5" one comes from
  [FPV quadcopter 5 in freestyle](https://www.innerscene.com/tools/library/3d-parts/fpv-quadcopter-5-in-freestyle-assembled-8b538f52) by Innerscene Corp (CC0 1.0).
- The radio in the menu (`assets/ui/radio.png`): a picture of the radio that `tools/pilot/boxer.py` of LeonidaFPV makes (GPL-3.0).
- How the goggles follow the pilot's head, the two-handed hold and where the hands are in it: LarpFPV, `mod/src/boxer`.
- The add-on path through the game's streamer: VISE (https://github.com/letilav0/VISE, MIT), `vise-vfs`.
- The file formats: vicerpf (https://github.com/0x000NULL/vicerpf, MIT), `docs/FORMAT.md`.
