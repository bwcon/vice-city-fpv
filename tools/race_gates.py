"""Write races.txt for the mod: the start, finish and gates of each drone race.

In a race takeover the mod uses the course whose start is where the race
placed the drone. It moves Betaflight's lap timer gate to the finish, and the
home point to the last gate passed. The mod ships no course data. You make
the file on your own machine from your own game files.

Input: a JSON file of the courses, as made from vicerpf's conversion of the
game's droneraces/all.zmt. It holds {"races": [{"start": [x, y, z],
"finish": {"pos": [x, y, z]}, "points": [[x, y, z, scale], ...]}, ...]}.
Each point is a gate, the last one the finish. If a course has no finish
zone, its last point is the finish.

Output: one line per course, "sx sy sz fx fy fz" and then "x y z scale" for
each gate. Put it next to ViceCityFPV.ini, in mods\\ViceCityFPV\\races.txt.

Usage: python race_gates.py droneraces.json races.txt
"""
import json
import sys


def lines(courses):
    for r in courses:
        f = (r.get("finish") or {}).get("pos") or r["points"][-1]
        numbers = [*r["start"][:3], *f[:3]]
        for p in r["points"]:
            numbers += p[:4]
        yield " ".join(f"{v:.3f}" for v in numbers)


if __name__ == "__main__":
    # self-check: a finish zone wins, and a course without one ends at its last point
    t = list(lines([{"start": [1, 2, 3], "finish": {"pos": [4, 5, 6]}, "points": [[7, 8, 9, 1]]},
                    {"start": [1, 2, 3], "points": [[7, 8, 9, 1.5]]}]))
    assert t == ["1.000 2.000 3.000 4.000 5.000 6.000 7.000 8.000 9.000 1.000",
                 "1.000 2.000 3.000 7.000 8.000 9.000 7.000 8.000 9.000 1.500"], t
    src, dst = sys.argv[1:3]
    with open(src, encoding="utf-8") as f:
        out = list(lines(json.load(f)["races"]))
    with open(dst, "w", encoding="ascii") as f:
        f.write("\n".join(out) + "\n")
    print(f"{len(out)} courses written to {dst}")
