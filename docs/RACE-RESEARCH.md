# Working out the drone races

Goal: learn how the game runs a drone race: its drone, gates, timing and
results. Then the mod can fly the race drone with libfpv, and reuse the race
framework for its own checkpoint races.

The mod's race watcher logs the basics on its own. ViceHook 0.4.0's console
and native tracer show what the race script does. Use a save with drone
races unlocked, and save the game first.

## What the mod logs by itself

While the player sits in the race drone (dzy200), `ViceCityFPV.log` gets:

- `race drone: the player sits in a dzy200 at X Y Z`: getting in.
- `race drone: at X Y Z heading H, N m flown`: once a second.
- `race drone: the player left it after N s, N m flown`: getting out.

The path lines trace the course. F3 does nothing during a race.

## ViceHook's tools

Open the console with the key left of 1. Every command and result also goes to
`mods\ViceConsole.log`. Traces go to `mods\ViceTrace.log`.

### 1. Which natives a race uses (about 2 minutes)

1. Stand next to the race start.
2. Type `trace count 10`.
3. Start the race within those 10 seconds.
4. When it ends, `ViceTrace.log` lists every native the game called, with a
   count for each. Do it again while passing a gate.

### 2. What the race does with its drone

1. In the race drone, type `GET_VEHICLE_PED_IS_USING me false`. The result
   is `$1`, the drone's handle.
2. Type `trace find` and then the number shown for `$1`.
3. Fly through two or three gates.
4. Type `untrace`.

`ViceTrace.log` now holds every game call that took the drone as an
argument: how the race reads its position, checks the gates, and so on.

### 3. Watch single natives

`trace NAME` or `trace PREFIX*` logs every call to those natives with their
arguments, for example `trace TASK_*` or a native found in step 1. Stop with
`untrace`.

### 4. Where the race sits in the story flow

`flow active` lists the active flow nodes. Run it before and during a race
and compare the two lists. A node that appears is the race's content. This
is the same flow that the mission replay mod uses.

### Scripted runs

Lines in `mods\ViceConsole.run` run each time the file changes, even with
the console closed. `wait MS` pauses between lines. This repeats a test
exactly. Only put commands there that you want to run at once.

## Next steps for the mod

1. From the traces: which natives check gates, and with what positions.
2. Test whether moving the frozen race drone with `SET_ENTITY_COORDS` (as
   the mod moves its own drone) still counts the gates.
3. Then the takeover: libfpv flies the race drone, and the game keeps its
   race.

## The game's own drone HUD and cockpit gauges

In the game's drone mode, the minimap gives way to an altimeter, and the
cockpits of aircraft show live gauges. Both most likely read the vehicle
the player sits in. So the likeliest way to get them for the mod's drone is
the takeover idea: the player sits in a dzy200, and libfpv moves that
vehicle. The HUD and gauges then show the drone's own height and speed,
with no drawing of our own.

Tests, one at a time, with the game saved first:

1. **What switches the HUD:** stand by a drone race start, type
   `trace count 10`, and start the race. Look in `ViceTrace.log` for HUD,
   MAP or radar natives. `_SET_RADAR_CONFIG_TYPE` (0x6E0415B22141DB98) is
   the first suspect, and `_SET_SHOW_MINIMAP_OVERRIDE` (0xA1EA197B49682366)
   the second.
2. **Call it by hand:** while the mod's drone flies, try that native from
   the console with each value the trace showed (`call 0xHASH ...` for a
   native ViceHook has no name for). Check whether the altimeter appears,
   and whether it reads the drone's height or the player's.
3. **Seated test:** spawn a dzy200 (`spawn vehicle KEY` with dzy200's key),
   then `SET_PED_INTO_VEHICLE me $1 -1`. Check whether the drone HUD comes up
   by itself.
4. **Cockpit gauges:** sit in a plane's cockpit in first person and run
   `trace count 10` while the gauges move. The natives found there tell
   whether the gauges are live data the mod can feed.

## Recording how people react

The pedestrian features copy the game's own reactions where they can. Each
experiment below shows a reaction the game already has, and the trace shows
which natives it uses. Run `trace count 10` in the ViceHook console, do the
action within the 10 seconds, and send `mods\ViceTrace.log`. Note in a line
what you did and what the people did.

1. **Walking into a group:** walk Jason into a group of people chatting or
   drinking coffee and stand in the middle of it.
2. **Bumping someone:** walk into one person, then sprint into one.
3. **Driving close:** drive slowly towards someone, then honk at them.
4. **Aiming:** aim a gun at someone without firing.
5. **Hitting with a car:** tap someone with a car at low speed.
6. **The race drone near people:** in a race, fly the game's own drone
   close to someone, to see whether the game makes them react to drones.

Number 1 also tests the pedestrian lookup: the log says which flags find
people.
