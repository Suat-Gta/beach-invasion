# Beach Invasion

A mod for GTA VI story mode. A giant ship glides in from the sea, hangs over the beach and rains beams and explosions around
you, while ten aliens chase the crowd. After a minute it flies off again.

The ship is an original design: a burning star inside two crowns of dishes that turn against each other. It is put together, while
you play, from objects that are already in the game, and the aliens are the game's own characters. **This repository contains no game
files**, and the mod changes none.

**This is a test build (0.2).** It was made with an AI assistant (Claude). It has had one short play test, on one PC.

## What you need

- GTA VI, Xbox Series build 1.0.2.1, story mode, offline
- [ViceHook](https://github.com/0x000NULL/vicehook) (made for 0.27.0 or newer, tried with 0.33.2)
- [Kerosene](https://github.com/ACDevkit/Kerosene) 0.13.5 or newer (tried with 0.15.0)

## Install

1. Copy your save first.
2. With the game closed, put `BeachInvasion.asi` and the `BeachInvasion` folder in the mods folder, the one with `ViceHook.dll`.

To remove it, delete that file and that folder.

## Use

| Key | What it does |
|---|---|
| **P** | Calls the ship, or ends everything |
| **O** | Brings or removes only the aliens |

Both can be changed in **F4 > Addons > Beach Invasion**, where the switches are too: explosions, lights, aliens with the ship, whether
they hunt you as well, and a film mode without messages.

## Good to know

- Stand on an open beach, on foot, away from cars, gas stations and missions.
- Explosions are aimed at least 16 m from you, but a car next to you can still blow up.
- The beams are drawn over the game. Record a short clip first and check that they are in it.
- Strikes wait during cutscenes. They may also stop while you use a free camera.
- Don't press Insert (reload) while the ship is being made.
- The ship has no collision: it passes through buildings and can't be shot down.
- If the game closes, `ViceHook.log` says which part was used last.

## Build it yourself

Needs Windows, Visual Studio 2022 with C++, CMake 3.21 or newer, the ViceHook 0.27.0 SDK (`inc`, `lib` and `sim`) and Kerosene's
`kerosene_addon.h`. They are not included here. `CMakeLists.txt` looks for them in `..\sdk\vicehook-0.27.0` and
`..\sdk\kerosene-addon-1.3`; change `VICEHOOK_SDK` and `KEROSENE_ADDON` there if yours are elsewhere. Then run `build.cmd`: it builds
the mod and runs its 82 checks without opening the game.

| File | What is in it |
|---|---|
| `src/show.h` | The ship's shape and path, and the timing of the strikes |
| `src/plugin.cpp` | The mod |
| `tests/game_test.cpp` | The whole mod in a pretend game |
| `sound/make_sounds.py` | Makes the three sounds from numbers: no recordings |

## Credits

Works through ViceHook, and through Kerosene's addon interface: see [THIRD-PARTY.md](THIRD-PARTY.md). Not affiliated with or endorsed by Rockstar Games or Take-Two
Interactive.
