# Changelog

## 1.1.0

### Freestyle Trick Trainer

- Learn tricks in the Freestyle tab of the menu: Roll, Yaw Spin, Split-S, Power Loop and Rewind. You fly a trick, and the mod
  tells you what to change. Three clean tries in a row finish a lesson.
- Each lesson has a short text, its steps and a link to a video.
- Your own lessons: put a text file with the steps of a trick into `fpv-data\tricks`.

### New menu

- The menu has a new look, with new colors and fonts. The messages and the lesson panel have it too.
- The credits in the menu show what each one is for.
- The key hints show Backspace beside Esc.
- The key that closes the menu does not reach the game. LB and RB change the tab of this menu only.
- The messages of this mod do not cover the messages of other mods that use the same places.

### Tricks

- Eighteen new tricks: Perch, Wall Tap, Ceiling Tap, Barrel Roll, Immelmann, Grind, Backwards Dive, Trippy Spin, Vanny Roll,
  Blind Loop, Yaw Spin, Rewind, Juicy Flick, Barani, Stall, Wall Ride, Building Dive and Orbit. A Barrel Roll is a roll with the
  throttle on, so the drone flies a spiral. A Perch is a landing on something high and narrow. The ideas for the seven from Yaw
  Spin to Building Dive are from LeonidaFPV.
- Tricks in fast flight, with the nose far down, count right. Two flips or rolls in a row give two of the same trick.
- The color of a trick's badge shows how hard it is: green, yellow or pink.
- The tricks know the camera's uptilt: a roll or a spin about the camera's axes is one whole turn.
- A Rubik's Cube can also be half a flip, a whole roll and half a flip. A Matty Flip can also be pushed forward.

## 1.0.0 (first public version)

There is no earlier release. The list shows what the mod can do now.

### Flying

- Press F3 to fly an FPV drone with real Betaflight 2026.12.1 firmware.
- Fly with your radio, a gamepad or the keyboard.
- Use three cameras: FPV, chase and line of sight.
- The drone hits buildings, the road, cars, people and props.
- Land on a car, and the drone rides along on its roof.
- Trees, walls and distance make the simulated radio link weaker.
- A menu on F1: drone, OSD, tracks, challenges, saved spots, radio and keys.
- A guided radio setup with a 3D radio in the menu.
- Change every key in the menu or in the ReShade tab.
- Optional: an app on the game's phone that opens the menu.
- Import the model names and labels from an EdgeTX radio backup. Each new model is a copy of a drone that you choose.
- Put your own Betaflight setup on each new drone with `defaults.diff.txt`.
- Three own drones: the Leonida Lightning (5"), the Bayside Buzz (65 mm whoop) and LeonidaFPV (by DeraFPV, 5"). Each one has its own model and OSD style. The mod makes the model files from your own game.
- Change the model of any drone in the menu.
- Wind from the game's weather, with calm air behind buildings. Both can be turned off.
- Save places, go back to them, and share them with other players.

### Picture

- Three OSD styles: analog and HD, with two new fonts in a Vice City style, and an O4 style.
- A compass strip and a marker for the pilot.
- A goggles view with a fisheye lens, a goggles frame and video noise. It is off until you turn it on.
- A fully configurable LED strip, in the mod's settings or in Betaflight Configurator. The F1 menu has seven quick colors. The LEDs
  light the ground, and sliders set the glow.
- Headlights for the night: flood, spot, wide or off-road, bright or automatic. A slider sets how high they shine.
- The FPV camera stays a little in front of walls, so you do not see through them.

### World

- People look at the drone. A fast or heavy drone can hurt them and knock them over.
- The pilot wears FPV goggles and holds a radio while the drone flies.
- People reactions off (Num *): people and police ignore the drone, and the wanted level clears.
- Choose how people react: calm, normal, or with the game's own logic, as in its drone races. A copy of the player stays at the start point,
  with the goggles and the radio.

### The game's drone races

- Auto takeover, on from the start: the mod takes the race drone by itself, and you fly the race with your radio and Betaflight.
- R puts you back at the last gate, or on your line about 3 seconds before the crash. The drone stands on a launch pad.
- The OSD shows the time to beat: gold, silver, bronze, then DSQ.
- The mod also works in the free flight of the Top Fun vans.
- The radio link stays perfect in a race. You can turn this off.
- Betaflight's lap timer and the home arrow follow the race.

### Your own tracks

- Fly a track one time, and the mod places the gates. You can also mark each gate with a key or a switch on your radio.
- The gates, the race display and the race sounds are the game's own. A 3-2-1 countdown starts the race.
- Race in laps or from A to B, against the ghost of your best lap.
- Your tracks in the menu on F1: race, name, copy and delete your tracks. It asks for a name after each recording.
- Submit your tracks: the menu fills in a form on GitHub. Approved tracks go to all players, under **Tracks from players**.
- **Tracks from players** gets the newest tracks from the web page of the mod. Search them by name, player or area, and sort them.
- The download has seven spots, the track Capri Circle and the challenge Beach Rolls and Skimming.
- Each track has its area of the map and the place where its pilot stands.
- Copy a track as text and paste one from a friend.

### Freestyle

- The mod sees thirteen tricks and counts combos up to x10, with your high score.
- Record a freestyle challenge with J: each trick becomes a zone, and your score is the one to beat.
- Challenges have their own lists in the menu, and you share them like tracks.

### Fixes

- The drone does not fall through the start line of a race.
- The goggles effect does not run in the menus. In an early test it stopped the game.
- A key press counts once, also when Windows and ViceHook both report it.
