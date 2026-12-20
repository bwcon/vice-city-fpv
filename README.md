![Vice City FPV, drone racing and freestyle mod: a racing drone flies through a neon gate on a wet street at night](docs/media/banner.jpg)

# Vice City FPV

[![Latest release](https://img.shields.io/github/v/release/bwcon/vice-city-fpv?color=ff3c96)](https://github.com/bwcon/vice-city-fpv/releases)
[![Downloads](https://img.shields.io/github/downloads/bwcon/vice-city-fpv/total?color=3fdde6)](https://github.com/bwcon/vice-city-fpv/releases)
[![License: GPL-3.0](https://img.shields.io/badge/license-GPL--3.0-30363d)](LICENSE)

**Fly a real FPV drone through Vice City with your own radio. Win the game's drone races, build your own tracks, and do tricks
over the beach.** Press F3, and a drone starts in front of you. It runs real
[Betaflight](https://github.com/betaflight/betaflight) firmware through [libfpv](https://github.com/hammerill/libfpv), so rates,
angle mode, air mode and turtle mode work as on a real drone.

**[⬇ Download](https://github.com/bwcon/vice-city-fpv/releases)** · **[▶ Trailer and tour](https://bwcon.github.io/vice-city-fpv/)** · [All features](docs/FEATURES.md) · [Install](#install) · [Thank you](#thank-you)

🌴 **[Check out my other mods here](https://bwcon.github.io/vcmods/)**

> [!NOTE]
> This is a community mod. It is not the official libfpv mod for the game. Hammerill, the author of libfpv, plans that one for the
> official PC version: [libfpv/vice-city-fpv](https://github.com/libfpv/vice-city-fpv).

| Freestyle combos | The game's drone races |
|---|---|
| ![A front flip in a combo at dusk](docs/media/freestyle.jpg) | ![A race gate in the train yard](docs/media/race.jpg) |
| **Wind in a storm** | **Neon nights** |
| ![Flying against the wind over a wet street](docs/media/storm.jpg) | ![A hotel with neon signs](docs/media/night.jpg) |
| **The O4 style OSD** | **The Leonida Lightning** |
| ![A lifeguard tower with the O4 style OSD](docs/media/o4-osd.jpg) | ![The drone with pink LEDs in the grass](docs/media/leds.jpg) |
| **No goggles overlay, if you like it clean** | **One menu for everything** |
| ![A roll combo at the beach at night, without the goggles frame](docs/media/no-overlay.jpg) | ![The menu in flight, with the drone that waits](docs/media/menu.jpg) |
| **The Freestyle Trick Trainer tells you what to change** | **Three clean tries, lesson done** |
| ![The hint PULL FURTHER: 70 DEGREES WERE MISSING after a power loop](docs/media/trainer-hint.jpg) | ![The third clean power loop of a lesson](docs/media/trainer-clean.jpg) |

## The story

I wanted to release this mod much earlier. But this scene moves crazy fast. The deeper I got into it, the more features and ideas
I wanted to add. So one drone became races, then your own tracks, then tricks, wind, people who react, and a city full of spots.

The other FPV projects for this game are a big part of that. They gave me great ideas and inspiration, and they helped to turn
this mod into what it is now. I hope that it keeps growing and gets better, with your tracks, challenges and spots in it.

*WozFPV*

## Highlights

This is the first public version. Read [What does not work yet](#what-does-not-work-yet) before you install it.
The full list, with everything from libfpv and the earlier mods, is in [docs/FEATURES.md](docs/FEATURES.md).

### Racing

- **Real FPV flight in the game's own drone races.** Auto takeover is on from the start: the mod takes the race drone as soon as
  you sit in it, so you have the sticks before the countdown ends, with no extra key. You fly the race with
  your radio and your Betaflight setup, and the game counts your gates and your time. It also works in the free flight
  that a Top Fun van offers after you finish its three races.
- **Your own checkpoint races, with the game's race parts.** Your tracks use the game's gates with arrows, its race display
  and its race sounds, with a 3-2-1 countdown. Fly a track once, and the mod places the gates along your line. You can also
  mark each gate with a switch on your radio.
- **Race data in your OSD.** In the game's races you see the time to beat: gold, silver, bronze, then DSQ. On your own tracks
  you see the clock, the lap, the next gate and your best time.
- **A ghost of your best lap** flies with you.
- **Crash, press R, continue.** A reset puts you on a launch pad at the last gate, and you face the next gate.
- **Lists of your tracks** in the menu (F1), to race, name and sort them out, with the best time of each one.
- **Share your tracks with everybody.** The menu opens a form on GitHub with your track in it. Good tracks go to all players,
  without a new version of the mod. You can also copy a track as text and send it to a friend.
- **Search the tracks from players** by name, player or area of the map, and sort them by age, distance or length.

### Freestyle

- **Freestyle Trick Trainer.** Pick a trick in the menu and fly it. After each try the mod tells you what to change. Three clean
  tries in a row finish a lesson. See [Freestyle Trick Trainer](#freestyle-trick-trainer).
- **33 tricks and combos.** The mod sees rolls, flips, Split-S, power loops, Immelmanns, grinds, wall taps, perches, near misses of
  cars, gaps and more. Different tricks in a row multiply your score, up to x10. A crash loses the combo.
- **Freestyle challenges.** Press J, fly your tricks, and press J again. Each trick becomes a zone on the map, and your score
  is the one to beat. Other players then do the same tricks in the same places.
- **Share your challenges** in the same way as tracks: with the form on GitHub, or as text.

### Your drone

- **One menu for everything** on F1: start the drone, choose your drone, OSD, tracks, challenges, radio and keys.
- **A guided radio setup with a 3D radio.** It shows which stick to move, and the stick on the screen moves with yours.
- **Three drones of its own:** the **Leonida Lightning**, a 5" freestyle drone, the **Bayside Buzz**, a 65 mm whoop, and
  **LeonidaFPV** (by DeraFPV), a 5" drone with the look of that mod. Each one brings its own model and OSD style, and you can mix them as you
  like. The nine drones of libfpv are there too. The mod makes the model files on your computer at the first start, see
  [Drone models](#drone-models).
- **Set up everything in Betaflight.** Connect Betaflight Configurator while you fly: rates, PIDs, modes, OSD and LEDs.
- **LEDs just as you want them.** Choose one of seven colors in the F1 menu. The colors, the layout and the effects are also fully
  configurable in ReShade's ViceCityFPV tab and in Betaflight Configurator. The LEDs light the ground around the drone.
- **Import your own drones from an EdgeTX backup.** The mod reads the names and labels of the models in your radio. For each
  model you choose a drone to start from, because a radio backup has no weight, motors or tune.
- **Wind from the game's weather.** Have you ever tried to fly in a hurricane? The wind pushes the drone, and buildings give you calm air behind them. You can turn it off.
  "I've flown in strong winds over 55 km/h and this feels similar to that when trying to fight the wind head-on." (WozFPV)
- **Headlights for the night:** flood, spot, wide or off-road, bright or automatic.
- **Your setup on each new drone.** Save your Betaflight `diff` one time, and all new drones start with it.

### The picture

- **Tune the look in the menu:** camera angle and FOV, compass, crosshair, stick overlay, and which drone model you see.
- **Three OSD styles:** analog, HD, and an O4 style with the layout of a digital goggles system. The first two have two fonts
  made for Vice City.
- **A compass and a marker for your pilot**, if you want them.
- **All of it is optional.** The goggles overlay and the Vice City OSD fonts are extras: turn the overlay off with G, or choose one
  of Betaflight's own fonts.
- **A goggles view** with a fisheye lens, its own goggles frame and video noise. The picture breaks up when the signal gets
  weak. You can turn that off.
- **Three cameras:** FPV, chase and line of sight.

### The city

- **Saved spots.** Save a good bando or garage, go back to it at any time, and share it with other players.
- **People react to your drone** in the same way as in the game's drone races: they watch it, they run away, and they shout
  that they call 911. The mod uses the game's own logic for this. You choose it in the menu: Realism, Reaction type.
- **Your pilot stays at the start point** when that setting is on, in your clothes. The pilot wears FPV goggles and holds a radio.
- **The drone hits the world:** buildings, cars, people and props. A hard hit hurts. Story characters are safe.
- **A radio link that gets weaker** with distance, walls and trees.

## What you need

| Item | Version |
|---|---|
| A game runner, the program that runs the game on your PC | One that loads ViceHook |
| Game build | 1.0.2.1, story mode |
| [ViceHook](https://github.com/0x000NULL/vicehook) | Tested with 0.15.0 |
| [ReShade](https://reshade.me) | 6.x **with full add-on support** |
| Windows | 10 or 11 |
| FPV radio in USB joystick mode | Optional. A gamepad or the keyboard works too |

## Install

1. Close the game.
2. Open the folder of your runner (the folder that has `mods`).
3. Copy the `mods` folder from the zip into it.
4. Copy the two ReShade files:

| File in the zip | Folder |
|---|---|
| `ViceCityFPV_Lens.fx` | `reshade-shaders\Shaders` |
| `ViceCityFPV_Bezel.png` | `reshade-shaders\Textures` |

The `reshade-shaders` folder is where your runner keeps ReShade: in its main folder, or in `bin`.

5. Start the game and load your save.

`ViceCityFPV.asi` must be directly in `mods`. The other files must stay in `mods\ViceCityFPV`.

## First flight

1. Stand in an open place, on foot.
2. Press F3. The drone starts in front of you.
3. If you have a radio, press F1, go to **Radio** with E, and choose **Set up my radio**.
4. Close the menu with Esc, put the throttle down, and arm.

Rates, LEDs and more settings are in ReShade: press Home, and open the **ViceCityFPV** tab.

If you have more than one controller, choose the one to fly with: **Radio** page, **Fly with**.

Without a radio: Enter arms, W and S are the throttle, A and D turn, and the arrow keys tilt the drone.
T turns turtle mode on or off.

## Controls

| Key | Action |
|---|---|
| F3 | Start the drone, or stop and go back to the player |
| C | Next camera |
| R | Put the drone back, repaired: at its start point, or at the last gate in a race |
| Num * | People reactions on or off. Off: people and police do not see the drone, and the wanted level clears |
| Y | Move the player to the drone |
| O | OSD style: analog, HD or O4 style |
| G | Goggles frame on or off |
| H | Headlights: flood, spot, wide, off-road, off |
| P | New propellers |
| F1 | The menu, also on foot. On a controller: LB + right stick click, while you do not fly |

The keys for tracks are in [Your own tracks](#your-own-tracks).

These keys on the number pad are for tests. You cannot change them in the tab.

| Key | Action |
|---|---|
| Num / | The reaction type: race reactions or normal. The change starts at the next launch. Works on foot too |
| Num + | The game's display while you fly: normal, drone, drone race (`GameHud`) |
| Num 0 | The game's drone race content pack on or off (`RacePack`) |
| Num 1 | Speed test: 2 minutes with no hands. Press again to stop it |
| Num . | Start or stop a log of what people do near the drone |

To change a key, press F1 and go to **Radio**, **Keys**. The keys work only while the drone flies, except F3.
The game does not get keyboard keys while the drone flies. Press F3 first if you want to pause.

## Drone races

1. Start one of the game's drone races at a Top Fun Drones van.
2. Auto takeover gives you the drone at the start line. Put the throttle down and arm during the countdown.
3. Fly through the gates. The top of the picture shows the time to beat.
4. After a crash, press R. You start again a few seconds back, or at the last gate if the mod knows the course
   (see `races.txt` in [docs/BUILDING.md](docs/BUILDING.md)).

To fly a race with the game's own controls, set `AutoTakeover=0` under `[Race]`. F3 then takes the drone.

## Your own tracks

| Key | Action |
|---|---|
| N | Start a recording. Press N again to end it and to save the track |
| M, or a switch on your radio | Mark a gate where the drone is. Use this if you want to place the gates yourself |
| U | Remove the last gate |
| E | Put the finish line here and save. The race then goes from A to B, not in laps |
| L | Close the track, or open the last one again |
| K | Start the race, or start it again |

1. Start the drone with F3 and press N.
2. Fly your track one time. End near the place where you started if you want to fly laps.
3. Press N. If you marked no gates, the mod places them along your line. If you end more than 12 m from the start,
   the race goes from A to B.
4. Type a name for the track and press Enter. The drone waits while the menu is open.
5. Press Enter on **Race**.

The number of laps and the ghost are in the **Tracks** tab of the menu.

### The lists of tracks

Press F1 and go to the **Tracks** tab. **My tracks** has your own tracks, and **Tracks from players** has the tracks that other players sent. Choose a track to race
it, to practice on it, to give it a new name, to copy it as text or to delete it. A deleted track goes into the folder
`mods\ViceCityFPV\fpv-data\races\deleted`.

**Tracks from players** gets the newest list from the web page of the mod (`bwcon.github.io`) when you open it. The mod sends nothing
about you, but the web page sees your internet address, as with every web page. Without a connection you see the last list.
To stay offline, set `OnlineTracks=0` under `[Race]`. Choose **Search** to find a name, a player or an area, and **Sort** to
change the order.

Each track also remembers where its pilot stands. A recording saves the place where you started the drone. To change it, go
to a place within 1 km of the first gate, open the track in the menu and choose **Pilot stands here**.

### Submit a track

1. Open **My tracks** and choose **Your name**, if you want your name on your tracks.
2. Choose **Submit my tracks** for all new ones, or open one track and choose **Submit this track**.
3. Your browser opens a form on GitHub with the tracks in it. Read it and press **Create**.

You need a GitHub account. The mod itself sends nothing. A person flies each track before all players get it.

## Freestyle Trick Trainer

1. Start the drone with F3.
2. Open the menu with F1. In the **Freestyle** tab, choose **Learn tricks** and then a trick.
3. Read the steps, or choose **Watch the video**. Then choose **Start the lesson**.
4. Fly the trick. The panel shows each step with what you flew, and the mod tells you one thing to change.
5. Do three clean tries in a row to finish the lesson.

There are lessons for Roll, Yaw Spin, Split-S, Power Loop and Rewind. Combos, races and challenges are off during a lesson. To stop,
open the lesson in the menu and choose **End the lesson**.

To practice at the same place each time, save a spot with the name `Training place`. Then **Go to the training place** takes you there.

You can write your own lessons. Copy a file from `mods\ViceCityFPV\tricks` to `mods\ViceCityFPV\fpv-data\tricks` and change it.

## Freestyle challenges

| Key | Action |
|---|---|
| J | Start to record a challenge. Press J again to save it |
| M, or a switch on your radio | Add a gate to fly through, for example in a gap between two trees |
| U | Remove the last trick or gate |
| K | Fly the challenge, or start it again |

1. Start the drone with F3 and press J.
2. Do your tricks, each one at the place where you want it. The mod marks each trick when you finish it.
3. Press J. The mod adds a start and a finish, and your score becomes the score to beat.
4. Type a name and press Enter.

To fly a challenge, do the trick that the display shows inside its ring. A ring is 28 m wide. If you miss a trick, fly back and
do it again. You win when your score at the finish is higher than the score to beat.

The combo shows in free flight and in challenges, not in races. You can turn it off in the menu, under **OSD**.

## The app on the phone

The mod can add its own app to the game's phone, which opens the menu. It is off by default, because it changes the phone while
the game runs. To turn it on, set `App=1` under `[Phone]`. It only works with game build 1.0.2.1.

## Drone models

The download has no game files. It has the shapes and pictures of the drones, and the tool
[vicerpf](https://github.com/0x000NULL/vicerpf) by Ethan Aldrich. At the first start, the mod uses vicerpf to read two small
files of your own game, and puts the models together from them. This takes about two seconds. It does not change the game.
The finished files are in `mods\ViceCityFPV\models`. Do not share them, because they contain parts of the game's files.

If this does not work, you fly the game's drone, and everything else works as normal.

## Settings

Most settings are in the ViceCityFPV tab: radio, rates, OSD, LEDs, camera and drone.
Some are only in `mods\ViceCityFPV\ViceCityFPV.ini`. The mod makes this file. Change it while the game is closed.

| Setting | Default | What it does |
|---|---|---|
| `[View] LensEffect` | 0 | 1 turns on the goggles view. See Problems first |
| `[Race] AutoTakeover` | 1 | Auto takeover: the mod takes the race drone by itself. 0: F3 takes it |
| `[Race] PerfectLink` | 1 | No radio loss in a race |
| `[Race] AskName` | 1 | 0: the menu does not ask for a name after a recording |
| `[Race] OnlineTracks` | 1 | 0: the mod never gets the list of tracks from the internet |
| `[Race] Laps` | 3 | Laps in a race on your own tracks. 0: no end |
| `[Drone] Reactions` | 1 | How people react: 0 calm, 1 normal, 2 as in the game's drone races. Your pilot then stays at the start point |
| `[Drone] CalmPeople` | 0 | 1: people reactions are off |
| `[Drone] VideoBreakup` | 1 | 0: the picture stays clean when the signal is weak |
| `[View] GameHud` | 2 | The game's display while you fly: 0 normal, 1 drone, 2 drone race |
| `[View] RacePack` | 1 | Loads the content pack that the game loads for its own drone flights |
| `[Models] GameFolder` | empty | The folder with `levels.rpf`, if the mod does not find your game |
| `[Peds] Enabled` | 1 | 0: people ignore the drone |
| `[Peds] Look`, `Damage`, `KnockOver` | 1 | Turn one reaction off with 0 |
| `[Drone] Headlights` | 3 | 0 off, 1 on, 2 bright, 3 automatic (19:00 to 7:00) |
| `[Drone] HeadlightType` | 0 | The beam: 0 flood, 1 spot, 2 wide, 3 off-road |
| `[Drone] HeadlightAngle` | -5 | How high the headlights shine, in degrees: -30 to 65, 0 is along the frame |
| `[View] OsdStyle` | analog | The OSD style: `analog`, `hd` or `o4` |
| `[View] Crosshair` | 1 | 0: no cross in the middle of the O4 style |
| `[View] Tricks` | 1 | 0: no trick combos |
| `[Models] Look` | 0 | 1: the second look for the drones |
| `[Phone] App` | 0 | 1: the app on the game's phone |
| `[View] Compass`, `PilotMarker` | 0, 1 | The compass strip, and the marker where your pilot stands |
| `[Drone] LightIntensity` | 8 | Brightness of the lights on the drone |

Optional: save your Betaflight `diff` as `mods\ViceCityFPV\defaults.diff.txt`. Each new drone then starts with it.

Betaflight Configurator: connect to `ws://localhost:5761` while the drone flies. Only your own computer can connect,
unless you turn on network access in the settings.

## Problems and fixes

| Problem | Fix |
|---|---|
| The game stops when the goggles view starts | Turn off frame generation. If that does not help, set `LensEffect=0` |
| No ViceCityFPV tab | Install ReShade again, with full add-on support |
| F3 does nothing | Make sure that ViceHook is in `mods`. Then read `mods\ViceCityFPV\ViceCityFPV.log` |
| No goggles view | Set `LensEffect=1` and make sure that both ReShade files are in the right folders |
| You fly the game's big drone, not the mod's own | Read the lines with `models:` in `ViceCityFPV.log`. If the game folder was not found, set `GameFolder`. If `models\trying.txt` is there, delete it and start the game again |
| The drone does not arm | Put the throttle down. The tab shows what stops the arming |
| The controls feel slow | Turn off frame generation |
| The race counts the time, but you want your own controls | Set `AutoTakeover=0` |

If you report a problem, add `mods\ViceCityFPV\ViceCityFPV.log`.

## What does not work yet

- The goggles view is off by default, because it stopped the game in an early test with frame generation.
- The mod's own drone models need game build 1.0.2.1. With another build you fly the game's drone.
- There is no car radio while you fly.
- Race reactions start with the next flight. The menu can land the drone and start it again for you.
- The game tells the mod how strong the wind is, but not its direction. The mod makes the direction.
- In busy places the flight is less smooth than the normal game.
- Your own tracks do not have the game's result screen.
- Only a few race courses are tested to the finish.
- The mod is tested on one computer with an NVIDIA card.

## Uninstall

1. Close the game.
2. Delete `mods\ViceCityFPV.asi` and the folder `mods\ViceCityFPV`.
3. Delete `ViceCityFPV_Lens.fx` and `ViceCityFPV_Bezel.png` from the ReShade folders.
4. Optional: delete `%APPDATA%\libfpv`. This folder has your radio setup and your drones. Other libfpv games use it too.

The mod does not change game files or saves.

## Thank you

**To the other FPV projects for this game.** This mod would be much smaller without you:

- [Noclip FPV Drone](https://github.com/noclipfpv/noclip-fpv-drone) by NoclipFPV inspired me to bring my own FPV mod to this
  game, and I learned from how it checks for collisions.
- [LarpFPV](https://github.com/Printathan/LarpFPV) by Printathan: how people notice the drone, how the drone models get into the
  game, and the radio in the hands of your pilot. And [the fork](https://github.com/schuberty/LarpFPV) by schuberty: people who
  fall over after a hard hit.
- [LeonidaFPV](https://github.com/0x-denzel/LeonidaFPV) by DeraFPV (Chidera Okonkwo): the trick detector and the combos, the O4
  style OSD, the original menu design, the compass, the saved spots, the phone app, and the LeonidaFPV drone with its whoops.

**To the people whose work flies this drone:**

- [libfpv](https://github.com/hammerill/libfpv) by hammerill: the simulator and the settings window. Nothing here flies without it.
  This mod started from my earlier mod [gtave-fpv](https://github.com/bwcon/gtave-fpv), a port of hammerill's
  [gtaiv-fpv](https://github.com/hammerill/gtaiv-fpv).
- [Betaflight](https://github.com/betaflight/betaflight) by its team, and [SimITL](https://github.com/AJ92/SimITL) by AJ92: the
  flight controller and the physics.
- [ViceHook](https://github.com/0x000NULL/vicehook) and [vicerpf](https://github.com/0x000NULL/vicerpf) by Ethan Aldrich: the script
  host, and the tool that reads the game files.
- [VISE](https://github.com/letilav0/VISE) by letilav0 and vise-skate by xdyujx: how to add a model to the game.
- [Meshy](https://www.meshy.ai): the Leonida Lightning, the Bayside Buzz, the goggles and the pilot's radio were made with Meshy AI
  ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)), and changed for this mod.

[THIRD_PARTY.md](THIRD_PARTY.md) lists all works and licenses. [docs/BUILDING.md](docs/BUILDING.md) tells how to build the mod.

## License

The code is GPL-3.0, see [LICENSE](LICENSE). Models, fonts and other parts have their own licenses, see
[THIRD_PARTY.md](THIRD_PARTY.md). This is a fan project. It contains no game files.
