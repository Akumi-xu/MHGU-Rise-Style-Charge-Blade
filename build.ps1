[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$GURomfs,
    [Parameter(Mandatory)][string]$SunbreakRomfs,
    [Parameter(Mandatory)][string]$ToolRoot,
    [string]$Python = "python",
    [string]$ArmCc,
    [string]$Output
)

$ErrorActionPreference = 'Stop'
$source = $PSScriptRoot
$gu = (Resolve-Path -LiteralPath $GURomfs).ProviderPath
$rise = (Resolve-Path -LiteralPath $SunbreakRomfs).ProviderPath
$tools = (Resolve-Path -LiteralPath $ToolRoot).ProviderPath
if (!(Test-Path -LiteralPath (Join-Path $gu 'nativeNX/arc/player/quest/w14.arc') -PathType Leaf)) {
    throw 'GURomfs must contain nativeNX/arc/player/quest/w14.arc'
}
if (!(Test-Path -LiteralPath (Join-Path $rise 're_chunk_000.pak.patch_001.pak') -PathType Leaf)) {
    throw 'SunbreakRomfs must contain the Nintendo Switch base game and title updates'
}
$Python = (Get-Command $Python -ErrorAction Stop).Source
if (!$Output) { $Output = Join-Path $source 'build/MHGU-Rise-Style-Charge-Blade_v0.9-Recomp.zip' }
$Output = [IO.Path]::GetFullPath($Output)
if (Test-Path -LiteralPath $Output) { throw "Output already exists: $Output" }

function Add-LocalJunction([string]$Path, [string]$Target) {
    $dest = (Resolve-Path -LiteralPath $Target).ProviderPath
    if (!(Test-Path -LiteralPath $dest -PathType Container)) { throw "Expected a directory: $dest" }
    $null = New-Item -ItemType Directory -Path (Split-Path -Parent $Path) -Force
    $null = New-Item -ItemType Junction -Path $Path -Target $dest
}

function Run-Step([string]$Script, [string[]]$Arguments = @()) {
    & $Python -B $Script @Arguments
    if ($LASTEXITCODE -ne 0) { throw "Build failed in $Script (exit $LASTEXITCODE)" }
}

$cache = Join-Path $source 'build'
$null = New-Item -ItemType Directory -Path $cache -Force
$work = Join-Path $cache ('work-' + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Path $work
foreach ($directory in '01_plugins', '05_reference', '06_tools', 'tools') {
    Copy-Item -LiteralPath (Join-Path $source $directory) -Destination (Join-Path $work $directory) -Recurse
}
Add-LocalJunction (Join-Path $work '04_assets/MHGU_romfs/romfs') $gu
Add-LocalJunction (Join-Path $work 'Windows-MHGURecomp/data/romfs') $gu
Add-LocalJunction (Join-Path $work '04_assets/MHRS_dump/0100559011740000/romfs') $rise
Add-LocalJunction (Join-Path $work '.tools') (Join-Path $tools '.tools')
foreach ($part in 'gu-native', 'mhw_anim_tools_core', 'mhw_audio_tools') {
    Add-LocalJunction (Join-Path $work ".cache/$part") (Join-Path $tools ".cache/$part")
}

$oldArm = $env:ARM_CC
$oldRoot = $env:MHGU_WORLD_RUNTIME_ROOT
if ($ArmCc) { $env:ARM_CC = (Get-Command $ArmCc -ErrorAction Stop).Source }
$env:MHGU_WORLD_RUNTIME_ROOT = $work
Push-Location -LiteralPath $work
try {
    $project = '01_plugins/rise_charge_blade'
    $build = '02_build/latest/rise_charge_blade'
    Run-Step "$project/build_motions.py"
    Run-Step "$project/build_phials.py"
    Run-Step "$project/build.py"
    $romfs = "$build/romfs"
    $plugins = "$romfs/nativeNX/plugins"
    $null = New-Item -ItemType Directory -Path $plugins
    Copy-Item -LiteralPath "$build/rise_charge_blade.nro" -Destination $plugins
    Run-Step '06_tools/check_relocations.py' @("$plugins/rise_charge_blade.nro")
    $audio = "$romfs/nativeNX/arc/forge/rise_cb_audio.arc"
    Run-Step "$project/stage_cb_source_audio.py" @($audio, '--report', "$build/source-mix.tsv")
    Run-Step "$project/calibrate_gu_sound.py" @($audio, $audio, '--report', "$build/gu-mix.tsv")
    Run-Step "$project/stage_cb_steam_b.py" @($audio, $audio)
    Run-Step "$project/stage_cb_pressure_levels.py" @($audio, $audio)
    Run-Step "$project/stage_cb_kamura_swings.py" @($audio, $audio)
    Run-Step 'tools/package_local.py' @($romfs, (Join-Path $source '说明.txt'), $Output)
} finally {
    Pop-Location
    $env:ARM_CC = $oldArm
    $env:MHGU_WORLD_RUNTIME_ROOT = $oldRoot
}
Write-Host "Local build: $Output"
