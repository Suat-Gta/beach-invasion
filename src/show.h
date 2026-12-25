// Beach Invasion: the ship's shape and path, and where the beams strike. No game calls in here.
// The ship is an original design: a burning star inside two crowns of dishes that turn against each other.
#pragma once
#include <algorithm>
#include <cmath>

namespace show {

struct V3 { float x = 0, y = 0, z = 0; };
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, float k) { return {a.x * k, a.y * k, a.z * k}; }
inline float length(V3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
inline bool finite(V3 a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }

constexpr int kLow = 14, kHigh = 8, kParts = 2 + kLow + kHigh;
constexpr float kComing = 14, kAttack = 60, kLeaving = 9;  // seconds
constexpr float kOut = 300, kAhead = 45, kUp = 42;         // metres: where it starts, and where it hangs from the player
constexpr float kNearest = 14, kFurthest = 48;             // metres from the player to a strike
constexpr float kWarn = 0.5f, kFade = 0.35f;               // seconds: the beam before the blast, and after it

enum Kind { Star, Lamps, BigDish, Dish };
inline Kind kind(int i) { return i == 0 ? Star : i == 1 ? Lamps : i < 2 + kLow ? BigDish : Dish; }

struct Place { V3 at; float heading = 0; };  // from the ship's middle; forward is (-sin, cos)
inline Place part(int i, float time) {
    Place p;
    const Kind k = kind(i);
    if (k == Star) return p;
    if (k == Lamps) { p.at.z = -11, p.heading = time * 0.25f; return p; }
    const bool low = k == BigDish;
    const int n = low ? i - 2 : i - 2 - kLow;
    const float a = 6.2831853f * static_cast<float>(n) / static_cast<float>(low ? kLow : kHigh) + time * (low ? 0.35f : -0.6f);
    const float r = low ? 18.5f : 11.f;
    p.at = {-std::sin(a) * r, std::cos(a) * r, low ? -3.f : 9.f};
    p.heading = std::fmod(a, 6.2831853f);  // looking outwards
    return p;
}

// T: 0 out at sea, 1 over the beach. It slows down as it arrives.
inline V3 come(V3 far1, V3 over, float t) {
    const float k = std::clamp(t, 0.f, 1.f), ease = 1 - (1 - k) * (1 - k) * (1 - k);
    return far1 + (over - far1) * ease;
}
inline V3 leave(V3 over, V3 far1, float t) {
    const float k = std::clamp(t, 0.f, 1.f);
    return over + (far1 + V3{0, 0, 120} - over) * (k * k * k);
}
inline V3 sway(float time) { return {std::sin(time * 0.5f) * 1.5f, std::cos(time * 0.37f) * 1.5f, std::sin(time * 0.8f)}; }

// The direction with the most open water: WET counts the places with water in each of 16 directions. -1: no sea.
inline int seaward(const int wet[16]) {
    int best = -1, most = 0;
    bool same = true;  // the same answer everywhere says nothing about where the sea is
    for (int i = 1; i < 16; i++) same = same && wet[i] == wet[0];
    if (same) return -1;
    for (int i = 0; i < 16; i++) {
        const int sum = wet[i] * 2 + wet[(i + 1) % 16] + wet[(i + 15) % 16];
        if (wet[i] && sum > most) most = sum, best = i;
    }
    return best;
}

struct Dice {
    unsigned seed = 1;
    float roll() { seed = seed * 1664525u + 1013904223u; return static_cast<float>(seed >> 16) / 65536.f; }  // 0..1
};
// Strikes come faster as the attack goes on.
inline float pause(float into, float roll) { return std::max(0.5f, 1.5f - into * 0.02f) * (0.6f + roll * 0.8f); }

}  // namespace show
