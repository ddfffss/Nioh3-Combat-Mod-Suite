#requires -Version 5.1
<#
.SYNOPSIS
    Builds and self-verifies the Nioh 3 v3.0.1.0 (DLC2) Mod Suite v2.0.0-beta1 release package.
.DESCRIPTION
    Strictly Windows PowerShell 5.1 compatible packager for public shareable edition
    (dist/Nioh3_ModSuite_v2.0.0-beta1.zip) and optional private offline edition (-LocalOnly,
    dist/Nioh3_ModSuite_v2.0.0-beta1-LocalOnly.zip).

    NEVER writes to live game directory, dist/Nioh3_ModSuite_v1.0.0-rc2*, or Wave11_next/.
#>
[CmdletBinding()]
param(
    [string]$Version = 'v2.1.0',
    [string]$OutputRoot = '',
    [string]$RuntimeRoot = '<MODDING_TOOLS_DIR>',
    [switch]$LocalOnly,
    [switch]$SkipZip
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$Dlc2Root  = Split-Path -Parent (Split-Path -Parent $ScriptDir)
$RepoRoot  = Split-Path -Parent $Dlc2Root
if ([string]::IsNullOrWhiteSpace($OutputRoot)) {
    $OutputRoot = Join-Path $RepoRoot 'dist'
}

$BuildDate = (Get-Date).ToString('yyyy-MM-dd')
$StageName = if ($LocalOnly) { "Nioh3_ModSuite_${Version}-LocalOnly" } else { "Nioh3_ModSuite_${Version}" }
$StageDir  = Join-Path $OutputRoot $StageName

# Expected verified pins
$ExpectedV301ExeSha256   = '1756A19A31BAD186C96E5E2FBEFD4513AEAAA83A428CCA127B1E742ADA4C19F2'
$ExpectedDinput8Sha256   = '028FD4DF618B4B62D7763E807F8254FA44C70319BC46912E724C55C60F70303A'
$ExpectedLooseSha256     = 'D161D6FEE919423AC7074002C7F245CA3C75EE95E27A98C2C11925192B6BBEB4'
$ExpectedComposerSha256  = '53D78A6EA013D39AD00B946999DCA111341510DBACDFE1D51883DB13BAAAC5D5'
$ExpectedYmrSha256       = '59E2DF99B3C720BB6A46F28E561E904DBD663934B8C93C5805E71255A1B0AEAD'
$ExpectedUssSha256       = '4ED4987AFE3B43E7E05F03EE7EE3424E9544DF9446A421C25A7BC4C7E826A0B8'
$ExpectedSenshinSha256   = '874D33B418A34BD2766E4148349349E2D359E12F5CE8C215020E93949FB2646E'
$ExpectedPerfOptSha256   = '40D5FB3DEEEF5A16291316391B629B93C25A4E6760AC95500840CE926509CF75'

function Ensure-Directory {
    param([Parameter(Mandatory)][string]$Path)
    if (-not [System.IO.Directory]::Exists($Path)) {
        [System.IO.Directory]::CreateDirectory($Path) | Out-Null
    }
}

function Remove-DirectoryForce {
    param([Parameter(Mandatory)][string]$Path)
    if (-not [System.IO.Directory]::Exists($Path)) { return }
    foreach ($item in @(Get-ChildItem -LiteralPath $Path -Recurse -Force -ErrorAction SilentlyContinue)) {
        if (($item.Attributes -band [System.IO.FileAttributes]::ReadOnly) -ne 0) {
            $item.Attributes = $item.Attributes -band (-bnot [System.IO.FileAttributes]::ReadOnly)
        }
    }
    Remove-Item -LiteralPath $Path -Recurse -Force
}

function Get-FileSha256Upper {
    param([Parameter(Mandatory)][string]$Path)
    if (-not [System.IO.File]::Exists($Path)) { throw "Missing file for SHA-256: $Path" }
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToUpperInvariant()
}

function Write-Utf8File {
    param(
        [Parameter(Mandatory)][string]$Path,
        [Parameter(Mandatory)][string]$Content,
        [Parameter(Mandatory)][bool]$WithBom,
        [Parameter(Mandatory)][bool]$ForceCrlf
    )
    $parent = Split-Path -Path $Path -Parent
    if (-not [string]::IsNullOrWhiteSpace($parent)) { Ensure-Directory -Path $parent }
    $norm = $Content -replace "`r`n", "`n" -replace "`r", "`n"
    if ($ForceCrlf) { $norm = $norm -replace "`n", "`r`n" }
    $enc = New-Object System.Text.UTF8Encoding($WithBom)
    [System.IO.File]::WriteAllText($Path, $norm, $enc)
}

function Test-X64PeBinary {
    param([Parameter(Mandatory)][string]$Path)
    if (-not [System.IO.File]::Exists($Path)) { throw "Missing PE binary: $Path" }
    $fs = [System.IO.File]::OpenRead($Path)
    try {
        $br = New-Object System.IO.BinaryReader($fs)
        if ($fs.Length -lt 0x40) { throw "PE too small: $Path" }
        $mz = $br.ReadUInt16()
        if ($mz -ne 0x5A4D) { throw "Invalid MZ header: $Path" }
        $fs.Position = 0x3C
        $peOff = $br.ReadUInt32()
        if ($peOff + 6 -gt $fs.Length) { throw "Invalid PE offset: $Path" }
        $fs.Position = $peOff
        $sig = $br.ReadUInt32()
        $machine = $br.ReadUInt16()
        if ($sig -ne 0x00004550 -or $machine -ne 0x8664) {
            throw ("Not a valid x64 PE binary (sig=0x{0:X8}, machine=0x{1:X4}): {2}" -f $sig, $machine, $Path)
        }
    }
    finally { $fs.Dispose() }
}

function Find-FirstExistingFile {
    param([Parameter(Mandatory)][string[]]$Candidates, [Parameter(Mandatory)][string]$Label)
    foreach ($c in $Candidates) {
        if ([System.IO.File]::Exists($c)) { return $c }
    }
    throw "Required input '$Label' not found. Checked:`n  - $($Candidates -join "`n  - ")"
}

function Get-RelativeForwardPath {
    param([Parameter(Mandatory)][string]$BaseDir, [Parameter(Mandatory)][string]$FullPath)
    $base = [System.IO.Path]::GetFullPath($BaseDir).TrimEnd('\', '/')
    $full = [System.IO.Path]::GetFullPath($FullPath)
    if (-not $full.StartsWith($base + '\', [System.StringComparison]::OrdinalIgnoreCase)) {
        throw "Path '$full' is not under '$base'"
    }
    return ($full.Substring($base.Length + 1) -replace '\\', '/')
}

function Copy-TreeClean {
    param([Parameter(Mandatory)][string]$SrcDir, [Parameter(Mandatory)][string]$DstDir)
    if (-not [System.IO.Directory]::Exists($SrcDir)) {
        throw "Source directory missing: $SrcDir"
    }
    Ensure-Directory -Path $DstDir
    foreach ($f in @(Get-ChildItem -LiteralPath $SrcDir -File -Recurse)) {
        $rel = Get-RelativeForwardPath -BaseDir $SrcDir -FullPath $f.FullName
        $dst = Join-Path $DstDir ($rel -replace '/', '\')
        Ensure-Directory -Path (Split-Path -Path $dst -Parent)
        Copy-Item -LiteralPath $f.FullName -Destination $dst -Force
    }
}

Write-Host "========================================================================" -ForegroundColor Cyan
Write-Host "  Building $StageName (Steam Nioh 3 v3.0.2.0 DLC2)" -ForegroundColor Cyan
Write-Host "========================================================================" -ForegroundColor Cyan

# Safety guard: refuse to ever touch RC2 directories
if ($StageName -like '*rc2*' -or $StageDir -like '*v1.0.0-rc2*') {
    throw "Refusing to write to RC2 output path: $StageDir"
}

# ============================================================================
# Stage 1: Locate & Validate All Verified v2.0.0-beta1 Producer Inputs
# ============================================================================
Write-Host "[Stage 1/5] Locating and validating verified producer inputs..." -ForegroundColor Yellow

$baselineManifestPath = Join-Path $Dlc2Root 'baseline\v302_manifest.json'
if (-not [System.IO.File]::Exists($baselineManifestPath)) {
    throw "Missing baseline manifest: $baselineManifestPath"
}
$baselineDoc = ([System.IO.File]::ReadAllText($baselineManifestPath, [System.Text.Encoding]::UTF8)) | ConvertFrom-Json
if ($baselineDoc.nioh3_exe.sha256.ToUpperInvariant() -ne $ExpectedV301ExeSha256) {
    throw "Baseline Nioh3.exe SHA-256 mismatch!"
}
if (@($baselineDoc.files).Count -ne 20) {
    throw "Expected 20 vanilla baseline files in v301_manifest.json, got $(@($baselineDoc.files).Count)"
}

$composerDir = Join-Path $Dlc2Root 'manager_v2\composer'
$composerExeSrc = Find-FirstExistingFile -Label 'Nioh3ModComposer.exe' -Candidates @(
    (Join-Path $composerDir 'Nioh3ModComposer.exe'),
    (Join-Path $composerDir 'payload\bin\Nioh3ModComposer.exe'),
    (Join-Path $composerDir 'payload\Nioh3ModComposer.exe'),
    (Join-Path $composerDir 'out\Nioh3ModComposer.exe'),
    (Join-Path $composerDir 'build\Nioh3ModComposer.exe'),
    (Join-Path $composerDir 'buildA\Nioh3ModComposer.exe')
)
Test-X64PeBinary -Path $composerExeSrc
if ((Get-FileSha256Upper -Path $composerExeSrc) -ne $ExpectedComposerSha256) {
    throw "Nioh3ModComposer.exe SHA-256 mismatch (expected verified #102 $ExpectedComposerSha256)!"
}
Write-Host "  - [OK] Composer EXE: $composerExeSrc ($ExpectedComposerSha256)"

$arch01Bank = Join-Path $Dlc2Root 'build\arch_01_02_06_v2\patch_bank'
$arch03Bank = Join-Path $Dlc2Root 'build\arch_03_08_17_v2\patch_bank'
$pkgModsBank = Join-Path $Dlc2Root 'build\pkg_mods_v2\patch_bank'
foreach ($d in @($arch01Bank, $arch03Bank, $pkgModsBank)) {
    if (-not [System.IO.Directory]::Exists($d)) {
        throw "Required modular patch bank directory missing: $d"
    }
}
Write-Host "  - [OK] Patch banks located (arch_01_02_06_v2, arch_03_08_17_v2, pkg_mods_v2)"

# Verified v2 plugins
$ussDllSrc = Find-FirstExistingFile -Label 'UnrestrictedSkillSlots.dll (v2)' -Candidates @(
    (Join-Path $Dlc2Root 'build\uss_v2\payload\plugins\UnrestrictedSkillSlots.dll'),
    (Join-Path $Dlc2Root 'build\uss_v2\out_A\UnrestrictedSkillSlots.dll')
)
$ussIniSrc = Find-FirstExistingFile -Label 'UnrestrictedSkillSlots.default.ini' -Candidates @(
    (Join-Path $Dlc2Root 'build\uss_v2\payload\plugins\UnrestrictedSkillSlots.default.ini'),
    (Join-Path $Dlc2Root 'build\uss_v2\payload\plugins\UnrestrictedSkillSlots.ini'),
    (Join-Path $RepoRoot ((-join [char[]]@(0x4EC1,0x738B)) + '3' + (-join [char[]]@(0x6B66,0x6280,0x69FD,0x4F4D,0x9B54,0x6539)) + '\releases\plugin\UnrestrictedSkillSlots.ini'))
)
$ymrDllSrc = Find-FirstExistingFile -Label 'YokaiMorphRevival.dll (v2)' -Candidates @(
    (Join-Path $Dlc2Root 'build\ymr_v2\payload\plugins\YokaiMorphRevival.dll'),
    (Join-Path $Dlc2Root 'build\ymr_v2\build\out\YokaiMorphRevival.dll')
)
$ymrCatSrc = Find-FirstExistingFile -Label 'YokaiMorphRevival_soul_cores_84.json' -Candidates @(
    (Join-Path $Dlc2Root 'build\ymr_v2\payload\plugins\YokaiMorphRevival_soul_cores_84.json'),
    (Join-Path $Dlc2Root 'build\ymr\payload\plugins\YokaiMorphRevival_soul_cores_84.json')
)
$ymrIniSrc = Find-FirstExistingFile -Label 'YokaiMorphRevival.default.ini (v2)' -Candidates @(
    (Join-Path $Dlc2Root 'build\ymr_v2\payload\plugins\YokaiMorphRevival.default.ini'),
    (Join-Path $Dlc2Root 'build\ymr_v2\payload\plugins\YokaiMorphRevival.ini')
)
$senshinDllSrc = Join-Path $Dlc2Root 'build\senshin\payload\plugins\SenshinGP.dll'
$perfOptDllSrc = Join-Path $Dlc2Root 'build\perf_opt\payload\plugins\Nioh3PerfOpt.dll'
$perfOptIniSrc = Join-Path $Dlc2Root 'build\perf_opt\payload\plugins\Nioh3PerfOpt.ini'
if ((Get-FileSha256Upper -Path $ussDllSrc) -ne $ExpectedUssSha256) {
    throw "UnrestrictedSkillSlots.dll SHA-256 mismatch (expected verified #87 $ExpectedUssSha256)!"
}
if ((Get-FileSha256Upper -Path $ymrDllSrc) -ne $ExpectedYmrSha256) {
    throw "YokaiMorphRevival.dll SHA-256 mismatch (expected verified v2.1.0 $ExpectedYmrSha256)!"
}
if ((Get-FileSha256Upper -Path $senshinDllSrc) -ne $ExpectedSenshinSha256) {
    throw "SenshinGP.dll SHA-256 mismatch (expected post-#42 +0xEAE fix $ExpectedSenshinSha256)!"
}
if ((Get-FileSha256Upper -Path $perfOptDllSrc) -ne $ExpectedPerfOptSha256) {
    throw "Nioh3PerfOpt.dll SHA-256 mismatch (expected verified v1.5 $ExpectedPerfOptSha256)!"
}
foreach ($dll in @($ussDllSrc, $ymrDllSrc, $senshinDllSrc, $perfOptDllSrc)) { Test-X64PeBinary -Path $dll }
$perfOptIniText = [System.IO.File]::ReadAllText($perfOptIniSrc, [System.Text.Encoding]::UTF8)
if ($perfOptIniText -notmatch '(?m)^\s*Preset\s*=\s*ExtremeHQ\b') {
    throw "Nioh3PerfOpt.ini MUST set Preset=ExtremeHQ: $perfOptIniSrc"
}
if ($perfOptIniText -match '(?m)^\s*GiGatherScale\s*=') {
    throw "Nioh3PerfOpt.ini MUST keep [Fixes]/[GpuFixes] overrides commented out so 1-line Preset= switching works cleanly: $perfOptIniSrc"
}

# Verify YMR default INI enforces user-approved defaults (EnableStyleMeter=1, EnableLiving99Observe=0, Language=auto)
$ymrIniText = [System.IO.File]::ReadAllText($ymrIniSrc, [System.Text.Encoding]::UTF8)
if ($ymrIniText -notmatch '(?m)^\s*EnableStyleMeter\s*=\s*1\b') {
    throw "YokaiMorphRevival.default.ini MUST set EnableStyleMeter=1 (user default ON): $ymrIniSrc"
}
if ($ymrIniText -notmatch '(?m)^\s*EnableLiving99Observe\s*=\s*0\b') {
    throw "YokaiMorphRevival.default.ini MUST set EnableLiving99Observe=0 (default OFF): $ymrIniSrc"
}
if ($ymrIniText -notmatch '(?m)^\s*Language\s*=\s*auto\b') {
    throw "YokaiMorphRevival.default.ini MUST set Language=auto: $ymrIniSrc"
}
Write-Host "  - [OK] All 4 v2.1 x64 plugins + default INIs + soul core catalog verified."

# Verified YokaiMorphRevival_assets (352 PNGs + manifest.json)
$uiAssetsSrc = Join-Path $RepoRoot ((-join [char[]]@(0x4EC1,0x738B)) + '3' + (-join [char[]]@(0x5996,0x602A,0x6280,0x53D8,0x8EAB,0x590D,0x6D3B)) + '\releases\plugin\YokaiMorphRevival_assets')
$uiManifestSrc = Join-Path $uiAssetsSrc 'manifest.json'
if (-not [System.IO.File]::Exists($uiManifestSrc)) {
    throw "Missing YokaiMorphRevival_assets manifest.json: $uiManifestSrc"
}
$uiPngs = @(Get-ChildItem -LiteralPath $uiAssetsSrc -Filter '*.png' -File -Recurse)
if ($uiPngs.Count -ne 352) {
    throw "Expected 352 PNGs in YokaiMorphRevival_assets, got $($uiPngs.Count)"
}
Write-Host "  - [OK] YokaiMorphRevival_assets verified (352 PNGs + manifest.json)."

# Verified GUI & Bilingual docs
$guiDir = Join-Path $Dlc2Root 'manager_v2\gui'
$guiRequired = @(
    'scripts\MainWindow.xaml',
    'scripts\Nioh3ModManager.ps1',
    'scripts\Nioh3ModManagerCore.psm1',
    'i18n\zh-CN.json',
    'i18n\en-US.json',
    'docs\README_ZH.md',
    'docs\README_EN.md',
    'Nioh3ModManager.bat'
)
foreach ($gr in $guiRequired) {
    $fp = Join-Path $guiDir $gr
    if (-not [System.IO.File]::Exists($fp)) {
        throw "Required GUI file missing: $fp"
    }
}
$zhBatName = (-join [char[]]@(0x4E00,0x952E,0x542F,0x52A8)) + 'Mod' + (-join [char[]]@(0x7BA1,0x7406,0x5668)) + '.bat'
$zhBatSrc = Join-Path $guiDir $zhBatName
if (-not [System.IO.File]::Exists($zhBatSrc)) {
    throw "Missing ZH batch launcher: $zhBatSrc"
}
Write-Host "  - [OK] Bilingual WPF GUI + docs + launchers verified."

# Verified MIT dinput8.dll (and optional -LocalOnly LooseFileLoader.dll)
$prereqBinDir = Join-Path $RuntimeRoot 'build-native-vs2026\bin\Release'
$dinput8Src = Join-Path $prereqBinDir 'dinput8.dll'
if ((Get-FileSha256Upper -Path $dinput8Src) -ne $ExpectedDinput8Sha256) {
    throw "Unexpected dinput8.dll SHA-256: $dinput8Src"
}
Test-X64PeBinary -Path $dinput8Src
$looseSrc = ''
if ($LocalOnly) {
    $looseSrc = Join-Path $prereqBinDir 'LooseFileLoader.dll'
    if ((Get-FileSha256Upper -Path $looseSrc) -ne $ExpectedLooseSha256) {
        throw "Unexpected LooseFileLoader.dll SHA-256: $looseSrc"
    }
    Test-X64PeBinary -Path $looseSrc
}

# ============================================================================
# Stage 2: Assemble Clean Stage Directory
# ============================================================================
Write-Host "[Stage 2/5] Assembling stage directory: $StageDir ..." -ForegroundColor Yellow

Ensure-Directory -Path $OutputRoot
Remove-DirectoryForce -Path $StageDir
Ensure-Directory -Path $StageDir

# 2.1 Composer binary
$dstBin = Join-Path $StageDir 'bin'
Ensure-Directory -Path $dstBin
Copy-Item -LiteralPath $composerExeSrc -Destination (Join-Path $dstBin 'Nioh3ModComposer.exe') -Force

# 2.2 Modular patch bank (PATCH_FORMAT.md Section 2)
$dstBank = Join-Path $StageDir 'bank'
Ensure-Directory -Path $dstBank
foreach ($sub in @('a01', 'a02', 'a06')) {
    Copy-TreeClean -SrcDir (Join-Path $arch01Bank $sub) -DstDir (Join-Path $dstBank $sub)
}
foreach ($sub in @('a03', 'a08', 'a17')) {
    Copy-TreeClean -SrcDir (Join-Path $arch03Bank $sub) -DstDir (Join-Path $dstBank $sub)
}
foreach ($sub in @('pkg', 'mods')) {
    Copy-TreeClean -SrcDir (Join-Path $pkgModsBank $sub) -DstDir (Join-Path $dstBank $sub)
}

# 2.3 Plugins + YokaiMorphRevival_assets (sanitized manifest.json)
$dstBankPlugins = Join-Path $dstBank 'plugins'
Ensure-Directory -Path $dstBankPlugins
Copy-Item -LiteralPath $ussDllSrc     -Destination (Join-Path $dstBankPlugins 'UnrestrictedSkillSlots.dll') -Force
Copy-Item -LiteralPath $ussIniSrc     -Destination (Join-Path $dstBankPlugins 'UnrestrictedSkillSlots.default.ini') -Force
Copy-Item -LiteralPath $ymrDllSrc     -Destination (Join-Path $dstBankPlugins 'YokaiMorphRevival.dll') -Force
Copy-Item -LiteralPath $ymrCatSrc     -Destination (Join-Path $dstBankPlugins 'YokaiMorphRevival_soul_cores_84.json') -Force
Copy-Item -LiteralPath $ymrIniSrc     -Destination (Join-Path $dstBankPlugins 'YokaiMorphRevival.default.ini') -Force
Copy-Item -LiteralPath $senshinDllSrc -Destination (Join-Path $dstBankPlugins 'SenshinGP.dll') -Force
Copy-Item -LiteralPath $perfOptDllSrc -Destination (Join-Path $dstBankPlugins 'Nioh3PerfOpt.dll') -Force
Copy-Item -LiteralPath $perfOptIniSrc -Destination (Join-Path $dstBankPlugins 'Nioh3PerfOpt.default.ini') -Force

$dstUiAssets = Join-Path $dstBankPlugins 'YokaiMorphRevival_assets'
Copy-TreeClean -SrcDir $uiAssetsSrc -DstDir $dstUiAssets
$uiMfRaw = [System.IO.File]::ReadAllText($uiManifestSrc, [System.Text.Encoding]::UTF8)
$uiMfSanitized = [System.Text.RegularExpressions.Regex]::Replace(
    $uiMfRaw,
    '("asset_root"\s*:\s*)"[^"]*"',
    '$1"YokaiMorphRevival_assets"'
)
Write-Utf8File -Path (Join-Path $dstUiAssets 'manifest.json') -Content $uiMfSanitized -WithBom $false -ForceCrlf $true

# 2.4 Generate bank/bank_manifest.json strictly matching PATCH_FORMAT.md Section 2
Write-Host "  - Generating bank/bank_manifest.json ..."
$vanillaList = New-Object System.Collections.Generic.List[object]
foreach ($vf in @($baselineDoc.files)) {
    $vanillaList.Add([ordered]@{
        rel_path   = [string]$vf.rel_path
        size_bytes = [int64]$vf.size_bytes
        sha256     = ([string]$vf.sha256).ToUpperInvariant()
    })
}

$packsTable = [ordered]@{}
$managedMods = [ordered]@{
    Katana_D3            = New-Object System.Collections.Generic.List[object]
    YokaiMorph_V4_N2Port = New-Object System.Collections.Generic.List[object]
}
$pluginsTable = [ordered]@{}
$pluginAssetDirs = [ordered]@{
    YokaiMorphRevival_assets = New-Object System.Collections.Generic.List[object]
}

$allBankFiles = @(Get-ChildItem -LiteralPath $dstBank -File -Recurse | Sort-Object FullName)
foreach ($bf in $allBankFiles) {
    $rel = Get-RelativeForwardPath -BaseDir $dstBank -FullPath $bf.FullName
    if ($rel -ieq 'bank_manifest.json') { continue }
    if ($rel -match '(?i)14ef2b85') {
        throw "BANNED retired clip 0x14EF2B85 detected in bank/: $rel"
    }
    $sz = [int64]$bf.Length
    $sha = Get-FileSha256Upper -Path $bf.FullName
    $packsTable[$rel] = [ordered]@{ size_bytes = $sz; sha256 = $sha }

    if ($rel.StartsWith('mods/Katana_D3/')) {
        $managedMods['Katana_D3'].Add([ordered]@{ file = $rel.Substring('mods/Katana_D3/'.Length); size_bytes = $sz; sha256 = $sha })
    }
    elseif ($rel.StartsWith('mods/YokaiMorph_V4_N2Port/')) {
        $managedMods['YokaiMorph_V4_N2Port'].Add([ordered]@{ file = $rel.Substring('mods/YokaiMorph_V4_N2Port/'.Length); size_bytes = $sz; sha256 = $sha })
    }
    elseif ($rel.StartsWith('plugins/YokaiMorphRevival_assets/')) {
        $pluginAssetDirs['YokaiMorphRevival_assets'].Add([ordered]@{
            file       = $rel.Substring('plugins/YokaiMorphRevival_assets/'.Length)
            size_bytes = $sz
            sha256     = $sha
        })
    }
    elseif ($rel.StartsWith('plugins/')) {
        $pluginsTable[$rel.Substring('plugins/'.Length)] = [ordered]@{ size_bytes = $sz; sha256 = $sha }
    }
}

$bankManifest = [ordered]@{
    schema_version      = '2.0.0'
    target_game_version = '3.0.2.0'
    nioh3_exe           = [ordered]@{
        size_bytes = [int64]$baselineDoc.nioh3_exe.size_bytes
        sha256     = $ExpectedV301ExeSha256
    }
    vanilla_files       = @($vanillaList.ToArray())
    packs               = $packsTable
    managed_mods        = [ordered]@{
        Katana_D3            = @($managedMods['Katana_D3'].ToArray())
        YokaiMorph_V4_N2Port = @($managedMods['YokaiMorph_V4_N2Port'].ToArray())
    }
    plugins             = $pluginsTable
    plugin_asset_dirs   = [ordered]@{
        YokaiMorphRevival_assets = @($pluginAssetDirs['YokaiMorphRevival_assets'].ToArray())
    }
}
Write-Utf8File -Path (Join-Path $dstBank 'bank_manifest.json') -Content ($bankManifest | ConvertTo-Json -Depth 10) -WithBom $false -ForceCrlf $false
Write-Host "  - [OK] bank_manifest.json written ($($packsTable.Count) verified bank files)."

# 2.5 GUI scripts, i18n, docs, root launchers & manuals
Copy-TreeClean -SrcDir (Join-Path $guiDir 'scripts') -DstDir (Join-Path $StageDir 'scripts')
Copy-TreeClean -SrcDir (Join-Path $guiDir 'i18n')    -DstDir (Join-Path $StageDir 'i18n')
Copy-TreeClean -SrcDir (Join-Path $guiDir 'docs')    -DstDir (Join-Path $StageDir 'docs')
Copy-Item -LiteralPath (Join-Path $guiDir 'docs\README_ZH.md') -Destination (Join-Path $StageDir 'README_ZH.md') -Force
Copy-Item -LiteralPath (Join-Path $guiDir 'docs\README_EN.md') -Destination (Join-Path $StageDir 'README_EN.md') -Force

# Copy batch launchers preserving strict UTF-8 WITHOUT BOM + CRLF
foreach ($batRel in @('Nioh3ModManager.bat', $zhBatName)) {
    $batText = [System.IO.File]::ReadAllText((Join-Path $guiDir $batRel), [System.Text.Encoding]::UTF8)
    Write-Utf8File -Path (Join-Path $StageDir $batRel) -Content $batText -WithBom $false -ForceCrlf $true
}

# 2.6 Prerequisites (MIT dinput8.dll + LooseFileLoader.ini + optional -LocalOnly LooseFileLoader.dll)
$dstPrereq = Join-Path $StageDir 'payload\prerequisites'
Ensure-Directory -Path $dstPrereq
Copy-Item -LiteralPath $dinput8Src -Destination (Join-Path $dstPrereq 'dinput8.dll') -Force
$lflIni = @'
[LooseFileLoader]
EnableAssetLoadingLog=0
DisableStreamingLoading=0
EnableConsole=0
AssetLoggerFilters=
'@
Write-Utf8File -Path (Join-Path $dstPrereq 'LooseFileLoader.ini') -Content $lflIni -WithBom $false -ForceCrlf $true
if ($LocalOnly) {
    Copy-Item -LiteralPath $looseSrc -Destination (Join-Path $dstPrereq 'LooseFileLoader.dll') -Force
}

# Bilingual drop folders (ZH drop folder and Prerequisites/)
$zhDropDir = Join-Path $StageDir (-join [char[]]@(0x524D, 0x7F6E))
$enDropDir = Join-Path $StageDir 'Prerequisites'
Ensure-Directory -Path $zhDropDir
Ensure-Directory -Path $enDropDir

$zhGuideFile = if ($LocalOnly) { 'DROP_GUIDE_ZH_LOCAL.txt' } else { 'DROP_GUIDE_ZH_PUBLIC.txt' }
$zhGuide = [System.IO.File]::ReadAllText((Join-Path $ScriptDir $zhGuideFile), [System.Text.Encoding]::UTF8)
Write-Utf8File -Path (Join-Path $zhDropDir ((-join [char[]]@(0x8BF4,0x660E)) + '.txt')) -Content $zhGuide -WithBom $true -ForceCrlf $true

$enGuide = if ($LocalOnly) {
    "LOCAL-ONLY PRIVATE EDITION: includes dinput8.dll, LooseFileLoader.dll, and LooseFileLoader.ini. DO NOT REDISTRIBUTE.`n`n"
} else {
    "PUBLIC SHAREABLE EDITION: bundles MIT-licensed dinput8.dll and default LooseFileLoader.ini.`n" +
    "For loose-file features (Yokai models, Ki Pulse Audio/Visual, Katana Dual Arts), download Loose File Loader from kassent's official NexusMods page:`n" +
    "https://www.nexusmods.com/nioh3/mods/90`n`n" +
    "Drop the downloaded archive (ZIP/7z/RAR) or LooseFileLoader.dll into this folder, or click [Import Archive] in the manager's Tools & Diagnostics tab.`n`n"
}
$enGuide += "Pure Dash Skates mode requires zero DLLs. Always close Nioh3.exe before applying or restoring.`nCredits to kassent (NIOH3-Plugin-Loader / Loose File Loader)."
Write-Utf8File -Path (Join-Path $enDropDir 'README.txt') -Content $enGuide -WithBom $false -ForceCrlf $true

# 2.7 ThirdPartyNotices & LICENSE.md
$dstNotices = Join-Path $StageDir 'ThirdPartyNotices'
Ensure-Directory -Path $dstNotices
$noticeMap = [ordered]@{
    'NIOH3-Plugin-Loader.txt' = (Join-Path $RuntimeRoot 'tools\plugin-loader\LICENSE')
    'fmt.txt'                 = (Join-Path $RuntimeRoot 'tools\fmt\LICENSE')
    'spdlog.txt'              = (Join-Path $RuntimeRoot 'tools\spdlog\LICENSE')
    'zlib.txt'                = (Join-Path $RuntimeRoot 'tools\zlib\LICENSE')
    'nlohmann-json.txt'       = (Join-Path $RuntimeRoot 'tools\json\LICENSE.MIT')
    'Nioh-3-Engine.txt'       = (Join-Path $RepoRoot 'docs\research\performance_optimization\references\AhmxdNYC_Nioh-3-Engine\LICENSE')
    'nioh3fps.txt'            = (Join-Path $RepoRoot 'docs\research\performance_optimization\references\yogesh1239_nioh3fps\LICENSE')
}
foreach ($nk in $noticeMap.Keys) {
    $srcLic = $noticeMap[$nk]
    if ([System.IO.File]::Exists($srcLic)) {
        Copy-Item -LiteralPath $srcLic -Destination (Join-Path $dstNotices $nk) -Force
    }
    elseif ($nk -in @('NIOH3-Plugin-Loader.txt', 'fmt.txt', 'spdlog.txt')) {
        throw "Required third-party notice missing: $srcLic"
    }
}
$safetyHookLic = Join-Path $RepoRoot ((-join [char[]]@(0x4EC1,0x738B)) + '3' + (-join [char[]]@(0x5996,0x602A,0x6280,0x53D8,0x8EAB,0x590D,0x6D3B)) + '\build_plugin\third_party\SAFETYHOOK_LICENSE.txt')
if ([System.IO.File]::Exists($safetyHookLic)) {
    Copy-Item -LiteralPath $safetyHookLic -Destination (Join-Path $dstNotices 'SafetyHook.txt') -Force
}

$loaderEditionFile = if ($LocalOnly) { 'LOADER_EDITION_LOCAL.txt' } else { 'LOADER_EDITION_PUBLIC.txt' }
$loaderEditionText = [System.IO.File]::ReadAllText((Join-Path $ScriptDir $loaderEditionFile), [System.Text.Encoding]::UTF8).Trim()
$licTemplatePath = Join-Path $ScriptDir 'LICENSE_TEMPLATE.md'
$licContent = [System.IO.File]::ReadAllText($licTemplatePath, [System.Text.Encoding]::UTF8)
$licContent = $licContent.Replace('{{VERSION}}', $Version).Replace('{{BUILD_DATE}}', $BuildDate).Replace('{{LOADER_EDITION}}', $loaderEditionText)
Write-Utf8File -Path (Join-Path $StageDir 'LICENSE.md') -Content $licContent -WithBom $true -ForceCrlf $true

# ============================================================================
# Stage 3: Composer Bank Self-Verification Gate
# ============================================================================
Write-Host "[Stage 3/5] Running Nioh3ModComposer.exe verify-bank hard gate..." -ForegroundColor Yellow
$stagedComposer = Join-Path $StageDir 'bin\Nioh3ModComposer.exe'
$verifyBankOut = & $stagedComposer verify-bank --bank $dstBank 2>&1
if ($LASTEXITCODE -ne 0) {
    throw "Nioh3ModComposer.exe verify-bank FAILED (exit=$LASTEXITCODE):`n$($verifyBankOut -join "`n")"
}
Write-Host "  - [OK] Nioh3ModComposer.exe verify-bank PASSED (exit 0)."

# ============================================================================
# Stage 4: Post-Pack Hard Self-Checks (Forbidden Files, Path Leaks, BOM)
# ============================================================================
Write-Host "[Stage 4/5] Running post-pack hygiene, leak, and BOM self-checks..." -ForegroundColor Yellow

$allItems = @(Get-ChildItem -LiteralPath $StageDir -Recurse -Force)
$allowedLoosePath = if ($LocalOnly) { [System.IO.Path]::GetFullPath((Join-Path $dstPrereq 'LooseFileLoader.dll')) } else { '' }
$allowedDinputPath = [System.IO.Path]::GetFullPath((Join-Path $dstPrereq 'dinput8.dll'))
$allowedLooseIniPath = [System.IO.Path]::GetFullPath((Join-Path $dstPrereq 'LooseFileLoader.ini'))

$forbiddenExactNames = @(
    '0x14EF2B85.g1a',
    'DragonBladeProbe.dll',
    'YokaiMorphRevival_loadout.json',
    '.git',
    '__pycache__',
    '_repro_check'
)
$forbiddenExts = @('.pdb', '.obj', '.ilk', '.exp', '.lib', '.log', '.pyc')

foreach ($it in $allItems) {
    foreach ($fn in $forbiddenExactNames) {
        if ($it.Name -ieq $fn) {
            throw "Forbidden item '$fn' found in staged package: $($it.FullName)"
        }
    }
    if (-not $it.PSIsContainer) {
        $full = [System.IO.Path]::GetFullPath($it.FullName)
        if ($it.Name -ieq 'LooseFileLoader.dll' -and $full -ine $allowedLoosePath) {
            throw "LooseFileLoader.dll is FORBIDDEN in this edition/location: $full"
        }
        if ($it.Name -ieq 'dinput8.dll' -and $full -ine $allowedDinputPath) {
            throw "Unexpected dinput8.dll location: $full"
        }
        if ($it.Name -ieq 'LooseFileLoader.ini' -and $full -ine $allowedLooseIniPath) {
            throw "Unexpected LooseFileLoader.ini location: $full"
        }
        if ($forbiddenExts -contains $it.Extension.ToLowerInvariant()) {
            throw "Forbidden build artifact extension in staged package: $full"
        }
        if ($it.Name -match '^test_.*\.exe$' -or $it.Name -ieq 'test12.exe') {
            throw "Forbidden test executable in staged package: $full"
        }
    }
}
Write-Host "  - [OK] Zero forbidden files/artifacts (Public LooseFileLoader.dll ban & 0x14EF2B85 ban enforced)."

# Leak & unresolved-placeholder scan across all text files
$textExts = @('.json', '.ps1', '.psm1', '.xaml', '.md', '.txt', '.bat', '.ini')
$leakPatternsAll = @(
    '<LOCAL_WORKSPACE>',
    '<LOCAL_WORKSPACE>',
    '<USER_HOME>',
    '<USER_HOME>',
    '<MODDING_TOOLS_DIR>',
    '<MODDING_TOOLS_DIR>',
    '{{VERSION}}',
    '{{BUILD_DATE}}',
    '{{LOADER_EDITION}}'
)
$leakPatternsCode = @('D:\SteamLibrary', 'D:\\SteamLibrary')
$scannedTextCount = 0
foreach ($it in $allItems) {
    if ($it.PSIsContainer) { continue }
    $ext = $it.Extension.ToLowerInvariant()
    if ($textExts -notcontains $ext) { continue }
    $txt = [System.IO.File]::ReadAllText($it.FullName, [System.Text.Encoding]::UTF8)
    foreach ($pat in $leakPatternsAll) {
        if ($txt.IndexOf($pat, [System.StringComparison]::OrdinalIgnoreCase) -ge 0) {
            throw "Path/placeholder leak '$pat' detected in $($it.FullName)"
        }
    }
    if ($ext -in @('.json', '.ps1', '.psm1', '.xaml', '.ini')) {
        foreach ($pat in $leakPatternsCode) {
            if ($txt.IndexOf($pat, [System.StringComparison]::OrdinalIgnoreCase) -ge 0) {
                throw "Hardcoded live path leak '$pat' detected in $($it.FullName)"
            }
        }
    }
    $scannedTextCount++
}
Write-Host "  - [OK] Leak & placeholder scan PASSED across $scannedTextCount text files."

# UTF-8 NO-BOM assertion on both root .bat launchers
foreach ($batRel in @('Nioh3ModManager.bat', $zhBatName)) {
    $bytes = [System.IO.File]::ReadAllBytes((Join-Path $StageDir $batRel))
    if ($bytes.Length -ge 3 -and $bytes[0] -eq 0xEF -and $bytes[1] -eq 0xBB -and $bytes[2] -eq 0xBF) {
        throw "Root batch launcher starts with UTF-8 BOM: $batRel"
    }
}
Write-Host "  - [OK] Both root .bat launchers confirmed UTF-8 without BOM."

# Generate release_manifest.json (complete package inventory)
$inv = New-Object System.Collections.Generic.List[object]
$totalBytes = [int64]0
foreach ($f in @(Get-ChildItem -LiteralPath $StageDir -File -Recurse | Sort-Object FullName)) {
    $rel = Get-RelativeForwardPath -BaseDir $StageDir -FullPath $f.FullName
    if ($rel -ieq 'release_manifest.json') { continue }
    $totalBytes += [int64]$f.Length
    $inv.Add([ordered]@{
        rel_path   = $rel
        size_bytes = [int64]$f.Length
        sha256     = (Get-FileSha256Upper -Path $f.FullName)
    })
}
$relManifest = [ordered]@{
    schema_version      = '2.0.0'
    package_version     = $Version
    edition             = if ($LocalOnly) { 'local_only' } else { 'public_shareable' }
    target_game_version = '3.0.2.0'
    build_date          = $BuildDate
    author              = (-join [char[]]@(0x53EA,0x77E5,0x9053,0x73A9,0x5927,0x86C7,0x7684,0x5E9F,0x67F4))
    license             = 'CC BY-NC-SA 4.0'
    file_count          = $inv.Count
    total_bytes         = $totalBytes
    files               = @($inv.ToArray())
}
Write-Utf8File -Path (Join-Path $StageDir 'release_manifest.json') -Content ($relManifest | ConvertTo-Json -Depth 8) -WithBom $false -ForceCrlf $false

# ============================================================================
# Stage 5: Create ZIP Archive & Summary
# ============================================================================
$zipPath = Join-Path $OutputRoot ($StageName + '.zip')
$zipBytes = [int64]0
$zipSha = ''
if (-not $SkipZip) {
    Write-Host "[Stage 5/5] Creating optimal ZIP archive: $zipPath ..." -ForegroundColor Yellow
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    if ([System.IO.File]::Exists($zipPath)) { Remove-Item -LiteralPath $zipPath -Force }
    [System.IO.Compression.ZipFile]::CreateFromDirectory(
        $StageDir,
        $zipPath,
        [System.IO.Compression.CompressionLevel]::Optimal,
        $true
    )
    $zipBytes = (Get-Item -LiteralPath $zipPath).Length
    $zipSha = Get-FileSha256Upper -Path $zipPath
    Write-Utf8File -Path ($zipPath + '.sha256.txt') -Content ("{0} *{1}`n" -f $zipSha, (Split-Path -Leaf $zipPath)) -WithBom $false -ForceCrlf $false
}

Write-Host ""
Write-Host "========================================================================" -ForegroundColor Green
Write-Host "  SUCCESS: $StageName" -ForegroundColor Green
Write-Host ("  Stage Dir : {0}" -f $StageDir)
Write-Host ("  Files     : {0} ({1:N2} MB uncompressed)" -f ($inv.Count + 1), ($totalBytes / 1MB))
if (-not $SkipZip) {
    Write-Host ("  ZIP Path  : {0}" -f $zipPath)
    Write-Host ("  ZIP Size  : {0:N0} B ({1:N2} MB)" -f $zipBytes, ($zipBytes / 1MB))
    Write-Host ("  ZIP SHA256: {0}" -f $zipSha)
}
Write-Host "========================================================================" -ForegroundColor Green
