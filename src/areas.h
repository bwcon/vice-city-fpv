// The general area of a place on the map, by the nearest of these points.
// tools/tracks/tracks.py reads this table too: one {"Name", x, y} per area.
#pragma once

#include <cmath>
#include <string>

namespace race {

constexpr float kNearArea = 1500;  // metres: farther away it is only "near" the area

constexpr struct {
    const char *name;
    float x, y;
} kAreas[] = {
    {"Ambrosia", -2674, 3900},
    {"Balsero", -2640, 850},
    {"Bayside", -347, 1700},
    {"Belville", -1373, 2702},
    {"Big Pine", -4700, -2461},
    {"Buckskin Swamp", -4000, 860},
    {"Capri", -6650, 430},
    {"Crosstown", -735, 908},
    {"Dalton Island", 1850, -980},
    {"Decor District", -251, 2212},
    {"Downtown", -100, 30},
    {"Draper Island", -7413, 5068},
    {"Emerald Springs", -3366, 2726},
    {"Gloriana Key", 673, -1839},
    {"Grassrivers", -4100, -1900},
    {"Grayson", -5766, 6600},
    {"Hamlet", -2500, -3310},
    {"Key Lento", -2098, -5551},
    {"La Perle", -637, 1915},
    {"Little Cuba", -1100, 250},
    {"Millport", -1000, 6260},
    {"Moreau Sawmill", -3520, 7559},
    {"Ocean Beach", 1600, 900},
    {"Peacock Bay", -1266, -1654},
    {"Port Gellhorn", -5900, 4500},
    {"Ranchers", -1449, 6525},
    {"Rockridge", -1303, 960},
    {"Salton", -1450, -250},
    {"South Kelly County", -5314, 1097},
    {"Southside", -1697, -2186},
    {"Tequesta", -924, -993},
    {"Vice Beach", 1353, 2246},
    {"Vice City Airport", -1650, -550},
    {"Waning Sands", -250, 3830},
    {"Washington Beach", 1214, 1730},
    {"Watson Bay", -4500, -3150},
    {"Waxman Island", 257, 507},
    {"West Kalaga", -4049, 7183},
};

inline std::string area_of(float x, float y) {
    const char *name = "";
    float least = 1e9f;
    for (const auto &a : kAreas)
        if (const float m = std::hypot(a.x - x, a.y - y); m < least) least = m, name = a.name;
    return (least > kNearArea ? "near " : "") + std::string(name);
}

}  // namespace race
