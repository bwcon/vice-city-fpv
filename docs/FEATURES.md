# Vice City FPV: every feature

Vice City FPV puts a real FPV drone into the game. It is not a drone that the game moves like a car. The flight controller is
real Betaflight firmware, the same code that flies a quad on your desk. The physics is a full drone simulator, libfpv. Then this
mod adds everything that makes it a game: the game's own drone races, your own tracks, freestyle tricks and challenges, people
who react, and a pilot who stands in the street with goggles and a radio.

This page lists all of it. The [README](../README.md) tells you how to install and fly.

Where it comes from:

- **libfpv**, the simulator, by Hammerill, in the fork `bwcon/libfpv`.
- **The GTA V and Cyberpunk 2077 FPV mods** of the same author. Most of what they could do is here too.
- **New for Vice City.** About fifty features only this mod has.
- **Ideas from LarpFPV and LeonidaFPV**, two other FPV mods for this game, taken over with credit and changed to fit.

## 1. The flight: real Betaflight in a real simulator

### Betaflight

- **Real Betaflight 2026.12.1 runs inside the game.** The mod does not imitate it. Rates, PIDs, filters, angle mode, air mode,
  arming checks and turtle mode work the same as on your own quad.
- **Betaflight Configurator connects while you fly**, at `ws://localhost:5761`. Change a rate, a PID or an LED, and the drone in
  the game flies with it at once.
- **The Betaflight CLI is in the game.** Type commands, or paste the `diff all` of your real quad and fly with its tune.
- **Your setup on every new drone.** Save your Betaflight `diff` as `defaults.diff.txt`, and each new drone starts with it.
- **Each drone has its own Betaflight memory**, as each real quad has its own flight controller.
- **The five rates types of Betaflight**: Betaflight, Raceflight, KISS, Actual and Quick, with a live curve and your stick on it.
- **Simple tuning sliders** for PIDs and filters, and a maximum angle for angle mode.
- **Bidirectional DShot600 at 1 kHz**, so the RPM filter and dynamic idle work as on a real quad.
- **Blackbox logs.** One log for each time you arm, which Betaflight Blackbox Explorer opens.

### Physics

- **Motors** with real thrust, an ESC delay of 0.3 ms, heat, and motors that can burn out.
- **Propellers** that lose thrust when the drone climbs fast, and brake when they turn in the wrong airflow.
- **Prop wash** when you drop into your own air.
- **Ground effect** close to the floor.
- Have you ever tried to fly in a hurricane? **Wind from the game's weather**, up to 72 km/h, with gusts, and calm air behind buildings. Two switches: the wind, and the
  buildings that block it.
  "I've flown in strong winds over 55 km/h and this feels similar to that when trying to fight the wind head-on." (WozFPV)
- **A battery that sags** under load and drains as you fly. A 6S pack drops about 3 V on a full punch.
- **Damage**: props break, motors burn, and the video transmitter loses power after hard hits.
- **Collision on every prop tip**, so a prop can catch a pole while the frame misses it. Whoops have their ducts.
- **Turtle mode**: flip your drone back over after a crash, with the motors.
- **Land on a car and ride along.** The drone stands on the roof while the car drives. At highway speed the wind takes it off,
  as it would in real life.

### Radio link and video

- **An ExpressLRS radio link** with 9 packet rates on 2.4 GHz and 900 MHz, power from 10 mW to 1 W, and real failsafe when you
  lose it.
- **Walls, buildings and trees weaken the signal**, by material. Fly behind a tower, and you feel it.
- **An analog video link at 5.8 GHz** with a real link budget: sparkles, snow, torn lines and color loss with distance, walls
  and crashes. You can turn the breakup off.
- **The OSD numbers are real**: RSSI, link quality and transmit power come from the simulated link.

### Your radio

- **Your own FPV radio** in USB joystick mode: EdgeTX, OpenTX, ExpressLRS and Crossfire radios, and simulator dongles.
- **A guided radio setup** finds your sticks and switches one by one. In this mod it has a **3D radio whose sticks move with
  yours**.
- **A gamepad or the keyboard** works too. The keyboard learns your hover throttle.
- **Respawn from a switch** on your radio.
- **Import your models from an EdgeTX backup**: their names and labels become your drones.

### Drones

- **Three drones of this mod**: the Leonida Lightning (5" 6S), the Bayside Buzz (65 mm whoop) and LeonidaFPV (by DeraFPV, 5" 6S). Each one
  brings its own model and OSD style, and you can mix them as you like.
- **Nine drones from libfpv**, from 26 g whoops to a 940 g long range drone: BetaFPV Air65 II, Fluid75 II, SkyDart350,
  vtx-slayer-one 3" and 4", 270 Supra, PropEater, Freestyler (5" 6S), and Nomade (7" long range).
- **Real parts behind them**: 11 motors, 10 propellers, 10 batteries, 5 cameras and 7 video transmitters. Some of them are
  fitted to blackbox logs of real flights.
- **Your own drones** as JSON files, with your own parts.

### Sound

- **Motor sound made from the motors themselves**: blade pass, motor whine and load, and a wobble from a damaged prop.
- **Two beepers**: the beacon on your buzzer switch, and the alarm for arming, low battery and failsafe.

## 2. In the goggles

- **Three OSD styles on the O key**:
  - **Analog**: the 30 x 16 grid of a classic OSD chip.
  - **HD**: the 53 x 20 grid of digital goggles.
  - **O4 style**: the layout of a modern digital goggles system, with height, distance, speeds, battery, signal bars,
    recording time and its messages.
- **98 OSD elements in 9 groups.** Place each one yourself, in 3 OSD profiles, the same way as in Betaflight.
- **13 OSD fonts**: the 11 fonts of Betaflight Configurator, and two Vice City fonts made for this mod, **Neon** and **Deco**,
  with their own icons and logo.
- **A goggles HUD** with signal bars, bitrate, the flight timer and a recording dot.
- **The goggles overlay and the Vice City fonts are optional.** G turns the overlay off, and you can use any of Betaflight's fonts.
- **A goggles view** (optional) with a fisheye lens, a goggles frame and the video noise of a weak signal.
- **Three cameras on the C key**: FPV, chase and line of sight from where your pilot stands.
- **Camera uptilt and field of view** that you set, and the FPV camera stays a little in front of walls, so you never see through
  them.
- **A stick overlay** in mode 2 for your videos.
- **A compass strip and a marker on your pilot**, so you always find your way back.
- **Your recording starts when you arm.** The mod can start NVIDIA ShadowPlay for you and stop it after the landing.

## 3. Racing

### The game's own drone races

- **Auto takeover, on from the start.** The mod takes the race drone as soon as you sit in it. You arm during the countdown and fly,
  with no extra key. You can turn it off and take the drone with F3.
- **Fly the game's drone races with your own radio and Betaflight.** The game
  still counts your gates and your time.
- **Gold, silver, bronze and DSQ** targets in your OSD, from the game's own par time.
- **Crash, press R, fly on.** You start again a few seconds back, on a launch pad.
- **The free flight of the Top Fun vans** works too.
- **A perfect radio link in races**, if you want it, so a wall does not end your run.
- **Live race telemetry from the game.** The mod reads the game's own race while you fly it: its state (countdown, racing,
  reset, finished), the course, the par time from the van's menu and the game's official finish time. It also counts the gates
  you pass.
- **That telemetry is in your goggles.** The race clock, the next gate as "GATE 3/12", and the medal you are on pace for show
  next to your Betaflight OSD. At the finish you see the game's own time and your medal.
- **Betaflight's own GPS lap timer runs with the race.** The mod puts the timer's gate on the start line and the finish, so the
  OSD lap elements show your current, previous and best laps, as on a real race quad with GPS. The home arrow points to the start.

### Your own tracks

- **Fly a line once, and the mod places the gates for you**, closer together in the turns. End near the start for laps, or
  anywhere else for a race from A to B.
- **Or mark each gate yourself** with a key or a switch on your radio. Gates tilt with your line, also straight down a tower.
- **The game's own race parts**: its gates with arrows, its race display, its race sounds, and a 3-2-1 countdown on a launch pad.
- **Laps or A to B**, with 0 to 99 laps.
- **A ghost of your best lap** flies with you, in a color and glow that you choose.
- **Personal bests** for each lap and each race, which follow the track, not the file name.
- **Crash, press R**: you are back on a pad at the last gate, facing the next one.
- **The pilot stands at the track.** Each track remembers where its pilot stood.

### Sharing

- **Share a track as one line of text.** Copy it, send it, paste it.
- **Submit tracks to all players** with a form on GitHub that the mod fills in for you. A person flies each track first.
- **Tracks from players** come to you from the web page of the mod, without a new version. Search them by name, player or area,
  and sort them by age, distance, length or name.
- **38 areas of the map** name where each track is.

## 4. Freestyle

- **The mod sees 33 tricks**: roll, snap roll, barrel roll, front flip, back flip, Split-S, power loop, Matty flip, barani, yaw spin,
  inverted yaw spin, rewind, juicy flick, Rubik's cube, power dive, building dive, stall, orbit, wall ride, knife edge, slide,
  near miss, skim, gap, Immelmann, grind, backwards dive, trippy spin, vanny roll, blind loop, wall tap, ceiling tap and perch.
- **The color of a badge shows how hard the trick is**: green for beginners, yellow for intermediate and pink for advanced.
- **It knows your camera angle.** Rolls and spins about the camera's axes count right, from 0 to 70 degrees of uptilt.
- **Combos up to x10.** Each new kind of trick in a row adds to the multiplier. The same trick again scores less, so variety wins.
- **Doubles and triples** when you repeat a rotation at once.
- **Bonus points** close to a wall and at high speed.
- **A crash loses the combo.** Land or disarm to keep it.
- **Your high score** is kept.
- **Near misses of cars, and slow wide Split-S and power loops** are counted too.
- **Combo art** with the trick names, the multiplier and the points, in Vice City colors.
- **No false tricks** from hard racing turns, tumbles or a paused game. And combos stay out of your races.

### Freestyle Trick Trainer

- **Five lessons** in the Freestyle tab: Roll, Yaw Spin, Split-S, Power Loop and Rewind. Each one has a short text, the steps and
  a link to a video by headmazta.
- **The mod coaches you.** After each try you see what you flew and one thing to change, for example "ROLL FURTHER: 60 DEGREES
  WERE MISSING" or "PULL SOONER".
- **Three clean tries in a row finish a lesson.**
- **Write your own lessons.** A trick is a small text file in `fpv-data\tricks`. The files in `tricks` are the examples.

### Freestyle challenges

- **Record a challenge with J.** Fly your line and do your tricks. Each trick becomes a zone at the place where you did it, for
  example a Split-S over the bridge, then a snap roll, then a slide down a roof.
- **Add gates to fly through** with your buzzer switch, for example between two trees.
- **Your score is the one to beat.**
- **Others fly the same tricks in the same places**, against the clock and for points. Miss one, and you can go back for it.
- **Share challenges like tracks**: as text, or to all players with the form.

## 5. Your drone and your pilot

- **Its own drone models**:
  - **Leonida Lightning**: a 5" freestyle drone.
  - **Bayside Buzz**: a whoop in 65 mm and 75 mm.
  - Pink and cyan propellers that spin with your motors.
  - A second look for each, from LeonidaFPV (by DeraFPV).
- **The drone you fly picks the model**, by the size of its motors.
- **No game files in the download.** The mod builds its models on your own computer, from your own game, in about two seconds.
- **A fully configurable LED strip.** Choose pink, cyan, blue, orange, green, red or purple in the F1 menu. Or set the colors, the
  layout and the effects in ReShade's ViceCityFPV tab or in Betaflight Configurator. The strip lights the ground around the drone at night.
- **Headlights** for the night: flood, spot, wide or off-road, bright or automatic, with a height that you set.
- **Your pilot stays in the street** with FPV goggles on the head and a radio in both hands, in your own clothes.
- **Move the player to the drone** with Y, to start the next flight from there.
- **Saved spots**: keep your favorite places, and go back to any of them from the menu. Seven places from WozFPV come with the mod,
  under **Spots from players**.

## 6. The city

- **People react to your drone by the game's own logic**, as in its drone races: they watch, they run away, and they call 911.
- **Or calm people down** with one key: nobody minds the drone, and the wanted level clears.
- **Hits are real.** A fast or heavy drone hurts people and can knock them over. Story characters are safe.
- **The drone hits the world**: buildings, the road, cars, people and props.
- **The city loads around the drone**, not around the player, so a long flight stays sharp.
- **The game's own display** while you fly, and the content pack of its drone races.

## 7. One menu for everything

- **F1 opens the menu**, on foot and in flight. In flight the drone waits for you.
- **Eight tabs**: Fly, Realism, Drone, OSD, Tracks, Freestyle, Radio and About.
- **Choose your drone** and its look, with a picture of each.
- **Set up your radio in 3D.**
- **Change every key**, with a warning when another program uses it.
- **Works with a controller** on foot: LB and a click of the right stick.
- **An app on the game's phone** that opens the menu (optional).
- **All of libfpv's own settings** are in ReShade's ViceCityFPV tab: rates, tuning, OSD layout, LEDs, camera, sound, radio
  channels, blackbox and the CLI.

## 8. What came from the earlier mods

These were first in the GTA V and Cyberpunk 2077 FPV mods, and they are all in Vice City:

- Real Betaflight with Configurator and CLI, the guided radio setup, and the keyboard and gamepad fallback.
- FPV, chase and line of sight cameras.
- Analog and HD OSD with goggles fonts, and the goggles view with lens, frame and video noise.
- The weak radio link behind walls and trees, and the GPS home arrow.
- Repair on arm, full realism with bent props, new props on P, and respawn on R or a switch.
- Betaflight's LED strip with light on the ground.
- Collision with the world and with people.
- The pilot with goggles and radio, and moving the player to the drone.
- The stick overlay, and recording from the moment you arm.
- Checkpoint races with the same keys, laps, ghost, personal bests and tracks as text.

Not here yet: the car radio while you fly, from the GTA V mod.

## 9. With thanks to NoclipFPV, LarpFPV and LeonidaFPV

Three other FPV mods for this game had great ideas. Noclip FPV Drone by NoclipFPV is where the wish for this mod came from. We
took over the ideas with credit, under the GPL-3.0, and changed them to fit this mod:

| Feature | From | What is different here |
|---|---|---|
| The idea to bring an FPV mod to this game | Noclip FPV Drone | Inspired this mod, which grew from our own earlier FPV mod |
| How to check for collisions | Noclip FPV Drone | The same options for the check, in our own flight code |
| People notice the drone and get hurt | LarpFPV | Also the option to use the game's own reactions |
| Knock-over | LarpFPV (fork by schuberty) | Only a heavy drone knocks people over |
| Camera that stays out of walls | LarpFPV | |
| Goggles and radio on the pilot | LarpFPV | Fitted with sliders, and with our own models |
| Models given to the game as loose files | LarpFPV | Built on your computer from a pack, with no game files in the download |
| Trick detector and combos | LeonidaFPV | More tricks: snap roll, barrel roll, orbit, Immelmann, slide, grind, near miss and more. Each trick has a place, so challenges can use it. Hard turns do not count |
| Freestyle challenges | New | Built on the trick detector: tricks become zones on the map, to share and beat |
| O4 style OSD | LeonidaFPV | A third style next to analog and HD, with height, distance and speed added |
| Compass and pilot marker | LeonidaFPV | The compass strip and the marker |
| Saved spots | LeonidaFPV | In the menu, with names |
| The original menu design | LeonidaFPV | Now with a look of our own. Eight tabs, our tracks and challenges in it, and a 3D radio from their radio model |
| Phone app | LeonidaFPV | Opens our menu. Off by default, because it changes the phone while the game runs |
| Second drone look | LeonidaFPV | An option next to our own models |

Thanks also to Hammerill: this mod grew from [gtaiv-fpv](https://github.com/hammerill/gtaiv-fpv), and
[libfpv](https://github.com/hammerill/libfpv) flies the drone. The lessons link to videos by
[headmazta](https://www.youtube.com/@headmazta).

[THIRD_PARTY.md](../THIRD_PARTY.md) lists every work and license.
