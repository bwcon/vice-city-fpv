// The share code of spots, the text around it, and the address of the form.
// tools/spots/spots.py has the same sample: both must read it the same way.
#undef NDEBUG
#include "../src/spot_code.h"

#include <cassert>
#include <cstdio>

using namespace spot_code;

static Spot round_trip(const Spot &s) {
    Spot back{};
    assert(decode(encode(s), back) && spot_id(back) == spot_id(s) && back.note == race::clean_name(s.note));
    assert(std::fabs(back.x - s.x) < 0.051f && std::fabs(back.y - s.y) < 0.051f && std::fabs(back.z - s.z) < 0.051f);
    assert(std::fabs(std::remainder(back.heading - s.heading, 360.0f)) <= 0.5f);
    return back;
}

int main() {
    Spot s{-2870.04f, 780.0f, 31.26f, 90.2f, "Roof of the mall", "Sam", "Fly down the stairs!"};
    const std::string code = encode(s), id = spot_id(s);
    std::printf("SAMPLE = \"%s\"\nSAMPLE_ID = \"%s\"\n", code.c_str() + 4, id.c_str());
    round_trip(s);
    Spot plain = s;
    plain.note.clear(), plain.heading = 359.7f;  // no note, and a heading past 180
    assert(round_trip(plain).heading == 0 && encode(plain).size() < code.size() && spot_id(plain) == id);
    plain.heading = -190;
    assert(round_trip(plain).heading == 170);
    plain.x += 0.2f;
    assert(spot_id(plain) != id);
    Spot junk = s;
    junk.note = "  a   b|c\xC3\xA9@d ";
    assert(round_trip(junk).note == "a bcd");
    junk.note = std::string(70, 'n');
    assert(round_trip(junk).note.size() == race::kNameMax);

    // damaged anywhere: no spot, or the same one (the last character has spare bits)
    Spot no{};
    for (size_t i = 4; i < code.size(); ++i) {
        std::string bad = code;
        bad[i] = bad[i] == 'A' ? 'B' : 'A';
        Spot other{};
        assert(!decode(bad, other) || (spot_id(other) == id && other.note == s.note));
    }
    assert(!decode(code.substr(0, code.size() - 4), no) && !decode("VS1.", no) && !decode("VS1.AAAAAAAAAAAA", no) && !decode("", no) && !decode("VF1." + code.substr(4), no));

    // the line, and back, between other text and Windows line ends; junk in the names
    const std::string line = share_line(s);
    std::printf("%s", line.c_str());
    assert(line == "Roof of the mall | by Sam | Balsero | " + code + "\n");
    std::vector<Spot> all = parse_all("hello\r\n" + line + "Sec<o>nd $x | by - | x | " + code + "\r\nVS1.rubbish\r\nA track | by B | x | VF1.AAAA\r\n");
    assert(all.size() == 2 && all[0].name == "Roof of the mall" && all[0].author == "Sam" && all[0].note == s.note);
    assert(all[1].name == "Second x" && all[1].author.empty() && spot_id(all[1]) == id);
    all = parse_all(code);
    assert(all.size() == 1 && all[0].name.empty() && parse_all("nothing").empty());
    Spot unnamed = s;
    unnamed.name = "@@", unnamed.author = "";
    assert(share_line(unnamed).rfind("Spot | by - | Balsero | VS1.", 0) == 0);

    // the address: everything in it, then as many as fit
    size_t used = 0;
    std::string url = submit_url("https://x", "1.0", {line}, used);
    assert(used == 1 && url.rfind("https://x/issues/new?template=spots.yml&version=1.0&title=%5BSpots%5D+Roof+of+the+mall&spots=Roof+of+the+mall+%7C+by+Sam+%7C+Balsero", 0) == 0);
    assert(url.find(code) != std::string::npos && url.compare(url.size() - 3, 3, "%0A") == 0);
    std::vector<std::string> many(40, line);
    url = submit_url("https://x", "1.0", many, used);
    assert(used > 5 && used < 40 && url.size() <= race::kUrlMax && url.find("%5BSpots%5D+" + std::to_string(used) + "+spots&spots=") != std::string::npos);
    assert(submit_url("https://x", "1.0", {}, used).empty() && used == 0);
    std::puts("spot_check ok");
}
