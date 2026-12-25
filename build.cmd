@echo off
rem Builds the plugin, tests it without opening the game and checks that Kerosene can see it. Copies nothing to the game.
setlocal
cd /d "%~dp0"
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 || exit /b 1
cmake --build build --config Release || exit /b 1
set "ASI=build\Release\BeachInvasion.asi"
echo.
echo === 1. The whole mod in a pretend game ===
build\Release\game_test.exe build\vhsim\ViceHook.dll %ASI% || exit /b 1
echo.
echo === 2. Simulator (vhsim) ===
set "SIM=build\vhsim\vhsim.exe %ASI% --quiet"
set "OK=--result PLAYER_PED_ID=7 --result DOES_ENTITY_EXIST=1 --result IS_GAMEPLAY_CAM_RENDERING=1 --result IS_SCREEN_FADED_IN=1 --result GET_FRAME_TIME=0.033"
%SIM% %OK% --ticks 60 --expect "log: [BeachInvasion] loaded" --expect-not "spawnPed" --expect-not "TASK_COMBAT_PED" --expect-not "DELETE_ENTITY" || exit /b 1
%SIM% %OK% --select "Beach Invasion/Aliens only" --ticks 60 --expect "called spawnPed" --expect "could not be loaded here" --expect-not "DELETE_ENTITY" || exit /b 1
%SIM% %OK% --key O --ticks 5 --expect "called spawnPed" || exit /b 1
%SIM% --key O --ticks 5 --expect "Wait until you are in control" --expect-not "called spawnPed" || exit /b 1
%SIM% %OK% --key P --ticks 60 --expect "called spawnObject" --expect "The ship could not be made here" --expect-not "ADD_EXPLOSION" || exit /b 1
%SIM% --key P --ticks 5 --expect "Wait until you are in control" --expect-not "called spawnObject" || exit /b 1
echo.
echo === 3. Entry points for the Kerosene menu ===
for %%E in (kerosene_addon_info kerosene_addon_init kerosene_addon_shutdown kerosene_addon_manifest) do (
  findstr /m /c:"%%E" %ASI% >nul || (echo MISSING %%E: Kerosene would not see the mod & exit /b 1)
  echo   %%E: found
)
echo.
echo Done: %ASI%
