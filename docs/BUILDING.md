# Build the mod

You need MSYS2 with the MinGW-w64 toolchain, CMake, Ninja, and Python 3 with Pillow and NumPy (for the OSD fonts).

## 1. Build libfpv

The mod uses the `sync-1.6.1` branch of bwcon/libfpv. Put it next to this repository.

```
git clone --recurse-submodules -b sync-1.6.1 https://github.com/bwcon/libfpv ../libfpv
cmake -S ../libfpv -B ../libfpv/build/win -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/mingw-w64-x86_64.cmake
cmake --build ../libfpv/build/win
```

## 2. Build the mod

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DLIBFPV_DIR=../libfpv
cmake --build build
ctest --test-dir build
cmake --build build --target package
```

`package` fills `build/install` with the files for the game folder.

### The drone models

The package gets the mod's own models only if you give it two things:

```
cmake -S . -B build -DDRONE_PACK=<drone.pack> -DVICERPF_DIR=<folder of the unpacked vicerpf 0.3.3 release>
```

`tools/models/models.py` writes `drone.pack` (see `tools/models/README.md`). Without them the mod flies the game's drone.
To test the pack without the game, copy `drone.pack` and `vicerpf.exe` into an empty folder and run
`build/models_check <folder> <folder>/vicerpf.exe`.

## 3. Make a release

1. Use a new build folder, for example `build-release`. An old `build/install` can hold your own `defaults.diff.txt`.
2. Do the steps above in that folder.
3. Make sure that `install` has no `.ini`, `.log`, `.zdr`, `.ztyp` or `defaults.diff.txt` file.
4. Zip the two folders in `install` (`mods` and `bin`).

If `assets/osd/boot-logo.png` exists on your computer, the font tool puts that picture into the OSD fonts.
Without the file, the fonts show the text "Vice City FPV". The file is not in the repository.

## Logo and goggles sticker (optional)

`python tools/make_promo.py <picture>` makes the banner and the cover in `docs/media`.

`assets/logo/logo.html` is a spare logo. `sh tools/render_logo.sh spare.jpg` draws it. It needs Chrome, and Python with Pillow.
The goggles frame already has its sticker. The text at the top of `tools/place_sticker.py` tells how to put a new one on a clean frame.

## Race gates (optional)

`tools/race_gates.py` writes `races.txt` from your own game files. This repository has no course data.
Read the text at the top of the script for the input format.

## Tracks from players

The menu of the mod opens the form `.github/ISSUE_TEMPLATE/tracks.yml` with the tracks in it. The workflow
`.github/workflows/tracks.yml` then does this:

1. It checks each track and writes a table as a comment. The issue gets the label "ready for review" or "needs a fix".
2. You fly the track: copy its line from the form, and choose **Paste a track** in the menu (F1, Tracks, My tracks).
3. You write the comment `/approve CODE`. The table shows the code. Only the owner of the repository can do this.
4. The workflow adds the track to `tracks/tracks.txt`, puts that file on the web page of the repository and closes the issue.
   The mod reads it from there (`kUrl` in `src/online.cpp`). The next package has the file too.

To refuse a track, close the issue. To remove a track later, delete its line in `tracks/tracks.txt`.
The table also shows the area of the map (`src/areas.h`) and where the pilot stands.

The page itself (`index.html`, the trailer and the pictures) is on the branch `gh-pages`. The workflow adds the two lists to it.

One time, after the repository is public: open **Settings**, then **Pages**, and set the source to **GitHub Actions**.
To test with another list, set `TracksUrl=http://localhost:8000/tracks.txt` under `[Race]` in `ViceCityFPV.ini`
and start `python -m http.server` in the folder `tracks`.

- The form must be on the default branch of the repository in `kRepo` (`src/race.cpp`).
- `GITHUB_TOKEN` needs the right to write. The workflow asks for it itself.
- `src/track.h` and `tools/tracks/tracks.py` have the same share code. `ctest` checks both with the same track.

## Notes for developers

`docs/dev` has the prompts for the OSD icon sheets.
