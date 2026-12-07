[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$GURomfs,
    [Parameter(Mandatory)][string]$SunbreakRomfs,
    [Parameter(Mandatory)][string]$ToolRoot,
    [string]$Python = "python",
    [string]$ArmCc,
    [string]$Output,
    [switch]$SharedR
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
if (!$Output) {
    $mode = if ($SharedR) { '-Shared-R' } else { '' }
    $Output = Join-Path $source "build/MHGU-Rise-Style-Charge-Blade_v0.13$mode-Recomp.zip"
}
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
    Run-Step "$project/build.py" @('--full')
    $romfs = "$build/romfs"
    $plugins = "$romfs/nativeNX/plugins"
    Run-Step '06_tools/check_relocations.py' @("$plugins/rise_charge_blade.nro")
    $packageArgs = @($romfs, (Join-Path $source '说明.txt'), $Output)
    if ($SharedR) {
        $null = New-Item -ItemType File -Path "$plugins/rise_charge_blade_shared_r.flag"
        $packageArgs += '--shared-r'
    }
    Run-Step 'tools/package_local.py' $packageArgs
} finally {
    Pop-Location
    $env:ARM_CC = $oldArm
    $env:MHGU_WORLD_RUNTIME_ROOT = $oldRoot
}
Write-Host "Local build: $Output"
