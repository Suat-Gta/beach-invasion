// Beach Invasion, TEST BUILD: a ship comes in from the sea, strikes the beach with beams and explosions, and ten of the
// game's own aliens chase the people near by.
//
// The alien is the game's own character css_ufoara_m_00: nothing of it is in this mod, only its name's key.
// Rows and the key only leave a request; the script loop does the work, one alien a turn, because spawnPed waits.
// Built against the ViceHook 0.27.0 SDK and Kerosene's addon interface 1.3.
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cwchar>
#include "natives.h"
#include "kerosene_addon.h"
#include "show.h"

#define MOD_ID "moddev.beachinvasion"  // never changes: Kerosene saves the settings under it
#define MOD_NAME "Beach Invasion"
#define MOD_VERSION "0.2"

constexpr uint64_t ALIEN = 0x193DE05CAD8D5822ull;  // css_ufoara_m_00
constexpr int MOST = 10;
constexpr float HUNT = 60, LOST = 150;             // metres: how far they look for people; further from you they go

struct Alien { Ped ped, target; double think = 0; };

static HMODULE g_module;
static const KeroseneApiV1* g_kerosene;
static bool g_on, g_rowStale = true;
static int g_ask;                      // 1 on, 2 off, 3 the other way round
static int g_hunters, g_panic;         // switches: they hunt you too; the crowd runs
static Alien g_aliens[MOST];
static int g_made, g_tries, g_refused;  // of this wave; refused: spawns in a row that the game said no to
static double g_downAt;                // when the last alien fell, 0 while one stands
static double g_clock;                 // seconds of game time
static char g_notice[160];
static KeroItem g_row;

static void logf(const char* format, ...) {
    char text[256] = "[BeachInvasion] ";
    va_list args;
    va_start(args, format);
    vsnprintf(text + 16, sizeof text - 16, format, args);
    va_end(args);
    logLine(text);
}
static bool filming();
static void say(const char* text) {
    logf("notice: %s", text);
    if (filming()) return;
    if (g_kerosene) snprintf(g_notice, sizeof g_notice, MOD_NAME ": %s", text);  // Kerosene's tick shows it
    else showNotification(text);
}

// natives.h types this result as 32 bits, and model keys are 64
static uint64_t modelOf(Ped p) { return vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, p); }
static bool exists(Entity p) { return p.valid() && ENTITY::DOES_ENTITY_EXIST(p); }
static float away(Vector3 a, Vector3 b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }
static Vector3 place(Ped p) { return ENTITY::GET_ENTITY_COORDS(p, FALSE); }

// Only what is surely ours: the game may give an old handle to somebody else.
static void removeAlien(Alien& a) {
    alignas(16) Ped it = a.ped;
    if (exists(it) && modelOf(it) == ALIEN && it != PLAYER::PLAYER_PED_ID()) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&it));
    a = Alien{};
}

static int alive() {
    int n = 0;
    for (const Alien& a : g_aliens) n += exists(a.ped) && !ENTITY::IS_ENTITY_DEAD(a.ped);
    return n;
}

static void stop(const char* why) {
    if (!g_on) return;
    g_on = false, g_rowStale = true;
    for (Alien& a : g_aliens) removeAlien(a);
    logf("off: %s", why);
}

static void start() {
    if (g_on) return;
    g_rowStale = true;  // also when it is refused below: the row shows On by now
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!exists(me) || ENTITY::IS_ENTITY_DEAD(me)) return say("Wait until you are in control of your character");
    if (PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE)) return say("Get out of the vehicle first");
    if (!CAM::IS_SCREEN_FADED_IN() || !CAM::IS_GAMEPLAY_CAM_RENDERING()) return say("Wait until the game's camera is back");
    g_on = true;
    g_made = g_tries = g_refused = 0, g_downAt = 0;
    say("They are coming");
}

// A place for alien number N: a wide arc ahead of the camera, on the ground, not in water. FALSE: no good place there.
static bool spot(Vector3 me, int n, Vector3* out) {
    const float heading = CAM::GET_GAMEPLAY_CAM_ROT(2).z + (static_cast<float>(n % MOST) - 4.5f) * 0.22f;
    const float far1 = 16.f + static_cast<float>((n * 7) % 10) + static_cast<float>(n / MOST) * 4;
    Vector3 p = me;
    p.x -= std::sin(heading) * far1, p.y += std::cos(heading) * far1;
    Vector3 above = p;
    above.z += 6;
    alignas(16) float ground[4] = {-10000}, normal[4] = {}, water[4] = {-10000};
    const bool known = MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(above, reinterpret_cast<Any>(ground), reinterpret_cast<Any>(normal)) != FALSE;
    if (known && std::isfinite(ground[0])) {
        if (std::fabs(ground[0] + 1 - me.z) > 6) return false;  // a roof or a pit
        p.z = ground[0] + 1;
    }
    if (WATER::GET_WATER_HEIGHT(above, reinterpret_cast<Any>(water)) && std::isfinite(water[0]) && water[0] > p.z - 0.8f) return false;
    *out = p;
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}

static void bringOne(Ped me) {
    if (g_made >= MOST) return;
    if (g_tries >= MOST * 3 || g_refused >= 3) {  // a refused spawn can take many seconds
        g_made = MOST;
        if (!alive()) stop("no alien could be made"), say("The alien could not be loaded here. ViceHook.log says why");
        else say("Some aliens found no place to stand");
        return;
    }
    const Vector3 at = place(me);
    Vector3 p;
    if (!spot(at, g_tries++, &p)) return;
    Ped made;
    const float facing = std::atan2(p.x - at.x, at.y - p.y);  // towards you: forward is (-sin, cos)
    const bool ok = spawnPed(ALIEN, p, facing, &made) != FALSE && exists(made);  // waits some frames
    logf("alien %d at %.1f %.1f %.1f: %s", g_made + 1, p.x, p.y, p.z, ok ? "made" : "refused");
    if (!ok) return void(g_refused++);
    g_refused = 0;
    if (!g_on || modelOf(made) != ALIEN) {  // switched off while it waited
        Alien late;
        late.ped = made;
        return removeAlien(late);
    }
    g_aliens[g_made] = Alien{};
    g_aliens[g_made].ped = made;
    g_aliens[g_made].think = g_clock + 0.2;  // an order in the frame it is made can be lost
    if (++g_made == MOST) logf("all %d are here", MOST);
}

// The nearest person who isn't an alien, dead, hidden, or part of a mission. Few aliens on each: TAKEN counts them.
static Ped prey(const Alien& hunter, Ped me) {
    static Entity all[1024];
    const int n = std::min(worldGetAll(VH_WORLD_PEDS, all, 1024), 1024);
    const Vector3 from = place(hunter.ped);
    Ped best;
    float nearest = HUNT;
    for (int i = 0; i < n; i++) {
        const Ped p = all[i];
        if (p == hunter.ped || !exists(p) || (p == me && !g_hunters)) continue;
        int taken = 0;
        for (const Alien& a : g_aliens) taken += &a != &hunter && a.target == p;
        const float d = away(place(p), from) + static_cast<float>(taken) * 15;
        if (!(d < nearest) || modelOf(p) == ALIEN || ENTITY::IS_ENTITY_DEAD(p) || !ENTITY::IS_ENTITY_VISIBLE(p) || !PED::IS_PED_HUMAN(p)) continue;
        if (p != me && ENTITY::IS_ENTITY_A_MISSION_ENTITY(p)) continue;
        nearest = d, best = p;
    }
    return best;
}

static void think(Alien& a, Ped me) {
    if (!a.ped.valid() || g_clock < a.think) return;
    a.think = g_clock + 1;
    if (!exists(a.ped) || modelOf(a.ped) != ALIEN) return void(a = Alien{});
    if (away(place(a.ped), place(me)) > LOST) return logf("an alien is too far away: removed"), removeAlien(a);
    if (ENTITY::IS_ENTITY_DEAD(a.ped)) return;  // it stays where it fell until the end
    const bool good = exists(a.target) && !ENTITY::IS_ENTITY_DEAD(a.target) && (a.target != me || g_hunters) &&
                      away(place(a.target), place(a.ped)) < HUNT * 1.5f;
    if (good && PED::IS_PED_IN_COMBAT(a.ped, a.target)) return;
    if (!good) a.target = prey(a, me);
    if (a.target.valid()) {
        TASK::TASK_COMBAT_PED(a.ped, a.target, 0, 0, 0, 0);
        a.think = g_clock + 3;  // time to get there before it is asked again
    } else {
        TASK::TASK_WANDER_STANDARD(a.ped, 10.f, 10);
        a.think = g_clock + 4;
    }
}

// ---------- The ship ----------
// Built from the game's own objects, by their names' keys; show.h says where each one goes. Stages: the parts are made
// hidden high above you, it comes in from the sea, attacks, and leaves.
enum class Stage { None, Making, Coming, Attack, Leaving };
constexpr uint64_t PART_KEYS[] = {
    0x3AB87BC294CBA22Aull,  // prop_am_ld_mission_ufo_nuclear_sun_01a
    0x37016265B01BC1E2ull,  // le_b_prop_am_light_ufo_01a
    0x66CE2174D1BA185Cull,  // prop_am_satellite_dish_l_02a
    0x425D7A99AF00D4C2ull,  // prop_am_satellite_dish_l_01a
};
struct Strike { bool on = false, done = false; show::V3 at; double hitAt = 0; };

static Stage g_stage;
static double g_since, g_nextStrike;
static bool g_aliensCame;  // with this ship
static Entity g_parts[show::kParts];
static int g_nextPart;
static bool g_kindRefused[4];
static show::V3 g_far, g_over, g_ship;
static Strike g_strikes[6];
static show::Dice g_dice;
static int g_engine;                                          // the engine's sound
static int g_explosions = 1, g_lights = 1, g_withAliens = 1, g_quiet;  // switches
static KeroHud g_hud;
static KeroItem g_shipRow;
static int g_askShip;

static show::V3 v3(Vector3 v) { return {v.x, v.y, v.z}; }
static Vector3 vec(show::V3 v) { return Vector3{v.x, v.y, v.z}; }

static int sound(const wchar_t* file, show::V3 at, float range, float volume, BOOL loop) {
    wchar_t path[MAX_PATH + 40];
    const DWORD n = GetModuleFileNameW(g_module, path, MAX_PATH);
    wchar_t* end = n && n < MAX_PATH ? wcsrchr(path, L'\\') : nullptr;
    if (!end) return 0;
    swprintf(end + 1, static_cast<size_t>(path + MAX_PATH + 40 - end - 1), L"BeachInvasion\\%ls", file);
    const int id = audioPlayAt(path, vec(at), range, volume, loop);
    static bool told;
    if (!id && !told) told = true, logf("no sound: the files in the BeachInvasion folder can't be played");
    return id;
}

// Written before the first use of each function that nobody has tried here: if the game closes, the last line says which.
static void firstUse(bool& told, const char* what) { if (!told) told = true, logf("first use of %s", what); }

static void removePart(Entity& p, uint64_t key) {
    alignas(16) Entity it = p;
    if (exists(it) && modelOf(it) == key) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&it));
    p = Entity{};
}

static void shipAway(const char* why) {
    if (g_stage == Stage::None) return;
    g_stage = Stage::None, g_rowStale = true;
    for (int i = 0; i < show::kParts; i++) removePart(g_parts[i], PART_KEYS[show::kind(i)]);
    for (Strike& s : g_strikes) s.on = false;
    if (g_engine) audioStop(g_engine), g_engine = 0;
    logf("ship gone: %s", why);
}

static void to(Stage s, const char* name) {
    g_stage = s, g_since = g_clock, g_rowStale = true;
    logf("ship: %s", name);
}

static float waterAt(show::V3 p) {  // the level, or a very low number for none
    alignas(16) float level[4] = {-10000};
    return WATER::GET_WATER_HEIGHT(vec(p), reinterpret_cast<Any>(level)) && std::isfinite(level[0]) ? level[0] : -10000.f;
}

static void callShip() {
    if (g_stage != Stage::None) return;
    g_rowStale = true;
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!exists(me) || ENTITY::IS_ENTITY_DEAD(me)) return say("Wait until you are in control of your character");
    if (!CAM::IS_SCREEN_FADED_IN() || !CAM::IS_GAMEPLAY_CAM_RENDERING()) return say("Wait until the game's camera is back");
    const show::V3 at = v3(place(me));
    if (!show::finite(at)) return;
    int wet[16] = {};
    for (int i = 0; i < 16; i++)
        for (const float d : {60.f, 120.f, 200.f, 280.f}) {
            const float a = static_cast<float>(i) * 0.3926991f;
            wet[i] += waterAt({at.x - std::sin(a) * d, at.y + std::cos(a) * d, at.z + 30}) > -9000;
        }
    const int sea = show::seaward(wet);
    const float a = sea >= 0 ? static_cast<float>(sea) * 0.3926991f : CAM::GET_GAMEPLAY_CAM_ROT(2).z;
    logf("water in 16 directions: %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d", wet[0], wet[1], wet[2], wet[3], wet[4], wet[5], wet[6],
         wet[7], wet[8], wet[9], wet[10], wet[11], wet[12], wet[13], wet[14], wet[15]);
    logf("sea: %s, heading %.2f", sea >= 0 ? "found" : "not found, it comes from where you look", a);
    const show::V3 way{-std::sin(a), std::cos(a), 0};
    g_far = at + way * show::kOut + show::V3{0, 0, 25};
    g_over = at + way * show::kAhead + show::V3{0, 0, show::kUp};
    g_ship = at + show::V3{0, 0, 90};
    g_nextPart = 0, g_aliensCame = false;
    for (bool& r : g_kindRefused) r = false;
    g_dice.seed = GetTickCount();
    to(Stage::Making, "making its parts");
}

static void makePart() {
    const int i = g_nextPart++;
    const show::Kind k = show::kind(i);
    if (g_kindRefused[k]) return;  // a refused spawn can take many seconds: ask once for each kind
    Entity made;
    const bool ok = spawnObject(PART_KEYS[k], vec(g_ship), &made) != FALSE && exists(made);  // waits some frames
    if (!ok) {
        g_kindRefused[k] = true;
        return logf("part %d (kind %d): refused", i, k);
    }
    if (g_stage != Stage::Making) return removePart(made, PART_KEYS[k]);  // called off while it waited
    ENTITY::SET_ENTITY_VISIBLE(made, FALSE);
    ENTITY::SET_ENTITY_COLLISION(made, FALSE, FALSE, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(made, TRUE);
    static bool told;
    firstUse(told, "SET_ENTITY_LOD_DIST");
    ENTITY::SET_ENTITY_LOD_DIST(made, 1000);
    g_parts[i] = made;
}

static void moveShip(show::V3 at) {
    g_ship = at;
    const float t = static_cast<float>(g_clock - std::floor(g_clock / 10000) * 10000);
    for (int i = 0; i < show::kParts; i++) {
        if (!g_parts[i].valid()) continue;
        if (!exists(g_parts[i])) { g_parts[i] = Entity{}; continue; }
        const show::Place p = show::part(i, t);
        ENTITY::SET_ENTITY_COORDS(g_parts[i], vec(at + p.at), FALSE, FALSE, FALSE, FALSE, 0.f);
        ENTITY::SET_ENTITY_HEADING(g_parts[i], p.heading);
    }
    if (g_engine) audioMove(g_engine, vec(at));
}

// A place on the ground for a strike, never near the player or a mission character. FALSE: not this time.
static bool aimStrike(Ped me, show::V3* out) {
    const show::V3 at = v3(place(me));
    const float a = g_dice.roll() * 6.2831853f, d = show::kNearest + 2 + g_dice.roll() * (show::kFurthest - show::kNearest - 2);
    show::V3 p = at + show::V3{-std::sin(a) * d, std::cos(a) * d, 0};
    alignas(16) float ground[4] = {-10000}, normal[4] = {};
    if (MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(vec(p + show::V3{0, 0, 12}), reinterpret_cast<Any>(ground), reinterpret_cast<Any>(normal)) &&
        std::isfinite(ground[0]) && std::fabs(ground[0] - at.z) < 14) p.z = ground[0];
    else p.z = at.z - 1;
    p.z = std::max(p.z, waterAt(p + show::V3{0, 0, 12}));
    static Entity all[1024];
    const int n = std::min(worldGetAll(VH_WORLD_PEDS, all, 1024), 1024);
    for (int i = 0; i < n; i++) {
        if (all[i] == me || !exists(all[i])) continue;
        const float d1 = show::length(v3(place(all[i])) - p);
        if (d1 >= 12) continue;
        if (modelOf(all[i]) == ALIEN ? d1 < 7 : ENTITY::IS_ENTITY_A_MISSION_ENTITY(all[i]) != FALSE) return false;  // nor on their own
    }
    *out = p;
    return show::finite(p);
}

static void strikesTick(Ped me) {
    for (Strike& s : g_strikes) {
        if (!s.on) continue;
        if (!s.done && g_clock >= s.hitAt) {
            s.done = true;
            if (show::length(v3(place(me)) - s.at) < show::kNearest - 2) { s.on = false; continue; }  // you ran into it: no blast
            if (g_explosions) {
                static bool told;
                firstUse(told, "ADD_EXPLOSION");
                FIRE::ADD_EXPLOSION(vec(s.at + show::V3{0, 0, 0.5f}), 0, 1.f, TRUE, FALSE, 0.6f);
            }
        }
        if (g_clock > s.hitAt + show::kFade) s.on = false;
    }
    if (g_stage != Stage::Attack || g_clock < g_nextStrike) return;
    // Not while the player is dead or the game shows something else: the strikes are aimed around them
    if (ENTITY::IS_ENTITY_DEAD(me) || !CAM::IS_SCREEN_FADED_IN() || !CAM::IS_GAMEPLAY_CAM_RENDERING()) return void(g_nextStrike = g_clock + 1.5);
    g_nextStrike = g_clock + show::pause(static_cast<float>(g_clock - g_since), g_dice.roll());
    for (Strike& s : g_strikes) {
        if (s.on) continue;
        if (aimStrike(me, &s.at)) s.on = true, s.done = false, s.hitAt = g_clock + show::kWarn, sound(L"beam.wav", s.at, 120, 0.8f, FALSE);
        else g_nextStrike = g_clock + 0.15;  // somewhere else, soon
        return;
    }
}

static void lightsTick() {
    if (!g_lights) return;
    static bool told;
    firstUse(told, "DRAW_LIGHT_WITH_RANGE");
    const float beat = 0.75f + 0.25f * static_cast<float>(std::sin(g_clock * 5));
    GRAPHICS::DRAW_LIGHT_WITH_RANGE(vec(g_ship - show::V3{0, 0, 16}), 120, 255, 190, 70.f, 12.f * beat);
    for (const Strike& s : g_strikes)
        if (s.on) GRAPHICS::DRAW_LIGHT_WITH_RANGE(vec(s.at + show::V3{0, 0, 3}), 120, 255, 190, 22.f, s.done ? 30.f : 14.f);
}

static void shipTurn() {
    if (g_stage == Stage::None) return;
    if (g_stage == Stage::Making) {
        makePart();
        if (g_stage != Stage::Making || g_nextPart < show::kParts) return;
        int have = 0;
        for (const Entity& p : g_parts) have += exists(p);
        logf("ship: %d of %d parts", have, show::kParts);
        if (have < 6) return shipAway("too few parts"), say("The ship could not be made here. ViceHook.log says why");
        moveShip(g_far);
        for (const Entity& p : g_parts) if (exists(p)) ENTITY::SET_ENTITY_VISIBLE(p, TRUE);
        g_engine = sound(L"engine.wav", g_far, 380, 0.9f, TRUE);
        sound(L"horn.wav", g_far, 700, 1.f, FALSE);
        return to(Stage::Coming, "coming in from the sea");
    }
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!exists(me)) return;  // a loading screen
    if (show::length(v3(place(me)) - g_over) > 600) return shipAway("you are far away");
    const float into = static_cast<float>(g_clock - g_since);
    const show::V3 sway = show::sway(static_cast<float>(std::fmod(g_clock, 10000)));
    switch (g_stage) {
    case Stage::Coming:
        moveShip(show::come(g_far, g_over, into / show::kComing) + sway);
        if (into < show::kComing) break;
        to(Stage::Attack, "attacking");
        sound(L"horn.wav", g_over, 500, 1.f, FALSE);
        g_nextStrike = g_clock + 1.5;
        break;
    case Stage::Attack:
        moveShip(g_over + sway);
        if (g_on) g_aliensCame = true;
        else if (g_withAliens && !g_aliensCame && !PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE) && !ENTITY::IS_ENTITY_DEAD(me) &&
                 CAM::IS_SCREEN_FADED_IN() && CAM::IS_GAMEPLAY_CAM_RENDERING()) g_ask = 1;  // else start() refuses, every turn
        if (into > show::kAttack) to(Stage::Leaving, "leaving"), sound(L"horn.wav", g_over, 500, 1.f, FALSE);
        break;
    case Stage::Leaving:
        moveShip(show::leave(g_over, g_far, into / show::kLeaving) + sway * (1 - std::min(1.f, into / show::kLeaving)));
        if (into > show::kLeaving) return shipAway("it has left");
        break;
    default: break;
    }
    strikesTick(me);
    lightsTick();
}

// The part of the line from A to B that is on the screen, as the game only gives places that are. FALSE: neither end is.
static bool onScreen(const KeroseneApiV1* k, show::V3 a, show::V3 b, float* from, float* end) {
    const auto at = [k](show::V3 p, float* xy) {
        const float w[3] = {p.x, p.y, p.z};
        return k->world_to_screen(k->context, w, xy) == KEROSENE_OK && std::isfinite(xy[0]) && std::isfinite(xy[1]);
    };
    const bool seesA = at(a, from), seesB = at(b, end);
    if (seesA && seesB) return true;
    if (!seesA && !seesB) return false;
    show::V3 in = seesA ? a : b, out = seesA ? b : a;
    float* edge = seesA ? end : from;
    at(in, edge);
    for (int i = 0; i < 9; i++) {
        const show::V3 mid = (in + out) * 0.5f;
        float xy[2];
        if (at(mid, xy)) in = mid, edge[0] = xy[0], edge[1] = xy[1];
        else out = mid;
    }
    return true;
}

// Kerosene calls this to draw over the game: the beams. No natives in here.
static void KEROSENE_CALL drawBeams(void*, const KeroHudFrameV1*) {
    const KeroseneApiV1* k = g_kerosene;
    if (!k || g_stage == Stage::None) return;
    for (const Strike& s : g_strikes) {
        if (!s.on) continue;
        float from[2], end[2];
        if (!onScreen(k, g_ship - show::V3{0, 0, 12}, s.at, from, end)) continue;
        const float left = static_cast<float>(s.hitAt - g_clock);  // below 0: it has struck
        const float power = left > 0 ? 0.25f + 0.5f * (1 - left / show::kWarn) : std::max(0.f, 1 + left / show::kFade);
        const auto color = [power](uint32_t rgb, float alpha) { return rgb << 8 | static_cast<uint32_t>(255 * std::clamp(alpha * power, 0.f, 1.f)); };
        k->draw_line(k->context, from[0], from[1], end[0], end[1], left > 0 ? 8.f : 34.f, color(0x3CFFB0, 0.35f));
        k->draw_line(k->context, from[0], from[1], end[0], end[1], left > 0 ? 2.f : 10.f, color(0xE8FFF6, 1));
        k->draw_circle(k->context, end[0], end[1], left > 0 ? 14.f : 40.f, 0, color(0x9CFFD8, 0.5f));
    }
}

static bool filming() { return g_quiet != 0; }

static void loopTurn() {
    const float frame = MISC::GET_FRAME_TIME();
    g_clock += frame > 0 ? std::min(frame, 0.1f) : 0;
    const int ask = g_ask;
    g_ask = 0;
    if (ask == 1 || (ask == 3 && !g_on)) start();
    else if (ask) stop("asked"), g_rowStale = true, say("The aliens are gone");
    const int ship = g_askShip;
    g_askShip = 0;
    if (ship == 1 || (ship == 3 && g_stage == Stage::None)) callShip();
    else if (ship) shipAway("asked"), stop("the attack was called off"), g_rowStale = true, say("It is over");
    if (!(frame > 0)) return;
    shipTurn();
    if (!g_on) return;
    const Ped me = PLAYER::PLAYER_PED_ID();
    if (!exists(me)) return;  // a loading screen
    bringOne(me);
    if (!g_on || PLAYER::PLAYER_PED_ID() != me) return;  // it may have waited: go on with the new character next turn
    // Two a turn: looking for people is the expensive part
    static int next;
    for (int i = 0; i < 2; i++) next = (next + 1) % MOST, think(g_aliens[next], me);
    if (g_panic) PLAYER::SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME(me);
    if (g_made < MOST || alive()) return void(g_downAt = 0);
    if (g_downAt == 0) g_downAt = g_clock, say("You are safe. For now");
    if (g_clock - g_downAt > 20) stop("every alien is down");  // time to film them
}

// ---------- Door 1: Kerosene (F4 > Addons > Beach Invasion) ----------
static void KEROSENE_CALL onRow(void*, int32_t on) { g_ask = on ? 1 : 2; }
static void KEROSENE_CALL onShipRow(void*, int32_t on) { g_askShip = on ? 1 : 2; }
static void KEROSENE_CALL onShipKey(void*, KeroHotkey, uint32_t event) { if (event == KEROSENE_HOTKEY_DOWN) g_askShip = 3; }
static void KEROSENE_CALL onSwitch(void* flag, int32_t on) { *static_cast<int*>(flag) = on != 0; }
static void KEROSENE_CALL onHotkey(void*, KeroHotkey, uint32_t event) { if (event == KEROSENE_HOTKEY_DOWN) g_ask = 3; }
static void KEROSENE_CALL onState(void*, char* out, uint32_t cap) {
    static const char* const STAGES[] = {"No ship", "The ship is being made", "The ship is coming", "Attack", "The ship is leaving"};
    snprintf(out, cap, "%s, %d aliens", STAGES[static_cast<int>(g_stage)], g_on ? alive() : 0);
}
static void KEROSENE_CALL onEvent(void*, const KeroEventV1* e) { if (e->type == KEROSENE_EVENT_EFFECTS_OFF) g_ask = g_askShip = 0, shipAway("Turn Everything Off"), stop("Turn Everything Off"); }
static void KEROSENE_CALL onTick(void*, double) {
    const KeroseneApiV1* k = g_kerosene;
    if (!k) return;
    if (g_rowStale) g_rowStale = false, k->item_set_toggle(k->context, g_row, g_on), k->item_set_toggle(k->context, g_shipRow, g_stage != Stage::None);
    if (g_notice[0]) k->notify(k->context, g_notice), g_notice[0] = 0;
}

KEROSENE_ADDON_MANIFEST(MOD_ID, MOD_NAME, MOD_VERSION, 3);

extern "C" {
KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = 3;
    snprintf(out->id, sizeof out->id, "%s", MOD_ID);
    snprintf(out->name, sizeof out->name, "%s", MOD_NAME);
    snprintf(out->version, sizeof out->version, "%s", MOD_VERSION);
    return KEROSENE_OK;
}

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api) {
    if (api->abi_major != KEROSENE_ADDON_ABI_MAJOR || !KEROSENE_API_HAS(api, add_hotkey_row)) return KEROSENE_UNSUPPORTED_ABI;
    void* c = api->context;
    const KeroMenu page = api->menu_create(c, MOD_NAME);
    g_shipRow = api->add_toggle(c, page, "UFO attack", "A ship comes in from the sea and strikes the beach around you for a minute, then leaves. Off ends everything.",
                                0, onShipRow, nullptr);
    g_row = api->add_toggle(c, page, "Aliens only", "Ten aliens appear ahead of you and chase the people near by. Off removes them all.", 0, onRow, nullptr);
    api->add_toggle(c, page, "They hunt you too", "Off: they leave you alone, so that you can film.", g_hunters, onSwitch, &g_hunters);
    api->add_toggle(c, page, "Crowd panic (untested)", "Everybody around runs away. Only if they don't run by themselves.", g_panic, onSwitch, &g_panic);
    api->add_toggle(c, page, "Aliens land with the ship", "The ten aliens come when the attack starts.", g_withAliens, onSwitch, &g_withAliens);
    api->add_toggle(c, page, "Explosions", "Off: the beams only light up the beach.", g_explosions, onSwitch, &g_explosions);
    api->add_toggle(c, page, "Real lights", "The ship and the beams light the beach. Switch it off if the game gets slow.", g_lights, onSwitch, &g_lights);
    api->add_toggle(c, page, "Film mode", "No messages on the screen from this mod.", g_quiet, onSwitch, &g_quiet);
    api->add_info(c, page, "State", "What is going on.", onState, nullptr);
    KeroHotkeyDescV1 ship = {sizeof ship};
    ship.id = "ship", ship.name = "UFO attack key", ship.description = "Calls the ship, or ends everything.", ship.key = 'P', ship.callback = onShipKey;
    if (const KeroHotkey h = api->register_hotkey(c, &ship)) api->add_hotkey_row(c, page, h);
    KeroHotkeyDescV1 key = {sizeof key};
    key.id = "invasion", key.name = "Aliens key", key.description = "Brings the aliens, or removes them.", key.key = 'O', key.callback = onHotkey;
    if (const KeroHotkey h = api->register_hotkey(c, &key)) api->add_hotkey_row(c, page, h);
    api->subscribe(c, KEROSENE_EVENT_EFFECTS_OFF, onEvent, nullptr);
    api->register_tick(c, onTick, nullptr);
    g_hud = 0;
    if (KEROSENE_API_HAS(api, world_to_screen) && api->hud_create && api->world_to_screen && api->draw_line && api->draw_circle) {
        KeroHudDescV1 d = {sizeof d};
        d.id = "beams", d.name = "Beach Invasion beams", d.description = "The ship's beams.", d.scale = 1;
        d.flags = KEROSENE_HUD_FULLSCREEN, d.draw = drawBeams;
        g_hud = api->hud_create(c, &d);
    }
    if (!g_hud) logf("the beams can't be drawn: no widget");
    g_rowStale = true, g_notice[0] = 0;
    g_kerosene = api;
    logf("page made in the Kerosene menu");
    return KEROSENE_OK;
}

KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown(void) {
    g_kerosene = nullptr;
    g_ask = g_askShip = 0;
    shipAway("Kerosene stopped the mod");
    stop("Kerosene stopped the mod");
}
}

// ---------- Door 2: ViceHook's own page, for when Kerosene isn't there, and for the simulator ----------
static void onViceRow(int, int, int on, void*) { g_ask = on ? 1 : 2; }
static void onViceShip(int, int, int on, void*) { g_askShip = on ? 1 : 2; }
static void onViceSwitch(int, int, int on, void* flag) { *static_cast<int*>(flag) = on != 0; }
static void onKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDown, BOOL isUp) {
    if (g_kerosene || isUp || wasDown) return;
    if (key == 'O') g_ask = 3;
    if (key == 'P') g_askShip = 3;
}
static void onUnload() { shipAway("the plugins are reloading"), stop("the plugins are reloading"); }

static void scriptMain() {
    const int page = menuPageAdd(g_module, MOD_NAME);
    const struct { const char* label; VhMenuCallback fn; void* ctx; } ROWS[] = {
        {"UFO attack", onViceShip, nullptr}, {"Aliens only", onViceRow, nullptr}, {"Explosions", onViceSwitch, &g_explosions},
        {"Real lights", onViceSwitch, &g_lights}, {"Aliens land with the ship", onViceSwitch, &g_withAliens}, {"They hunt you too", onViceSwitch, &g_hunters}, {"Crowd panic (untested)", onViceSwitch, &g_panic}};
    for (const auto& r : ROWS) {
        VhMenuItem row{sizeof(VhMenuItem)};
        row.kind = VH_ITEM_TOGGLE, row.label = r.label, row.callback = r.fn, row.ctx = r.ctx, row.value = r.ctx ? *static_cast<int*>(r.ctx) : 0;
        menuItemAdd(page, &row);
    }
    logf("loaded, version " MOD_VERSION " (test build)");
    for (;;) {
        loopTurn();
        WAIT(0);
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        scriptRegister(module, scriptMain);
        keyboardHandlerRegister(onKey);
        unloadHandlerRegister(module, onUnload);
    } else if (reason == DLL_PROCESS_DETACH) {
        keyboardHandlerUnregister(onKey);
        scriptUnregister(module);
    }
    return TRUE;
}
