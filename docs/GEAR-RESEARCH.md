# Working out the outfit system (pilot goggles)

Goal: put a headset on the player while the drone flies, through the game's
own outfit functions, which ViceHook can call by id. LarpFPV puts on the
`gogglestech` catalogue preset (0xBEA2CBB6), a black VR-style headset, but
it reaches the outfit system through its own runtime, not through game
functions.

## What we know

- VISE's trainer equips clothing. Its strings name `_SET_PRESET_OUTFIT_FOR_PED`
  and an "inventory transaction", so both routes work on build 1.0.2.1.
- VISE's native map lists about 60 outfit functions with their hashes. The
  likeliest for one item:
  - `PED::_SET_PRESET_OUTFIT_FOR_PED` (0x047A20AA90AD25A6)
  - `MISC::_REQUEST_OUTFIT_FROM_PED` (0x0D705C30D6E46F42), then
    `MISC::_INSERT_OUTFIT_COLLECTION_ITEM` (0x702229C7017811F7) and
    `MISC::_FORCE_APPLY_OUTFIT_FROM_COLLECTION_TO_PED` (0x445E49C55E96BD9E)
  - `INVENTORY::_APPLY_INVENTORY_ITEM_TO_PED` (0x33E80177B03DA5B6)
- No one has published their arguments. The trace below shows how the
  game's own scripts call them.

## Trace a clothing change (about 5 minutes)

Save the game first. Use a safehouse wardrobe or a clothing store: the
game's own scripts do the change there, and ViceHook's tracer sees only the
game's own calls, not other mods'.

1. Stand at the wardrobe. Open the ViceHook console (the key left of 1).
2. Type `trace count 10` and press Enter. Close the console.
3. Within 10 seconds, put on a hat or glasses, then take it off again.
4. Open the console. Type `trace _SET_PRESET_OUTFIT_FOR_PED` and press
   Enter. Close the console, then change one item again.
5. Open the console. Type `untrace`.
6. Send `mods\ViceTrace.log` and `mods\ViceConsole.log`.

Step 3's count lists every function the wardrobe called. Step 4 logs the
arguments of the likeliest one. If step 3 shows other outfit functions
(names with OUTFIT, COLLECTION or INVENTORY), trace those by name the same
way.

## Then

With the arguments known, the mod puts the headset on at launch, keeps what
the player wore, and puts it back at landing. Each call is checked with
`nativeExists` first, so a missing function switches the goggles off and
nothing else.
