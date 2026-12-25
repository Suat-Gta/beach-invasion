// The real .asi in a pretend game with people, ground, water and a spawn that works. It shows what the mod decides IF the
// game behaves like this; it says nothing about the real game. Usage: game_test ViceHook.dll BeachInvasion.asi
#include <windows.h>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>
#include "check.h"
#include "main.h"
#include "kerosene_addon.h"
#include "show.h"

constexpr uint64_t ALIEN = 0x193DE05CAD8D5822ull;
struct Body { float x = 0, y = 0, z = 1; uint64_t model = 100; bool dead = false, mission = false, human = true; uint64_t fights = 0; int orders = 0; bool ghost = false; };
static std::map<uint64_t, Body> g_peds;
static uint64_t g_me, g_nextPed;
static bool g_refuse, g_car, g_panicked, g_cutscene;
static int g_asked, g_rowShown, g_lightsLit, g_sounds, g_loops;
static uint64_t g_refuseObject;
static std::vector<show::V3> g_blasts;
static float g_seaFrom, g_dt;
static HMODULE g_hook, g_mod;
static const char* g_asi;
template <typename F> static F from(HMODULE m, const char* n) { return reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(m, n))); }

static uint64_t g_id, g_ret[16];
static std::vector<uint64_t> g_args;
static std::map<uint64_t, std::function<void()>> g_natives;
static void fakeInit(uint64_t id) { g_id = id, g_args.clear(); }
static void fakePush(uint64_t v) { g_args.push_back(v); }
static uint64_t* fakeCall() {
    memset(g_ret, 0, sizeof g_ret);
    const auto it = g_natives.find(g_id);
    if (it != g_natives.end()) it->second();
    return g_ret;
}
static uint64_t arg(size_t i) { return i < g_args.size() ? g_args[i] : 0; }
static Body* ped() { const auto it = g_peds.find(arg(0)); return it == g_peds.end() ? nullptr : &it->second; }

static void buildNatives() {
    const auto id = from<uint64_t (*)(const char*)>(g_hook, "sim_native_id");
    const auto on = [&](const char* name, std::function<void()> f) {
        const uint64_t n = id(name);
        if (!n) check(false, (std::string("no such native: ") + name).c_str());
        g_natives[n] = f;
    };
    on("PLAYER::PLAYER_PED_ID", [] { g_ret[0] = g_me; });
    on("MISC::GET_FRAME_TIME", [] { memcpy(g_ret, &g_dt, 4); });
    on("CAM::IS_GAMEPLAY_CAM_RENDERING", [] { g_ret[0] = !g_cutscene; });
    on("CAM::IS_SCREEN_FADED_IN", [] { g_ret[0] = 1; });
    on("ENTITY::DOES_ENTITY_EXIST", [] { g_ret[0] = ped() != nullptr; });
    on("ENTITY::GET_ENTITY_MODEL", [] { if (Body* b = ped()) g_ret[0] = b->model; });
    on("ENTITY::IS_ENTITY_VISIBLE", [] { g_ret[0] = ped() != nullptr; });
    on("ENTITY::IS_ENTITY_DEAD", [] { if (Body* b = ped()) g_ret[0] = b->dead; });
    on("ENTITY::IS_ENTITY_A_MISSION_ENTITY", [] { if (Body* b = ped()) g_ret[0] = b->mission; });
    on("PED::IS_PED_HUMAN", [] { if (Body* b = ped()) g_ret[0] = b->human; });
    on("PED::IS_PED_IN_ANY_VEHICLE", [] { g_ret[0] = g_car; });
    on("PED::IS_PED_IN_COMBAT", [] { if (Body* b = ped()) g_ret[0] = b->fights == arg(2); });
    on("ENTITY::GET_ENTITY_COORDS", [] { if (Body* b = ped()) { const float v[4] = {b->x, b->y, b->z, 0}; memcpy(g_ret, v, 16); } });
    on("TASK::TASK_COMBAT_PED", [] { if (Body* b = ped()) b->fights = arg(2), b->orders++; });
    on("TASK::TASK_WANDER_STANDARD", [] { if (Body* b = ped()) b->fights = 0; });
    on("PLAYER::SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME", [] { g_panicked = true; });
    on("ENTITY::SET_ENTITY_COORDS", [] { if (Body* b = ped()) { const uint64_t c[2] = {arg(2), arg(3)}; float v[4]; memcpy(v, c, 16); b->x = v[0], b->y = v[1], b->z = v[2]; } });
    on("ENTITY::SET_ENTITY_VISIBLE", [] { if (Body* b = ped()) b->ghost = arg(2) == 0; });
    on("FIRE::ADD_EXPLOSION", [] { const uint64_t c[2] = {arg(0), arg(1)}; float v[4]; memcpy(v, c, 16); g_blasts.push_back({v[0], v[1], v[2]}); });
    on("GRAPHICS::DRAW_LIGHT_WITH_RANGE", [] { g_lightsLit++; });
    on("ENTITY::DELETE_ENTITY", [] { g_peds.erase(*reinterpret_cast<uint64_t*>(arg(0))); });
    on("MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD", [] { *reinterpret_cast<float*>(arg(2)) = 0, g_ret[0] = 1; });
    on("WATER::GET_WATER_HEIGHT", [] {
        float v[3];
        const uint64_t c[2] = {arg(0), arg(1)};
        memcpy(v, c, 12);
        if (v[0] < g_seaFrom) return;
        *reinterpret_cast<float*>(arg(2)) = 0.5f, g_ret[0] = 1;
    });
}

static BOOL fakeSpawn(uint64_t key, Vector3 at, float, Ped* out) {
    g_asked++;
    from<void (*)(DWORD)>(g_hook, "scriptWait")(0);
    if (g_refuse) return FALSE;
    Body b;
    b.x = at.x, b.y = at.y, b.z = at.z, b.model = key;
    g_peds[g_nextPed] = b;
    out->a = g_nextPed++;
    return TRUE;
}
static BOOL fakeObject(uint64_t key, Vector3 at, Object* out) {
    g_asked++;
    from<void (*)(DWORD)>(g_hook, "scriptWait")(0);
    if (key == g_refuseObject || g_refuse) return FALSE;
    Body b;
    b.x = at.x, b.y = at.y, b.z = at.z, b.model = key, b.human = false;
    g_peds[g_nextPed] = b;
    out->a = g_nextPed++;
    return TRUE;
}
static int fakeSound(const wchar_t* path, Vector3, float, float, BOOL loop) { if (wcsstr(path, L"\\BeachInvasion\\")) g_sounds++, g_loops += loop; return 5; }
static BOOL fakeQuiet(int) { g_loops--; return TRUE; }
static bool isPart(const Body& b) { return b.model == 0x3AB87BC294CBA22Aull || b.model == 0x37016265B01BC1E2ull || b.model == 0x66CE2174D1BA185Cull || b.model == 0x425D7A99AF00D4C2ull; }
static int fakeWorld(int, Entity* out, int cap) { int n = 0; for (const auto& p : g_peds) if (n < cap && !isPart(p.second)) out[n].a = p.first, out[n++].b = 0; return n; }
static std::vector<std::pair<std::string, VhMenuItem>> g_menu;
static int fakePage(HMODULE, const char*) { return 1; }
static int fakeItem(int, const VhMenuItem* m) { g_menu.push_back({m->label, *m}); return static_cast<int>(g_menu.size()); }

static KeroTickFn g_tick;
static KeroToggleFn g_toggle;
static KeroEventFn g_event;
static KeroMenu KEROSENE_CALL kMenu(void*, const char*) { return 1; }
static KeroItem KEROSENE_CALL kToggle(void*, KeroMenu, const char* l, const char*, int32_t, KeroToggleFn f, void*) { const bool it = !strcmp(l, "Aliens only"); if (it) g_toggle = f; return it ? 1 : 2; }
static KeroItem KEROSENE_CALL kInfo(void*, KeroMenu, const char*, const char*, KeroTextFn, void*) { return 1; }
static int32_t KEROSENE_CALL kSet(void*, KeroItem i, int32_t v) { if (i == 1) g_rowShown = v; return 0; }
static void KEROSENE_CALL kNotify(void*, const char*) {}
static int32_t KEROSENE_CALL kSubscribe(void*, uint32_t, KeroEventFn f, void*) { g_event = f; return 1; }
static int32_t KEROSENE_CALL kTick(void*, KeroTickFn f, void*) { g_tick = f; return 0; }
static KeroHotkey KEROSENE_CALL kHotkey(void*, const KeroHotkeyDescV1*) { return 1; }
static KeroItem KEROSENE_CALL kHotkeyRow(void*, KeroMenu, KeroHotkey) { return 1; }

static void redirect(const char* name, void* to) {
    auto* base = reinterpret_cast<uint8_t*>(g_mod);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    auto* d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
    for (; d->Name; ++d) {
        auto* names = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->OriginalFirstThunk);
        auto* slots = reinterpret_cast<IMAGE_THUNK_DATA*>(base + d->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++slots) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            if (strcmp(reinterpret_cast<char*>(reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name), name)) continue;
            DWORD old;
            VirtualProtect(slots, sizeof *slots, PAGE_READWRITE, &old);
            slots->u1.Function = reinterpret_cast<ULONGLONG>(to);
            VirtualProtect(slots, sizeof *slots, old, &old);
        }
    }
}
static void unload() { from<void (*)()>(g_hook, "sim_unload")(), FreeLibrary(g_mod), g_mod = nullptr; }
static void ticks(int n) { while (n--) from<void (*)()>(g_hook, "sim_tick")(); }
static void key() { from<void (*)(int)>(g_hook, "sim_key")('O'); }
static void row(const char* name) {
    for (size_t i = 0; i < g_menu.size(); i++)
        if (g_menu[i].first == name) { VhMenuItem& m = g_menu[i].second; m.value = !m.value; m.callback(1, static_cast<int>(i + 1), m.value, m.ctx); return; }
    check(false, name);
}
static int aliens() { int n = 0; for (const auto& p : g_peds) n += p.second.model == ALIEN; return n; }
static int hunting(uint64_t who) { int n = 0; for (const auto& p : g_peds) n += p.second.model == ALIEN && p.second.fights == who; return n; }

// You at 1, a crowd of six at 10 to 15, a mission character at 20, a dog at 21
static void start() {
    if (g_mod) unload();
    g_peds.clear(), g_menu.clear();
    g_me = 1, g_nextPed = 100, g_refuse = g_car = g_panicked = g_cutscene = false, g_seaFrom = 1e6f, g_dt = 0.05f, g_asked = g_lightsLit = g_sounds = g_loops = 0, g_refuseObject = 0, g_blasts.clear();
    g_peds[1] = Body{};
    for (int i = 0; i < 6; i++) g_peds[10 + static_cast<uint64_t>(i)].x = static_cast<float>(i) * 4 - 10, g_peds[10 + static_cast<uint64_t>(i)].y = 25;
    g_peds[20].y = 18, g_peds[20].mission = true;
    g_peds[21].y = 18, g_peds[21].human = false;
    g_mod = LoadLibraryA(g_asi);
    if (!g_mod) printf("could not load %s\n", g_asi), exit(2);
    redirect("nativeInit", reinterpret_cast<void*>(&fakeInit));
    redirect("nativePush64", reinterpret_cast<void*>(&fakePush));
    redirect("nativeCall", reinterpret_cast<void*>(&fakeCall));
    redirect("spawnPed", reinterpret_cast<void*>(&fakeSpawn));
    redirect("spawnObject", reinterpret_cast<void*>(&fakeObject));
    redirect("audioPlayAt", reinterpret_cast<void*>(&fakeSound));
    redirect("audioStop", reinterpret_cast<void*>(&fakeQuiet));
    redirect("worldGetAll", reinterpret_cast<void*>(&fakeWorld));
    redirect("menuPageAdd", reinterpret_cast<void*>(&fakePage));
    redirect("menuItemAdd", reinterpret_cast<void*>(&fakeItem));
    ticks(3);
}

static int parts() { int n = 0; for (const auto& p : g_peds) n += isPart(p.second); return n; }
static const Body* star() { for (const auto& p : g_peds) if (p.second.model == 0x3AB87BC294CBA22Aull) return &p.second; return nullptr; }
static void ufo() { from<void (*)(int)>(g_hook, "sim_key")('P'); }
static int g_lines;
static float g_top = 1e6f, g_highest, g_lowest;  // nothing above g_top is on the pretend screen
static bool g_odd;
static KeroHudDrawFn g_draw;
static KeroHud KEROSENE_CALL kHud(void*, const KeroHudDescV1* d) { g_draw = d->draw; return 1; }
static void KEROSENE_CALL kLine(void*, float a, float b, float c, float d, float, uint32_t) { g_lines++; g_highest = std::max(b, d), g_lowest = std::min(b, d); if (!std::isfinite(a + b + c + d)) g_odd = true; }
static void KEROSENE_CALL kCircle(void*, float, float, float, float, uint32_t) {}
static int32_t KEROSENE_CALL kWorld(void*, const float w[3], float out[2]) { if (w[2] > g_top) return KEROSENE_ERROR; out[0] = w[0], out[1] = w[2]; return KEROSENE_OK; }

static void maths() {
    using namespace show;
    bool good = true, spin = true;
    for (int i = 0; i < kParts; i++) {
        const Place a = part(i, 0), b = part(i, 100);
        good = good && finite(a.at) && finite(b.at) && length(a.at) < 22 && std::isfinite(b.heading);
        if (i > 1) spin = spin && length(a.at - b.at) > 0.01f;
    }
    check(good && spin, "ship: every part keeps within 22 m of the middle, and the crowns turn");
    check(length(come({300, 0, 0}, {0, 0, 40}, 1) - V3{0, 0, 40}) < 0.01f && length(come({300, 0, 0}, {0, 0, 40}, 0) - V3{300, 0, 0}) < 0.01f, "ship: it comes from far out and stops over the beach");
    float before = 0;
    bool slower = true;
    for (int i = 1; i <= 14; i++) { const float s = length(come({300, 0, 0}, {}, i / 14.f) - come({300, 0, 0}, {}, (i - 1) / 14.f)); slower = slower && (i == 1 || s < before), before = s; }
    check(slower, "ship: it slows down all the way in");
    int none[16] = {}, some[16] = {};
    some[4] = 1, some[9] = some[10] = some[11] = 4;
    int all[16];
    for (int& w : all) w = 4;
    check(seaward(none) == -1 && seaward(all) == -1 && seaward(some) == 10, "sea: the middle of the widest open water; none when every direction says the same");
    Dice d;
    float low = 1, high = 0;
    for (int i = 0; i < 5000; i++) { const float r = d.roll(); low = std::min(low, r), high = std::max(high, r); }
    check(low >= 0 && low < 0.01f && high < 1 && high > 0.99f && pause(0, 0.5f) > pause(60, 0.5f) && pause(500, 0) > 0.2f, "strikes: spread evenly, faster and faster, never without a pause");
}

static void attack() {
    start();
    g_seaFrom = 40;  // the sea is towards +x
    ticks(50);
    check(parts() == 0 && g_blasts.empty(), "ship: nothing until it is called");
    ufo();
    ticks(10);
    bool hidden = true;
    for (const auto& p : g_peds) hidden = hidden && (!isPart(p.second) || p.second.ghost || p.first == g_nextPed - 1);
    check(parts() > 3 && hidden, "ship: its parts are hidden while they are made");
    ticks(60);
    check(parts() == show::kParts && star() && !star()->ghost && star()->x > 150, "ship: whole, visible, and out at sea");
    check(g_blasts.empty() && aliens() == 0, "ship: no strike and no alien while it comes in");
    ticks(290);
    check(star() && std::hypot(star()->x, star()->y) < 50 && star()->z > 35, "ship: hangs over the beach, more than 35 m up");
    ticks(600);
    bool safe = true, near1 = true;
    for (const auto& b : g_blasts) { const float r = std::hypot(b.x, b.y); safe = safe && r >= show::kNearest, near1 = near1 && r <= show::kFurthest + 1; }
    check(g_blasts.size() > 15 && g_blasts.size() < 120 && safe && near1, "attack: many explosions, all 14 to 49 m from you");
    bool kept = true;
    for (const auto& b : g_blasts) kept = kept && std::hypot(b.x - g_peds[20].x, b.y - g_peds[20].y) >= 12;
    check(kept, "attack: none within 12 m of the mission character");
    check(aliens() == 10 && g_lightsLit > 100 && g_sounds > 15 && g_loops == 1, "attack: ten aliens, lights, and one engine sound");
    ticks(1200);
    const size_t had = g_blasts.size();
    check(parts() == 0 && g_loops == 0 && aliens() == 10, "ship: after a minute it leaves; the aliens stay");
    ticks(200);
    check(g_blasts.size() == had, "ship: gone, nothing explodes any more");
    ufo();
    ticks(500);
    check(parts() == show::kParts, "ship: it can be called again");
    ufo();
    ticks(3);
    check(parts() == 0 && aliens() == 0 && g_loops == 0 && g_peds.size() == 9, "P again: ship, aliens and sound are gone, and nobody else");

    start();
    ufo();
    ticks(9);
    ufo();
    ticks(60);
    check(parts() == 0, "called off while its parts are made: none is left");
    start();
    ufo();
    ticks(500);
    unload();
    check(parts() == 0 && aliens() == 0 && g_loops == 0, "a reload in the attack removes everything");

    start();
    g_refuseObject = 0x37016265B01BC1E2ull;
    ufo();
    ticks(120);
    check(parts() == show::kParts - 1, "one kind of part refused: it comes without it");
    start();
    g_refuse = true;
    ufo();
    ticks(200);
    check(parts() == 0 && g_asked == 4, "all refused: asked once for each kind, then given up");

    start();
    row("Explosions");
    ufo();
    ticks(800);
    check(g_blasts.empty() && g_sounds > 5, "explosions off: only light and sound");

    start();
    ufo();
    ticks(700);
    const size_t so = g_blasts.size();
    for (int i = 0; i < 300; i++) { g_peds[1].x += 1.5f; ticks(1); }
    bool clear = true;
    for (size_t i = so; i < g_blasts.size(); i++) clear = clear && g_blasts[i].x > -60;
    check(clear && parts() > 0, "you run: the strikes follow you, the ship stays");
    g_peds[1].x = 5000;
    ticks(5);
    check(parts() == 0, "you are far away: the ship is removed");

    start();
    ufo();
    ticks(500);
    g_peds[1].dead = true;
    ticks(15);
    size_t then = g_blasts.size();
    ticks(200);
    check(g_blasts.size() == then && parts() > 0, "you are dead: the strikes wait");
    g_peds[1].dead = false, g_cutscene = true;
    ticks(200);
    check(g_blasts.size() == then, "a cutscene: they still wait");
    g_cutscene = false;
    ticks(200);
    check(g_blasts.size() > then, "... and go on afterwards");

    start();
    ufo();
    ticks(100);
    g_cutscene = true;
    const auto lines = from<int (*)()>(g_hook, "sim_lines");
    const auto line = from<const char* (*)(int)>(g_hook, "sim_line");
    const int since = lines();
    ticks(400);
    int nagged = 0;
    for (int i = since; i < lines(); i++) nagged += strstr(line(i), "camera is back") != nullptr;
    const int during = aliens();
    g_cutscene = false;
    ticks(120);
    check(nagged == 0 && during == 0 && aliens() == 10, "a cutscene as the attack begins: no message again and again, and the aliens come after it");

    start();
    g_car = true;
    ufo();
    ticks(500);
    const int inCar = aliens();
    g_car = false;
    ticks(120);
    check(inCar == 0 && aliens() == 10, "in a car: the aliens come once you get out");
    key();
    ticks(100);
    check(aliens() == 0 && parts() > 0, "... and stay away when you send them off during the attack");

    start();
    g_dt = 0;
    ufo();
    ticks(50);
    check(parts() == 0 && g_blasts.empty(), "paused: nothing happens");
}

int main(int argc, char** argv) {
    if (argc < 3) return printf("usage: game_test ViceHook.dll BeachInvasion.asi\n"), 2;
    g_hook = LoadLibraryA(argv[1]);
    if (!g_hook) return printf("could not load %s\n", argv[1]), 2;
    g_asi = argv[2];
    setvbuf(stdout, nullptr, _IONBF, 0);
    buildNatives();

    start();
    ticks(100);
    check(aliens() == 0, "nothing happens until it is asked for");
    key();
    ticks(150);
    check(aliens() == 10, "ten aliens, no more");
    int crowd = 0, most = 0;
    for (uint64_t i = 10; i < 16; i++) crowd += hunting(i), most = std::max(most, hunting(i));
    check(crowd == 10 && most <= 3, "every alien hunts somebody in the crowd, spread over them");
    check(!hunting(1) && !hunting(20) && !hunting(21), "not you, not a mission character, not the dog");
    int orders = 0;
    for (const auto& p : g_peds) orders += p.second.orders;
    ticks(200);
    int later = 0;
    for (const auto& p : g_peds) later += p.second.orders;
    check(orders == later, "an alien that is already fighting isn't disturbed");
    g_peds[10].dead = true;
    ticks(200);
    check(hunting(10) == 0, "when somebody is down they look for the next");
    for (uint64_t i = 10; i < 16; i++) g_peds[i].dead = true;
    ticks(200);
    check(!hunting(1) && aliens() == 10, "nobody left: they wander, and still leave you alone");
    row("They hunt you too");
    ticks(200);
    check(hunting(1) > 0, "with the switch on they hunt you");
    row("They hunt you too");
    ticks(100);
    check(hunting(1) == 0, "... and stop when it goes off");
    check(!g_panicked, "the untested panic is never used by itself");
    row("Crowd panic (untested)");
    ticks(2);
    check(g_panicked, "... only with its switch");
    key();
    ticks(3);
    check(aliens() == 0 && g_peds.size() == 9, "off: every alien is removed and nobody else");

    start();
    key();
    ticks(4);
    key();
    ticks(60);
    check(aliens() == 0, "switched off while they arrive: none is left");

    start();
    key();
    ticks(60);
    unload();
    check(aliens() == 0, "a reload removes them");

    start();
    key();
    ticks(7);
    unload();
    check(aliens() == 0, "a reload while one is being made leaves none");

    start();
    g_refuse = true;
    key();
    ticks(200);
    g_refuse = false;
    ticks(200);
    check(aliens() == 0 && g_asked == 3, "the game refuses the alien: it gives up after three and stays off");

    start();
    key();
    ticks(150);
    for (auto& p : g_peds) if (p.second.model == ALIEN) p.second.dead = true;
    ticks(100);
    check(aliens() == 10, "all down: the bodies are still there after 5 s");
    ticks(400);
    check(aliens() == 0, "... and gone after 20 s");

    start();
    key();
    ticks(12);
    g_peds[2] = Body{};
    g_me = 2;
    ticks(150);
    check(aliens() == 10 && !hunting(2), "you change character while they arrive: all stay, and the new one is not hunted");

    start();
    static KeroseneApiV1 api{};
    api.size = sizeof api, api.abi_major = KEROSENE_ADDON_ABI_MAJOR, api.abi_minor = KEROSENE_ADDON_ABI_MINOR;
    api.menu_create = kMenu, api.add_toggle = kToggle, api.add_info = kInfo, api.item_set_toggle = kSet, api.notify = kNotify;
    api.hud_create = kHud, api.draw_line = kLine, api.draw_circle = kCircle, api.world_to_screen = kWorld;
    api.subscribe = kSubscribe, api.register_tick = kTick, api.register_hotkey = kHotkey, api.add_hotkey_row = kHotkeyRow;
    check(from<KeroseneAddonInitFn>(g_mod, "kerosene_addon_init")(&api) == KEROSENE_OK && g_toggle && g_tick && g_event, "Kerosene gets its page");
    g_car = true, g_rowShown = 1;
    g_toggle(nullptr, 1), ticks(2), g_tick(nullptr, 0.05);
    check(aliens() == 0 && g_rowShown == 0, "refused in a vehicle: the row goes back to Off");
    g_car = false;
    g_toggle(nullptr, 1), ticks(150), g_tick(nullptr, 0.05);
    check(aliens() == 10 && g_rowShown == 1, "... and the next press starts it");
    KeroEventV1 e{};
    e.type = KEROSENE_EVENT_EFFECTS_OFF;
    g_event(nullptr, &e), g_tick(nullptr, 0.05);
    check(aliens() == 0 && g_rowShown == 0, "Turn Everything Off removes them at once");
    ufo();
    ticks(3);
    check(parts() == 0, "with Kerosene the plain P key is Kerosene's");
    g_toggle(nullptr, 1), ticks(9);
    from<KeroseneAddonShutdownFn>(g_mod, "kerosene_addon_shutdown")();
    ticks(20);
    check(aliens() == 0, "Kerosene stopping the mod while they arrive leaves none");
    check(from<KeroseneAddonInitFn>(g_mod, "kerosene_addon_init")(&api) == KEROSENE_OK && g_draw, "it starts again, with its drawing");
    KeroHudFrameV1 f{sizeof f};
    g_lines = 0, g_draw(nullptr, &f);
    check(g_lines == 0, "beams: nothing is drawn without a ship");
    static KeroToggleFn shipRow;
    api.add_toggle = [](void*, KeroMenu, const char* l, const char*, int32_t, KeroToggleFn fn, void*) -> KeroItem { if (!strcmp(l, "UFO attack")) shipRow = fn; return 2; };
    from<KeroseneAddonShutdownFn>(g_mod, "kerosene_addon_shutdown")();
    from<KeroseneAddonInitFn>(g_mod, "kerosene_addon_init")(&api);
    shipRow(nullptr, 1);
    const auto beams = [&f] {
        int drawn = 0;
        for (int i = 0; i < 100; i++) { ticks(1); g_lines = 0; g_draw(nullptr, &f); drawn = std::max(drawn, g_lines); if (g_lines) break; }
        return drawn;
    };
    ticks(400);
    check(beams() >= 2 && g_highest > 25 && g_lowest < 2, "beams: drawn from the ship to the ground");
    g_top = 12;
    ticks(20);
    check(beams() >= 2 && g_highest > 11 && g_highest <= 12 && g_lowest < 2, "beams: the ship is above the picture: drawn from its top edge");
    g_top = -100;
    ticks(20);
    check(beams() == 0 && !g_odd, "beams: behind you nothing is drawn, and every number was a number");
    g_top = 1e6f;
    g_event(nullptr, &e);
    check(parts() == 0 && g_loops == 0, "Turn Everything Off removes the ship and its sound at once");
    shipRow(nullptr, 1), ticks(12);
    from<KeroseneAddonShutdownFn>(g_mod, "kerosene_addon_shutdown")();
    ticks(30);
    check(parts() == 0 && g_loops == 0, "Kerosene stopping the mod while the ship is made leaves nothing");
    from<KeroseneAddonInitFn>(g_mod, "kerosene_addon_init")(&api);

    start();
    g_seaFrom = 0;
    key();
    ticks(200);
    bool dry = true;
    for (const auto& p : g_peds) dry = dry && (p.second.model != ALIEN || p.second.x < 0);
    check(aliens() == 10 && dry, "beside the sea: all ten, none in the water");

    start();
    g_car = true;
    key();
    ticks(60);
    check(aliens() == 0, "not from inside a vehicle");

    start();
    key();
    ticks(150);
    g_peds[1].x = 5000;
    ticks(200);
    check(aliens() == 0, "you leave: the aliens far behind are removed");

    start();
    key();
    ticks(150);
    uint64_t reused = 0;
    for (auto& p : g_peds) if (p.second.model == ALIEN) { reused = p.first; break; }
    g_peds[reused].model = 100;
    key();
    ticks(5);
    check(g_peds.count(reused) == 1 && aliens() == 0, "a handle that is somebody else by now is not deleted");
    maths();
    attack();
    unload();
    return verdict();
}
