"""Write races.txt for the mod: the start and finish of each drone race course.

The mod moves Betaflight's lap timer gate from the start line to the finish
when the race placed the drone on a known course start. The mod ships no
course data. You make the file on your own machine from your own game files.

Input: a JSON file of the courses, as made from vicerpf's conversion of the
game's droneraces/all.zmt. It holds {"races": [{"start": [x, y, z],
"finish": {"pos": [x, y, z]}, "points": [[x, y, z, scale], ...]}, ...]}.
If a course has no finish zone, its last point is the finish.

Output: one line per course, "sx sy sz fx fy fz". Put it next to
ViceCityFPV.ini, in mods\\ViceCityFPV\\races.txt.

Usage: python race_finishes.py droneraces.json races.txt
"""
import json
import sys


def lines(courses):
    for r in courses:
        s = r["start"][:3]
        f = (r.get("finish") or {}).get("pos") or r["points"][-1]
        yield " ".join(f"{v:.3f}" for v in (*s, *f[:3]))


if __name__ == "__main__":
    src, dst = sys.argv[1:3]
    courses = json.load(open(src, encoding="utf-8"))["races"]
    out = list(lines(courses))
    open(dst, "w", encoding="ascii").write("\n".join(out) + "\n")
    print(f"{len(out)} courses written to {dst}")
    # self-check: a finish zone wins, and a course without one ends at its last point
    t = list(lines([{"start": [1, 2, 3], "finish": {"pos": [4, 5, 6]}, "points": [[7, 8, 9, 1]]},
                    {"start": [1, 2, 3], "points": [[7, 8, 9, 1.5]]}]))
    assert t == ["1.000 2.000 3.000 4.000 5.000 6.000", "1.000 2.000 3.000 7.000 8.000 9.000"], t
