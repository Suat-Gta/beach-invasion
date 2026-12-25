# Copies the built .asi to the game's mods folder. 
# If there is already an .asi with that name, it keeps a dated copy first.
# With the game open: press Insert in the game afterwards to reload the plugins.
param(
    [string]$Asi = (Join-Path $PSScriptRoot 'build\Release\BeachInvasion.asi'),
    [string]$Mods = $env:GTA6_MODS_DIR
)
$ErrorActionPreference = 'Stop'
if (-not $Mods) {
    $noted = Join-Path $PSScriptRoot '..\mods-folder.txt'
    if (Test-Path $noted) { $Mods = "$(Get-Content $noted -Raw -Encoding UTF8)".Trim().Trim('"') }
}
if (-not $Mods) {
    $found = @('VODKA', 'victory', 'darner', 'larp' | ForEach-Object { Join-Path $env:LOCALAPPDATA "$_\mods" } |
        Where-Object { Test-Path (Join-Path $_ 'ViceHook.dll') })
    if ($found.Count -ne 1) { throw "Write your mods folder (the one with ViceHook.dll) in mods-folder.txt, in the folder above this one. Found: $($found -join ', ')" }
    $Mods = $found[0]
}
if (-not (Test-Path $Asi)) { throw "$Asi does not exist. Build it first with build.cmd." }
if (-not (Test-Path (Join-Path $Mods 'ViceHook.dll'))) { throw "There is no ViceHook.dll in $Mods." }
$target = Join-Path $Mods (Split-Path $Asi -Leaf)
if (Test-Path $target) {
    $backup = "$target.before-$(Get-Date -Format 'yyyyMMdd-HHmmss')"
    Copy-Item $target $backup
    Write-Host "Backup: $backup"
}
Copy-Item $Asi $target -Force
$sounds = Join-Path $Mods 'BeachInvasion'
New-Item -ItemType Directory -Force $sounds | Out-Null
Copy-Item (Join-Path $PSScriptRoot 'sound\*.wav') $sounds -Force
Write-Host "Installed: $target"
Write-Host "To remove it, delete that file and the BeachInvasion folder beside it."
