"""Tracks from players.

    python tracks.py check EVENT.json REPORT.md    # reads the form of an issue, writes a table, prints good=true or false
    python tracks.py apply EVENT.json REPORT.md    # also adds the tracks to tracks/tracks.txt, but only if the comment
                                                   # of the event is "/approve CODE" with the code of exactly these tracks
    python tracks.py                               # the self-check

The workflow .github/workflows/tracks.yml runs this. A line of the form: "name | by author | what it is | VF1.code". The
third part is for people only. The code is the one of src/track.h: change both together.
"""
import base64, hashlib, json, math, os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
TRACKS = os.path.join(HERE, "..", "..", "tracks", "tracks.txt")  # what the mod reads, the newest track last
MARK = "# Vice City FPV tracks"  # its first line starts so, or the mod does not take it (kListMark in src/race.cpp)
CODE = re.compile(r"VF1\.([A-Za-z0-9_-]+)")
SPOT = 1000  # metres from the first gate to the pilot, kSpotMax in src/track.h
with open(os.path.join(HERE, "..", "..", "src", "areas.h"), encoding="utf-8") as h:  # the map's areas
    h = h.read()
    AREAS = [(n, float(x), float(y)) for n, x, y in re.findall(r'\{"([^"]+)", (-?\d+), (-?\d+)\}', h)]
    NEAR = float(re.search(r"kNearArea = (\d+)", h)[1])
TRICKS = 34  # the last one in src/trick_rules.h
SKIMS = (9, 13, 14)  # skim, lawn mower (scored by the second), near miss (wherever a car is): never a zone
NAME, LINES, GATES = 48, 50, 250  # the length of a name, the lines in one form, the gates of a track


def clean(name):  # the same rules as clean_name in src/track.h
    return re.sub(r" +", " ", re.sub(r"[^A-Za-z0-9 ',.!?&()/:-]", "", name)).strip()[:NAME].strip()


def fnv(data, h, prime, bits):
    for b in data:
        h = (h ^ b) * prime % (1 << bits)
    return h


def decode(code):
    """The code after "VF1." -> (point to point, [(x, y, z, heading, radius, pitch, trick)], the pilot's (x, y, z, heading) or None),
    x to z and radius in 0.1 m. None: damaged"""
    try:
        data = base64.urlsafe_b64decode(code + "=" * (-len(code) % 4))
    except ValueError:
        return None
    body, check = data[:-3], data[-3:]
    if len(body) < 3 or int.from_bytes(check, "little") != fnv(body, 2166136261, 16777619, 32) & 0xFFFFFF:
        return None
    values, v, shift = [], 0, 0
    for b in body:
        v |= (b & 127) << shift
        shift += 7
        if b < 128:
            values.append(v >> 1 ^ -(v & 1))
            v = shift = 0
        elif shift > 28:
            return None
    if shift or len(values) < 2:
        return None
    flags, n, rest = values[0], values[1], values[2:]
    same, spot, freestyle = flags & 2, flags & 4, flags & 8
    each = (5 if same else 6) + (1 if freestyle else 0)
    if flags > 15 or not 2 <= n <= GATES or len(rest) != n * each + (1 if same else 0) + (4 if spot else 0) + (1 if freestyle else 0):
        return None
    radius = rest.pop(0) if same else None
    if spot:
        spot, rest = rest[:4], rest[4:]
    if freestyle and not 0 <= rest.pop(0) <= 99999999:  # the score to beat
        return None
    gates, last = [], [0] * 5
    for i in range(0, len(rest), each):
        last = [a + b for a, b in zip(last, rest[i:i + 5])]
        trick = rest[i + each - 1] if freestyle else 0
        if not 0 <= trick <= 63:
            return None
        gates.append((*last[:4], radius if same else rest[i + 5], last[4], trick))
    return bool(flags & 1), gates, (*(a + b for a, b in zip(spot[:3], gates[0])), spot[3]) if spot else None


def area(x, y):  # as area_of in src/areas.h, from 0.1 m
    far, name = min((math.hypot(ax - x / 10, ay - y / 10), n) for n, ax, ay in AREAS)
    return ("near " if far > NEAR else "") + name


def track_id(p2p, gates):  # as track_id in src/track.h
    text = "".join(f"{tenth(x)} {tenth(y)} {tenth(z)} {h} {tenth(r)};" + (f"p{p};" if p else "") + (f"t{t};" if t else "") for x, y, z, h, r, p, t in gates)
    return f"{fnv((text + ('point_to_point' if p2p else 'circuit')).encode(), 1469598103934665603, 1099511628211, 64):016x}"


def tenth(v):
    return f"{'-' if v < 0 else ''}{abs(v) // 10}.{abs(v) % 10}"


def steps(p2p, gates):
    pairs = list(zip(gates, gates[1:])) + ([] if p2p else [(gates[-1], gates[0])])
    return [math.dist(a[:3], b[:3]) / 10 for a, b in pairs]


def problem(p2p, gates, spot):
    """Why a track cannot go in, or ''"""
    if any(abs(g[0]) > 200000 or abs(g[1]) > 200000 or not -1000 <= g[2] <= 30000 for g in gates):
        return "a gate is outside the map"
    if any(not 5 <= g[4] <= 200 or abs(g[5]) > 90 or abs(g[3]) > 360 for g in gates):
        return "a gate has a wrong size or angle"
    if gates[0][6:] and gates[0][6] or any(g[6] in SKIMS or g[6] > TRICKS for g in gates if g[6:]):
        return "a trick is not possible there"
    if spot and (math.dist(spot[:2], gates[0][:2]) > SPOT * 10 + 20 or abs(spot[2]) > 30000 or abs(spot[3]) > 360):
        return "the pilot stands more than 1 km from the start"
    far = steps(p2p, gates)
    if max(far) > 2000:
        return "two gates are more than 2 km apart"
    return "it is shorter than 20 m" if sum(far) < 20 else ""


def kind(p2p, gates):
    return "freestyle" if any(g[6] for g in gates) else "A to B" if p2p else "laps"


def about(p2p, gates):
    tricks = sum(1 for g in gates if g[6])
    return f"{kind(p2p, gates)}, {f'{tricks} tricks' if tricks else f'{len(gates)} gates'}, {sum(steps(p2p, gates)):.0f} m, {area(*gates[0][:2])}"


def share_line(name, author, code, p2p, gates, spot):  # as share_line in src/track.h
    return f"{name} | by {author or '-'} | {about(p2p, gates)} | VF1.{code}\n"


def read_form(body):
    """The lines of the first field: tracks as (name, author, code, point to point, gates, pilot), and what is wrong with the others."""
    field = re.search(r"### Tracks\s*\n(.*?)(?=\n### |\Z)", body.replace("\r", ""), re.S)
    good, bad = {}, []
    for line in (field[1] if field else "").split("\n")[:LINES]:
        if not line.strip() or line.strip().startswith("```"):
            continue
        parts = line.split("|")
        name = clean(parts[0]) if len(parts) > 1 else ""
        code = CODE.search(line)
        track = decode(code[1]) if code else None
        why = ("there is no name" if not name else "there is no code" if not code else
               "the code is damaged" if not track else problem(*track))
        if why:
            bad.append(f"`{name or 'a line'}`: {why}")
            continue
        author = clean(re.sub(r"^\s*by\s+", "", parts[1])) if len(parts) > 3 else ""
        good[track_id(*track[:2])] = (name, "" if author == "-" else author, code[1], *track)
    return list(good.values()), bad


def known(file):
    """The ids of the tracks that players have already"""
    with open(file, encoding="utf-8") as h:
        text = h.read()
    assert text.startswith(MARK), file
    return {track_id(*t[:2]) for t in map(decode, CODE.findall(text)) if t}


def report(rows, bad, have):
    """The table for the reviewer, and the tracks that can go in."""
    ok, table = [], []
    for row in rows:
        name, author, _, p2p, gates, spot = row
        new = track_id(p2p, gates) not in have
        if new:
            ok.append(row)
        low, high = min(g[2] for g in gates) / 10, max(g[2] for g in gates) / 10
        table.append(f"| `{name}` | {'`' + author + '`' if author else '-'} | {kind(p2p, gates)} | {len(gates)} | "
                     f"{sum(steps(p2p, gates)):.0f} m | {area(*gates[0][:2])}: {gates[0][0] / 10:.0f}, {gates[0][1] / 10:.0f} | "
                     f"{f'{spot[0] / 10:.0f}, {spot[1] / 10:.0f}' if spot else '-'} | {low:.0f} to {high:.0f} m | {'new' if new else 'is in the list already'} |")
    text = (["| Name | By | Type | Gates | Length | Start | Pilot | Height | |", "|---|---|---|---|---|---|---|---|---|"] + table) if table else ["No usable track found."]
    if bad:
        text += ["", "Not used:", ""] + [f"- {b}" for b in bad] + ["", "Please use **Submit my tracks** in the track menu of the mod, which writes the lines for you."]
    return "\n".join(text) + "\n", ok


def code(rows):  # ties an approval to the tracks that the reviewer read. A changed form has another code
    return hashlib.sha256(json.dumps(rows).encode()).hexdigest()[:32]


def how(rows):
    return ("\nFor the owner of this repository: to fly a track first, copy its line from the form, and choose **Paste a track** in the track menu. "
            f"To give exactly these tracks to all players, write this comment:\n\n```\n/approve {code(rows)}\n```\n") if rows else ""


def approved(comment, rows):
    return bool(rows) and comment.strip() == "/approve " + code(rows)


def main(mode, event, out, file=TRACKS):
    with open(event, encoding="utf-8") as h:
        event = json.load(h)
    rows, bad = read_form(event["issue"]["body"] or "")
    table, ok = report(rows, bad, known(file))
    head, tail = "Tracks in this form:\n\n", how(ok)
    if mode == "apply":
        if not approved(event["comment"]["body"] or "", ok):
            with open(out, "w", encoding="utf-8", newline="\n") as h:
                h.write("Not applied: the code is not for the tracks in the form now. Read this table again.\n\n" + table + tail)
            print("good=false")
            return
        with open(file, "a", encoding="utf-8", newline="\n") as h:
            h.writelines(share_line(*row) for row in ok)
        head, tail = "Thank you! In a few minutes, every player has these tracks in the track menu, under **From players**:\n\n", ""
    with open(out, "w", encoding="utf-8", newline="\n") as h:
        h.write(head + table + tail)
    print("good=" + ("true" if ok else "false"))


# From tests/track_check.cpp, which makes the same code and the same id.
SAMPLE = "DAgopQHHAQu0AZG_A7h7SIEBGJ4FyAFGDif2AYYBIdwDxAG-AoUBa-cCswHJ9t0"
SAMPLE_ID = "9531cd23028059b9"
FREESTYLE = "GgilAccBC7QBmEORvwO4e0iBARgoAJ4FyAFGDifwAQj2AYYBIdwDxAEoGL4ChQFr5wKzASgA93PN"
FREESTYLE_ID = "3f7e597b68fe554f"
SAMPLE_LINE = f"Again | by B | laps, 4 gates, 130 m, Balsero | VF1.{SAMPLE}"


def selftest():
    import contextlib, io, tempfile
    p2p, gates, spot = decode(SAMPLE)
    assert spot == (-28700, 7800, 30, 90), spot
    assert not p2p and len(gates) == 4 and track_id(p2p, gates) == SAMPLE_ID, track_id(p2p, gates)
    assert gates[0] == (-28617, 7900, 36, -65, 20, 12, 0) and gates[3][3:] == (0, 20, 0, 0), gates
    free = decode(FREESTYLE)
    assert track_id(*free[:2]) == FREESTYLE_ID and [g[6] for g in free[1]] == [0, 4, 12, 0] and about(*free[:2]).startswith("freestyle, 2 tricks"), free
    broken = SAMPLE[:9] + ("A" if SAMPLE[9] != "A" else "B") + SAMPLE[10:]
    assert decode(broken) is None and decode(SAMPLE[:-3]) is None and decode("") is None and decode("AAAA") is None
    line = f"Beach  loop! @you $(rm) `x` | by Sam | laps, 999 gates | VF1.{SAMPLE}"
    body = (f"### Tracks\n\n```text\n{line}\r\nAgain | by B | x | VF1.{SAMPLE}\nBad | by B | x | VF1.{broken}\nrubbish\n | by x | y | VF1.{SAMPLE}\n```\n\n"
            f"### Version\n\n1.0\n{line}\n")
    rows, bad = read_form(body)
    assert len(rows) == 1 and rows[0][:2] == ("Again", "B") and len(bad) == 3 and "damaged" in bad[0], (rows, bad)
    rows, bad = read_form("### Tracks\n" + line)
    assert rows[0][:2] == ("Beach loop! you (rm) x", "Sam") and not bad
    assert read_form(f"### Tracks\nA | by - | x | VF1.{SAMPLE}")[0][0][1] == "" and read_form("") == ([], [])
    assert problem(True, [(0, 0, 0, 0, 20, 0), (30000, 0, 0, 0, 20, 0)], None) and problem(True, [(0, 0, 0, 0, 20, 0), (50, 0, 0, 0, 20, 0)], None)
    assert problem(False, [(0, 0, 99999, 0, 20, 0), (500, 0, 0, 0, 20, 0)], None) and not problem(*rows[0][3:])
    assert problem(*rows[0][3:5], (0, 0, 30, 90)) and area(-28617, 7900) == "Balsero" and area(-90000, 90000).startswith("near ")
    other = [("Other", *rows[0][1:])]
    assert approved(f"/approve {code(rows)}\r\n", rows) and not approved(f"/approve {code(rows)}", other) and not approved("/approve " + code([]), [])
    with tempfile.TemporaryDirectory() as d:
        event, out, file = (os.path.join(d, x) for x in ("e.json", "r.md", "tracks.txt"))
        with open(file, "w") as h:
            h.write(MARK + "\n")

        def run(mode, comment=""):
            with open(event, "w", encoding="utf-8") as h:
                json.dump({"issue": {"body": body}, "comment": {"body": comment}}, h)
            with contextlib.redirect_stdout(io.StringIO()) as said:
                main(mode, event, out, file)
            return said.getvalue().strip(), open(out, encoding="utf-8").read()
        said, text = run("check")
        approve = re.search(r"/approve \w+", text)[0]
        assert said == "good=true" and "| `Again` | `B` | laps | 4 |" in text and "Balsero: -2862, 790 | -2870, 780 |" in text and "new" in text
        assert run("apply", "/approve 123")[0] == "good=false" and open(file).read() == MARK + "\n"
        assert run("apply", approve)[0] == "good=true"
        assert open(file).read() == f"{MARK}\n{SAMPLE_LINE}\n", open(file).read()
        assert run("check")[0] == "good=false" and run("apply", approve)[0] == "good=false"  # it is in the list now
    with open(TRACKS, encoding="utf-8") as h:  # the real list
        lines = h.read().splitlines()
    assert len(known(TRACKS)) == len(lines) - 1, "a line of tracks.txt is damaged or is there twice"
    for line in lines[1:]:
        assert (name := clean(line.split("|")[0])) and line.startswith(name + " | by "), line
    print("tracks.py ok")


if __name__ == "__main__":
    selftest() if len(sys.argv) < 4 else main(*sys.argv[1:4])
