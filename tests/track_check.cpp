// The share code of tracks, the text around it, and the address of the form.
// tools/tracks/tracks.py has the same sample: both must read it the same way.
#undef NDEBUG
#include "../src/track.h"

#include <cassert>
#include <cstdio>

using namespace race;

static void same_course(const Track &t) {
    Track back;
    assert(decode(encode(t), back) && back.gates.size() == t.gates.size() && back.point_to_point == t.point_to_point);
    assert(track_id(back) == track_id(t) && back.has_spot == t.has_spot);
    for (int i = 0; i < 4 && t.has_spot; ++i) assert(std::fabs(back.spot[i] - t.spot[i]) < (i < 3 ? 0.11f : 0.51f));
    Track file;  // and through a race file
    assert(parse(format(back), file) && track_id(file) == track_id(t) && file.has_spot == t.has_spot && (!t.has_spot || std::fabs(file.spot[3] - back.spot[3]) < 0.1f));
}

int main() {
    Track t;
    t.name = "Beach loop", t.author = "Sam";
    t.gates = {{-2861.74f, 790.03f, 3.64f, -64.8f, 2, 12.2f}, {-2828.21f, 799.98f, 7.09f, -57.5f, 2, -7.9f},
               {-2815.86f, 806.66f, 5.44f, 179.6f, 2, 89.7f}, {-2800.04f, 800.04f, -0.02f, -0.3f, 2, -0.2f}};
    t.has_spot = true, t.spot[0] = -2870.04f, t.spot[1] = 780, t.spot[2] = 3, t.spot[3] = 90.2f;
    const std::string code = encode(t), id = track_id(t);
    std::printf("SAMPLE = \"%s\"\nSAMPLE_ID = \"%s\"\n", code.c_str() + 4, id.c_str());
    same_course(t);
    t.point_to_point = true;
    same_course(t);
    assert(track_id(t) != id);
    t.gates[1].radius = 3.5f;  // not all the same size
    same_course(t);
    t.point_to_point = false, t.gates[1].radius = 2;

    {  // a freestyle challenge
        Track f = t, back;
        f.point_to_point = true, f.target = 4300, f.gates[1].radius = 12, f.gates[1].trick = 4, f.gates[2].trick = 12;
        std::printf("FREESTYLE = \"%s\"\nFREESTYLE_ID = \"%s\"\n", encode(f).c_str() + 4, track_id(f).c_str());
        same_course(f);
        assert(decode(encode(f), back) && back.target == 4300 && back.gates[1].trick == 4 && back.gates[2].trick == 12 && trick_count(back) == 2);
        assert(parse(format(f), back) && back.target == 4300 && back.gates[1].trick == 4);
        assert(share_line(f).find("freestyle, 2 tricks") != std::string::npos);
        back.target = 0;
        assert(track_id(back) == track_id(f));
        back.gates[1].trick = 0;
        assert(track_id(back) != track_id(f));
    }
    t.has_spot = false;  // the pilot's place is no part of the course
    same_course(t);
    assert(track_id(t) == id && encode(t).size() < code.size());
    t.has_spot = true;
    assert(area_of(-376, 1787) == "Bayside" && area_of(1400, 2300) == "Vice Beach" && area_of(-9000, 9000).rfind("near ", 0) == 0);

    // damaged anywhere: no track
    Track no;
    for (size_t i = 4; i < code.size(); ++i) {
        std::string bad = code;
        bad[i] = bad[i] == 'A' ? 'B' : 'A';
        Track other;
        assert(!decode(bad, other) || track_id(other) == id);  // the last character has spare bits
    }
    assert(!decode(code.substr(0, code.size() - 4), no) && !decode("VF1.", no) && !decode("VF1.AAAA", no) && !decode("", no));

    // the line, and back, between other text and Windows line ends
    const std::string line = share_line(t);
    assert(line.rfind("Beach loop | by Sam | laps, 4 gates, 130 m, Balsero | VF1.", 0) == 0);
    std::vector<Track> all = parse_all("hello\r\n" + line + "Second | by - | x | " + code + "\r\nVF1.rubbish\r\n");
    assert(all.size() == 2 && all[0].name == "Beach loop" && all[0].author == "Sam" && all[1].name == "Second" && all[1].author.empty());
    all = parse_all(code);
    assert(all.size() == 1 && all[0].name.empty());
    all = parse_all(format(t));  // a race file, as older versions copied it
    assert(all.size() == 1 && all[0].name == "Beach loop" && parse_all("nothing").empty());
    assert(clean_name("  a   b|c\xC3\xA9@d ") == "a bcd" && clean_name(std::string(60, 'x')).size() == kNameMax);

    // the address: everything in it, then as many as fit, then none
    size_t used = 0;
    std::string url = submit_url("https://x", "1.0", {line}, used);
    assert(used == 1 && url.rfind("https://x/issues/new?template=tracks.yml&version=1.0&title=%5BTracks%5D+Beach+loop&tracks=Beach+loop+%7C+by+Sam+%7C+laps", 0) == 0);
    assert(url.find(code) != std::string::npos && url.compare(url.size() - 3, 3, "%0A") == 0);
    std::vector<std::string> many(40, line);
    url = submit_url("https://x", "1.0", many, used);
    assert(used > 5 && used < 40 && url.size() <= kUrlMax && url.find("+tracks&tracks=") != std::string::npos);
    Track big;
    for (int i = 0; i < 100; ++i) big.gates.push_back({float(i * 23.7 - 900), float(std::sin(i * 0.4) * 300), 20 + float(i % 7) * 3.3f, float(i * 31 % 360 - 180), 2, float(i * 7 % 40 - 20)});
    same_course(big);
    submit_url("https://x", "1.0", {share_line(big)}, used);
    std::printf("100 gates: a code of %d characters\n", int(encode(big).size()));
    assert(used == 1);  // 100 gates still fit
    while (big.gates.size() < kMaxGates) big.gates.push_back(big.gates[big.gates.size() - 100]);
    same_course(big);
    url = submit_url("https://x", "1.0", {share_line(big)}, used);
    assert(used == 0 && url.find("clipboard") != std::string::npos && url.size() < kUrlMax);
    big.gates.push_back(big.gates[0]);
    assert(!decode(encode(big), no));
    std::puts("track_check ok");
}
