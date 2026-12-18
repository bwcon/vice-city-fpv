# The mod's own models

These scripts put our own models into the game as new props. No game archive changes.

1. `prep.py` (Blender) makes a plain mesh and a 1024 x 1024 color picture from a `.glb`. It can also scale, turn, mirror and recolor the model.
2. `models.py` copies a small stock prop from your own game, puts each mesh and picture in a copy, and writes a type file with the new names.
   It also writes `release/drone.pack`, which has only our own bytes and the places of the others.
3. The release has `drone.pack`. On the player's computer, `src/modelpack.cpp` makes the same files from it and the player's own game.
4. `src/models.cpp` gives the files to the game at the first takeoff.

The written `.zdr` and `.ztyp` files hold parts of game files. Keep them on your computer. Do not put them into the repository or a release.
`models.py` stops if game bytes get into `drone.pack`.

```
blender -b --factory-startup --python prep.py -- "assets/models/Vice Drone 5 inch.glb" prep/vcfpv_frame5 30000 \
  side=2048 move=0.002,0.0752,0 scale=0.10965 turn=180 move=0,0,-0.0054
blender ... -- "assets/models/Meshy_AI_Samurai_Skyblade_20261214_texture.glb" prep/vcfpv_whoop65 20000 \
  move=0.0017,-0.0017,0 scale=0.04314 turn=180 move=0,0,-0.0006
blender ... -- "assets/models/Meshy_AI_Samurai_Skyblade_20261214_texture.glb" prep/vcfpv_whoop75 20000 \
  move=0.0017,-0.0017,0 scale=0.04973 turn=180 move=0,0,0.0023
blender ... -- goggles.glb prep/vcfpv_goggles 14000 yellow=20,215,230 clean=-0.016,0.056,0.0,0.016,0.0855,0.03
blender ... -- radio.glb prep/vcfpv_radio 16000 yellow=20,215,230 clean=-0.0225,0.0105,0.030,0.0240,0.0212,0.040 \
  clean=-0.0098,-0.0098,0.012,0.0102,0.0082,0.036 clean=-0.0075,-0.109,-0.0585,0.0125,-0.0975,-0.038 \
  clean=-0.021,0.0015,-0.060,0.022,0.0203,-0.048
python models.py "<game folder>" "<vicerpf.exe>" prep out
```

| Name | Model |
|---|---|
| `vcfpv_frame5` | 5" frame, nose to +Y, 178 mm (7") between the left and right motors and 140 mm (5.5") between front and back, which keeps the props out of the camera's view. The motors are around the origin, and the lowest point is 45 mm below it, where libfpv's 5" drones touch the ground. The motor places are in `kCrafts` in `src/models.cpp` |
| `vcfpv_prop5_pink`, `vcfpv_prop5_cyan` | 5.1" propellers (130 mm), made with `scale=0.863`. The cyan one is mirrored |
| `vcfpv_whoop65`, `vcfpv_whoop75` | The whoop in two sizes, because the game cannot scale a model. The number is the diagonal between motors in mm |
| `vcfpv_prop65_*`, `vcfpv_prop75_*` | Their propellers, 31 mm and 35 mm, to fit the ducts |
| `vcfpv_l5`, `vcfpv_l65`, `vcfpv_l75` and their `_prop_a`, `_prop_b` | The other look: LeonidaFPV's 5" quad (from a CC0 model by Innerscene Corp) and its two whoops (GPL-3.0). `leonida.py` turns its `.mesh` files into the input of `models.py` |
| `vcfpv_goggles`, `vcfpv_radio` | The pilot's gear. The `clean` steps take the marks of the mod that they were first made for off them. All our own models were made with Meshy AI (CC BY 4.0), see `THIRD_PARTY.md` |

If the game ends while it loads the models, `models\trying.txt` stays there, and the mod uses the game's own drone from then on. Delete that file to try again.
