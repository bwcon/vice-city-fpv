"""Spots from players.

    python spots.py check EVENT.json REPORT.md    # reads the form of an issue, writes a table, prints good=true or false
    python spots.py apply EVENT.json REPORT.md    # also adds the spots to spots/spots.txt, but only if the comment
                                                  # of the event is "/approve CODE" with the code of exactly these spots
    python spots.py                               # the self-check

The workflow .github/workflows/spots.yml runs this. A line of the form: "name | by author | area | VS1.code". The third
part is for people only. The code is the one of src/spot_code.h: change both together. The map, the names and the
approval code are the ones of tools/tracks/tracks.py.
"""
import base64, importlib.util, json, os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
_spec = importlib.util.spec_from_file_location("tracks", os.path.join(HERE, "..", "tracks", "tracks.py"))
tracks = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(tracks)
SPOTS = os.path.join(HERE, "..", "..", "spots", "spots.txt")  # what the mod reads, the newest spot last
MARK = "# Vice City FPV spots"  # its first line starts so, or the mod does not take it (kListMark in src/spot_code.h)
CODE = re.compile(r"VS1\.([A-Za-z0-9_-]+)")
LINES = 50  # the lines in one form


def decode(code):
    """The code after "VS1." -> (x, y, z, heading, note), x to z in 0.1 m. None: damaged"""
    try:
        data = base64.urlsafe_b64decode(code + "=" * (-len(code) % 4))
    except ValueError:
        return None
    body, check = data[:-3], data[-3:]
    if len(body) < 5 or int.from_bytes(check, "little") != tracks.fnv(body, 2166136261, 16777619, 32) & 0xFFFFFF:
        return None
    at = 0

    def get():
        nonlocal at
        v = shift = 0
        while at < len(body) and shift < 35:
            b = body[at]
            at += 1
            v |= (b & 127) << shift
            shift += 7
            if b < 128:
                return v >> 1 ^ -(v & 1)
        return None
    values = [get() for _ in range(5)]
    if None in values:
        return None
    flags, x, y, z, heading = values
    if flags not in (0, 1) or any(abs(v) > 10000000 for v in (x, y, z)) or abs(heading) > 180:
        return None
    note = ""
    if flags:
        n = get()
        if n is None or not 1 <= n <= tracks.NAME or at + n != len(body):
            return None
        note = body[at:at + n].decode("latin-1")
        at += n
        if note != tracks.clean(note):
            return None
    return (x, y, z, heading, note) if at == len(body) else None


def spot_id(x, y, z):  # as spot_id in src/spot_code.h
    return f"{tracks.fnv(f'{tracks.tenth(x)} {tracks.tenth(y)} {tracks.tenth(z)}'.encode(), 1469598103934665603, 1099511628211, 64):016x}"


def problem(x, y, z, heading, note):
    """Why a spot cannot go in, or ''. The map is the one of problem in tools/tracks/tracks.py"""
    return "the spot is outside the map" if abs(x) > 200000 or abs(y) > 200000 or not -1000 <= z <= 30000 else ""


def share_line(name, author, code, x, y, z, heading, note):  # as share_line in src/spot_code.h
    return f"{name} | by {author or '-'} | {tracks.area(x, y)} | VS1.{code}\n"


def read_form(body):
    """The lines of the first field: spots as (name, author, code, x, y, z, heading, note), and what is wrong with the others."""
    field = re.search(r"### Spots\s*\n(.*?)(?=\n### |\Z)", body.replace("\r", ""), re.S)
    good, bad = {}, []
    for line in (field[1] if field else "").split("\n")[:LINES]:
        if not line.strip() or line.strip().startswith("```"):
            continue
        parts = line.split("|")
        name = tracks.clean(parts[0]) if len(parts) > 1 else ""
        code = CODE.search(line)
        spot = decode(code[1]) if code else None
        why = ("there is no name" if not name else "there is no code" if not code else
               "the code is damaged" if not spot else problem(*spot))
        if why:
            bad.append(f"`{name or 'a line'}`: {why}")
            continue
        author = tracks.clean(re.sub(r"^\s*by\s+", "", parts[1])) if len(parts) > 3 else ""
        good[spot_id(*spot[:3])] = (name, "" if author == "-" else author, code[1], *spot)
    return list(good.values()), bad


def known(file):
    """The ids of the spots that players have already"""
    with open(file, encoding="utf-8") as h:
        text = h.read()
    assert text.startswith(MARK), file
    return {spot_id(*s[:3]) for s in map(decode, CODE.findall(text)) if s}


def report(rows, bad, have):
    """The table for the reviewer, and the spots that can go in."""
    ok, table = [], []
    for row in rows:
        name, author, _, x, y, z, heading, note = row
        new = spot_id(x, y, z) not in have
        if new:
            ok.append(row)
        table.append(f"| `{name}` | {'`' + author + '`' if author else '-'} | {tracks.area(x, y)} | {x / 10:.1f}, {y / 10:.1f} | "
                     f"{z / 10:.1f} m | {heading} | {'`' + note + '`' if note else '-'} | {'new' if new else 'is in the list already'} |")
    text = (["| Name | By | Area | Place | Height | Heading | Note | |", "|---|---|---|---|---|---|---|---|"] + table) if table else ["No usable spot found."]
    if bad:
        text += ["", "Not used:", ""] + [f"- {b}" for b in bad] + ["", "Please use **Submit my spots** under Fly, Saved spots in the menu of the mod, which writes the lines for you."]
    return "\n".join(text) + "\n", ok


def how(rows):
    return ("\nFor the owner of this repository: to go to a spot first, copy its line from the form, and choose **Paste a spot** under Fly, "
            f"Saved spots. To give exactly these spots to all players, write this comment:\n\n```\n/approve {tracks.code(rows)}\n```\n") if rows else ""


def main(mode, event, out, file=SPOTS):
    with open(event, encoding="utf-8") as h:
        event = json.load(h)
    rows, bad = read_form(event["issue"]["body"] or "")
    table, ok = report(rows, bad, known(file))
    head, tail = "Spots in this form:\n\n", how(ok)
    if mode == "apply":
        if not tracks.approved(event["comment"]["body"] or "", ok):
            with open(out, "w", encoding="utf-8", newline="\n") as h:
                h.write("Not applied: the code is not for the spots in the form now. Read this table again.\n\n" + table + tail)
            print("good=false")
            return
        with open(file, "a", encoding="utf-8", newline="\n") as h:
            h.writelines(share_line(*row) for row in ok)
        head, tail = "Thank you! In a few minutes, every player has these spots under Fly, Saved spots, **Spots from players**:\n\n", ""
    with open(out, "w", encoding="utf-8", newline="\n") as h:
        h.write(head + table + tail)
    print("good=" + ("true" if ok else "false"))


# From tests/spot_check.cpp, which makes the same code, the same id and the same line.
SAMPLE = "ArfAA_B58gS0AShGbHkgZG93biB0aGUgc3RhaXJzITajwg"
SAMPLE_ID = "0c4f79b2a8b0927d"
SAMPLE_LINE = f"Roof of the mall | by Sam | Balsero | VS1.{SAMPLE}"


def selftest():
    import contextlib, io, tempfile
    spot = decode(SAMPLE)
    assert spot == (-28700, 7800, 313, 90, "Fly down the stairs!"), spot
    assert spot_id(*spot[:3]) == SAMPLE_ID and share_line("Roof of the mall", "Sam", SAMPLE, *spot) == SAMPLE_LINE + "\n"
    broken = SAMPLE[:9] + ("A" if SAMPLE[9] != "A" else "B") + SAMPLE[10:]
    assert decode(broken) is None and decode(SAMPLE[:-3]) is None and decode("") is None and decode("AAAAAAAAAAAA") is None
    line = f"Roof  of the mall! @you $(rm) `x` | by Sam | Moon | VS1.{SAMPLE}"
    body = (f"### Spots\n\n```text\n{line}\r\nAgain | by B | x | VS1.{SAMPLE}\nBad | by B | x | VS1.{broken}\nrubbish\n | by x | y | VS1.{SAMPLE}\n```\n\n"
            f"### Version\n\n1.0\n{line}\n")
    rows, bad = read_form(body)
    assert len(rows) == 1 and rows[0][:2] == ("Again", "B") and len(bad) == 3 and "damaged" in bad[0], (rows, bad)
    rows, bad = read_form("### Spots\n" + line)
    assert rows[0][:2] == ("Roof of the mall! you (rm) x", "Sam") and not bad
    assert read_form(f"### Spots\nA | by - | x | VS1.{SAMPLE}")[0][0][1] == "" and read_form("") == ([], [])
    assert problem(300000, 0, 0, 0, "") and problem(0, 0, 40000, 0, "") and not problem(*spot)
    with tempfile.TemporaryDirectory() as d:
        event, out, file = (os.path.join(d, x) for x in ("e.json", "r.md", "spots.txt"))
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
        assert said == "good=true" and "| `Again` | `B` | Balsero | -2870.0, 780.0 | 31.3 m | 90 | `Fly down the stairs!` | new |" in text, text
        assert run("apply", "/approve 123")[0] == "good=false" and open(file).read() == MARK + "\n"
        assert run("apply", approve)[0] == "good=true"
        assert open(file).read() == f"{MARK}\n{SAMPLE_LINE.replace('Roof of the mall | by Sam', 'Again | by B')}\n", open(file).read()
        assert run("check")[0] == "good=false" and run("apply", approve)[0] == "good=false"  # it is in the list now
    with open(SPOTS, encoding="utf-8") as h:  # the real list
        lines = h.read().splitlines()
    assert len(known(SPOTS)) == len(lines) - 1, "a line of spots.txt is damaged or is there twice"
    for line in lines[1:]:
        assert (name := tracks.clean(line.split("|")[0])) and line.startswith(name + " | by "), line
    print("spots.py ok")


if __name__ == "__main__":
    selftest() if len(sys.argv) < 4 else main(*sys.argv[1:4])
