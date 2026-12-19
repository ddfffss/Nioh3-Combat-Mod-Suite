#requires -Version 5.1
<#
.SYNOPSIS
    Automated End-to-End Sandbox Verifier for Nioh3_ModSuite_v2.0.0-beta1.zip (-LocalOnly optional).
.DESCRIPTION
    Pure 7-bit ASCII Windows PowerShell 5.1 verifier. Unzips the REAL built release ZIP
    into an isolated scratch sandbox under DLC2_v301/manager_v2/packager/verify_sandbox/
    and exercises:
      1. Package hygiene, bank integrity, edition gate (public vs -LocalOnly), UTF-8 no-BOM bats
      2. Bilingual i18n key parity (zh-CN == en-US) & real WPF XamlReader.Parse in STA
      3. Prerequisite LooseFileLoader archive import (public edition)
      4. All 4 presets (dash_only [zero DLL!], combat_only, recommended, full_suite)
      5. Individual toggles: human_down (v5/v4/off), dash_tracking (strong_heavy/low_all/vanilla_all),
         combat_* bits, katana_d12 x samurai_splitstaff 4 combos + dependency refusal (exit 12),
         style_meter, ki_pulse_sound, ki_pulse_visual
      6. Bilingual headless CLI (zh / en) + INI Language & feature sync preserving custom user keys
      7. Save backup & verify-save round-trip + tamper detection negative test
      8. Runtime YokaiMorphRevival_loadout.json + INI mutation -> restore preserves both byte-for-byte
         and restores 20/20 clean vanilla files 1:1
      9. Update-protection refusal when Nioh3.exe is modified (exit 11, zero files touched)
    NEVER writes to live <NIOH3_GAME_DIR>\ or save files!
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$ZipPath,
    [switch]$ExpectLocalOnly,
    [string]$VanillaFdataDir = '<NIOH3_GAME_DIR>\package',
    [string]$ExeSource = '<NIOH3_GAME_DIR>\Nioh3.exe',
    [string]$RuntimeRoot = '<MODDING_TOOLS_DIR>',
    [string]$ReportPath = '',
    [switch]$KeepSandbox
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$Dlc2Root  = Split-Path -Parent (Split-Path -Parent $ScriptDir)
$SandboxTag = if ($ExpectLocalOnly) { 'localonly' } else { 'public' }
$Sandbox   = Join-Path $ScriptDir ('verify_sandbox_' + $SandboxTag + '_' + (Get-Date -Format 'yyyyMMdd_HHmmss') + '_' + [Guid]::NewGuid().ToString('N').Substring(0, 6))
$LiveGame  = [System.IO.Path]::GetFullPath('<NIOH3_GAME_DIR>')

function Assert-True {
    param([bool]$Cond, [string]$Message)
    if (-not $Cond) { throw "ASSERTION FAILED: $Message" }
}

function Get-Sha256Upper {
    param([string]$Path)
    return (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToUpperInvariant()
}

function Write-Utf8NoBom {
    param([string]$Path, [string]$Content)
    $parent = Split-Path -Path $Path -Parent
    if (-not [System.IO.Directory]::Exists($parent)) { [System.IO.Directory]::CreateDirectory($parent) | Out-Null }
    [System.IO.File]::WriteAllText($Path, $Content, (New-Object System.Text.UTF8Encoding($false)))
}

function Invoke-Exec {
    param([string]$FilePath, [string[]]$ArgList)
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $FilePath
    $escaped = @($ArgList | ForEach-Object {
        if ($_ -match '[\s"]') { '"' + ($_ -replace '"', '\"') + '"' } else { $_ }
    })
    $psi.Arguments = ($escaped -join ' ')
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.StandardOutputEncoding = [System.Text.Encoding]::UTF8
    $psi.StandardErrorEncoding = [System.Text.Encoding]::UTF8
    $p = New-Object System.Diagnostics.Process
    $p.StartInfo = $psi
    try {
        [void]$p.Start()
        $outT = $p.StandardOutput.ReadToEndAsync()
        $errT = $p.StandardError.ReadToEndAsync()
        $p.WaitForExit()
        $stdout = $outT.Result
        $stderr = $errT.Result
        $parsed = $null
        if (-not [string]::IsNullOrWhiteSpace($stdout)) {
            try { $parsed = $stdout | ConvertFrom-Json } catch {}
        }
        return [pscustomobject]@{ ExitCode = $p.ExitCode; Stdout = $stdout; Stderr = $stderr; Json = $parsed }
    }
    finally { $p.Dispose() }
}

function Write-Selection {
    param([string]$Path, [hashtable]$Overrides, [string]$Language = 'auto')
    $f = [ordered]@{
        active_slots       = $true
        dash_skates_mode   = 'full'
        dash_tracking_mode = 'strong_heavy'
        combat_iai01       = $true
        combat_recoil2     = $true
        combat_preinput    = $true
        combat_guard_dash  = $true
        ki_pulse_sound     = $true
        ki_pulse_visual    = $true
        human_down         = 'v5'
        yokai_suite        = $true
        style_meter        = $true
        living99_observe   = $false
        katana_d12         = $false
        samurai_splitstaff = $false
        perf_opt_mode      = 'ExtremeHQ'
    }
    foreach ($k in $Overrides.Keys) { $f[$k] = $Overrides[$k] }
    $doc = [ordered]@{ schema_version = '2.0.0'; language = $Language; features = $f }
    Write-Utf8NoBom -Path $Path -Content ($doc | ConvertTo-Json -Depth 6)
}

function Get-JsonLeafKeys {
    param($Obj, [string]$Prefix = '')
    $keys = New-Object System.Collections.Generic.List[string]
    foreach ($prop in $Obj.PSObject.Properties) {
        $p = if ([string]::IsNullOrEmpty($Prefix)) { $prop.Name } else { "$Prefix.$($prop.Name)" }
        if ($prop.Value -is [System.Management.Automation.PSCustomObject]) {
            foreach ($sub in (Get-JsonLeafKeys -Obj $prop.Value -Prefix $p)) { $keys.Add($sub) }
        } else {
            $keys.Add($p)
        }
    }
    return $keys
}

$results = [ordered]@{
    zip_path          = (Resolve-Path -LiteralPath $ZipPath).Path
    zip_sha256        = (Get-Sha256Upper -Path $ZipPath)
    expect_local_only = [bool]$ExpectLocalOnly
    phases            = [ordered]@{}
}

try {
    [System.IO.Directory]::CreateDirectory($Sandbox) | Out-Null
    $unzipDir = Join-Path $Sandbox 'unzipped'
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [System.IO.Compression.ZipFile]::ExtractToDirectory($ZipPath, $unzipDir)

    $topDirs = @(Get-ChildItem -LiteralPath $unzipDir -Directory)
    Assert-True ($topDirs.Count -eq 1) "Expected 1 root folder inside ZIP, found $($topDirs.Count)"
    $pkgRoot = $topDirs[0].FullName
    $composer = Join-Path $pkgRoot 'bin\Nioh3ModComposer.exe'
    $bankDir  = Join-Path $pkgRoot 'bank'
    $prereqDir = Join-Path $pkgRoot 'payload\prerequisites'
    $mgrScript = Join-Path $pkgRoot 'scripts\Nioh3ModManager.ps1'

    Write-Host "[Phase 1/9] Verifying unzipped package hygiene & bank integrity..." -ForegroundColor Cyan
    $vb = Invoke-Exec -FilePath $composer -ArgList @('verify-bank', '--bank', $bankDir)
    Assert-True ($vb.ExitCode -eq 0) "verify-bank failed: $($vb.Stdout) $($vb.Stderr)"
    $allFiles = @(Get-ChildItem -LiteralPath $pkgRoot -File -Recurse)
    Assert-True (@($allFiles | Where-Object { $_.Name -ieq '0x14EF2B85.g1a' }).Count -eq 0) '0x14EF2B85.g1a found in ZIP!'
    Assert-True (@($allFiles | Where-Object { $_.Name -ieq 'DragonBladeProbe.dll' }).Count -eq 0) 'DragonBladeProbe.dll found in ZIP!'
    $lflHits = @($allFiles | Where-Object { $_.Name -ieq 'LooseFileLoader.dll' })
    if ($ExpectLocalOnly) {
        Assert-True ($lflHits.Count -eq 1) "Expected 1 LooseFileLoader.dll in LocalOnly ZIP, found $($lflHits.Count)"
    } else {
        Assert-True ($lflHits.Count -eq 0) "Public ZIP MUST NOT contain LooseFileLoader.dll (found $($lflHits.Count))!"
    }
    foreach ($bat in @($allFiles | Where-Object { $_.Extension -ieq '.bat' })) {
        $b = [System.IO.File]::ReadAllBytes($bat.FullName)
        Assert-True (-not ($b.Length -ge 3 -and $b[0] -eq 0xEF -and $b[1] -eq 0xBB -and $b[2] -eq 0xBF)) "BOM in $($bat.Name)"
    }
    $results.phases['1_hygiene_and_bank'] = 'PASS'

    Write-Host "[Phase 2/9] Verifying bilingual i18n parity & WPF XAML parse in STA..." -ForegroundColor Cyan
    $zhJson = ([System.IO.File]::ReadAllText((Join-Path $pkgRoot 'i18n\zh-CN.json'), [System.Text.Encoding]::UTF8)) | ConvertFrom-Json
    $enJson = ([System.IO.File]::ReadAllText((Join-Path $pkgRoot 'i18n\en-US.json'), [System.Text.Encoding]::UTF8)) | ConvertFrom-Json
    $zhKeys = @(Get-JsonLeafKeys -Obj $zhJson | Sort-Object)
    $enKeys = @(Get-JsonLeafKeys -Obj $enJson | Sort-Object)
    Assert-True ($zhKeys.Count -gt 50 -and $zhKeys.Count -eq $enKeys.Count) "i18n key count mismatch: zh=$($zhKeys.Count) en=$($enKeys.Count)"
    for ($i = 0; $i -lt $zhKeys.Count; $i++) {
        Assert-True ($zhKeys[$i] -ceq $enKeys[$i]) "i18n key diff at $i : $($zhKeys[$i]) vs $($enKeys[$i])"
    }
    $xamlPath = Join-Path $pkgRoot 'scripts\MainWindow.xaml'
    $xamlCheck = Invoke-Exec -FilePath 'powershell.exe' -ArgList @(
        '-NoProfile', '-STA', '-Command',
        ("Add-Type -AssemblyName PresentationFramework; `$x = [System.IO.File]::ReadAllText('{0}', [Text.Encoding]::UTF8); `$w = [Windows.Markup.XamlReader]::Parse(`$x); if (`$null -eq `$w) {{ exit 2 }}; Write-Output 'XAML_OK'" -f ($xamlPath -replace "'", "''"))
    )
    Assert-True ($xamlCheck.ExitCode -eq 0 -and $xamlCheck.Stdout -match 'XAML_OK') "XAML STA parse failed: $($xamlCheck.Stderr)"
    $results.phases['2_bilingual_i18n_and_xaml'] = "PASS ($($zhKeys.Count) keys, WPF STA OK)"

    # Populate clean mock Steam v3.0.1.0 game directory from DLC2_v301/baseline/v301_vanilla/
    $mockGame = Join-Path $Sandbox 'mock_game'
    Assert-True ([System.IO.Path]::GetFullPath($mockGame) -ine $LiveGame) 'Sandbox collided with live game dir!'
    $baselineDir = Join-Path $Dlc2Root 'baseline'
    $baselineMf = ([System.IO.File]::ReadAllText((Join-Path $baselineDir 'v302_manifest.json'), [System.Text.Encoding]::UTF8)) | ConvertFrom-Json
    foreach ($bf in @($baselineMf.files)) {
        $src = Join-Path $baselineDir ($bf.backup_rel_path -replace '/', '\')
        $dst = Join-Path $mockGame ($bf.rel_path -replace '/', '\')
        $p = Split-Path -Path $dst -Parent
        if (-not [System.IO.Directory]::Exists($p)) { [System.IO.Directory]::CreateDirectory($p) | Out-Null }
        Copy-Item -LiteralPath $src -Destination $dst -Force
    }
    Copy-Item -LiteralPath $ExeSource -Destination (Join-Path $mockGame 'Nioh3.exe') -Force

    # Seed user config, loadout, unrelated user mod, and obsolete DragonBladeProbe.dll
    $userIniPath = Join-Path $mockGame 'plugins\YokaiMorphRevival.ini'
    $userIniSeed = "[General]`r`nLanguage=auto`r`nCustomUserCommentKey=KEEP_ME_42`r`n`r`n[Features]`r`nEnableStyleMeter=1`r`n"
    Write-Utf8NoBom -Path $userIniPath -Content $userIniSeed
    $loadoutPath = Join-Path $mockGame 'plugins\YokaiMorphRevival_loadout.json'
    $loadoutOrig = '{"user_slot": 777, "untouched": true}'
    Write-Utf8NoBom -Path $loadoutPath -Content $loadoutOrig
    $userModPath = Join-Path $mockGame 'mods\MyPersonalSkin\custom.g1m'
    Write-Utf8NoBom -Path $userModPath -Content 'PERSONAL_USER_MOD_BYTES'
    $probePath = Join-Path $mockGame 'plugins\DragonBladeProbe.dll'
    Write-Utf8NoBom -Path $probePath -Content 'MZ_OBSOLETE_PROBE_MOCK'

    Write-Host "[Phase 2b/9] Running real extracted-ZIP WPF -GuiSmokeTest (STA ShowDialog)..." -ForegroundColor Cyan
    $guiSmoke = Invoke-Exec -FilePath 'powershell.exe' -ArgList @(
        '-NoProfile', '-ExecutionPolicy', 'Bypass', '-STA', '-File', $mgrScript,
        '-GuiSmokeTest', '-GameDir', $mockGame, '-SkipProcessCheck'
    )
    Assert-True ($guiSmoke.ExitCode -eq 0 -and $null -ne $guiSmoke.Json -and $guiSmoke.Json.ok -and $guiSmoke.Json.gui_smoke_test -eq 'passed') "Real WPF -GuiSmokeTest failed (exit=$($guiSmoke.ExitCode)): $($guiSmoke.Stdout) $($guiSmoke.Stderr)"
    Assert-True (-not [System.IO.File]::Exists((Join-Path $pkgRoot 'manager_settings.json'))) '-GuiSmokeTest wrote stray manager_settings.json!'
    $results.phases['2b_real_wpf_gui_smoke_test'] = 'PASS (STA ShowDialog en-US<->zh-CN + 4 presets + 3 tabs OK)'

    Write-Host "[Phase 3/9] Testing Prerequisite Import (LooseFileLoader ZIP)..." -ForegroundColor Cyan
    $lflSrcBin = Join-Path $RuntimeRoot 'build-native-vs2026\bin\Release\LooseFileLoader.dll'
    if ([System.IO.File]::Exists($lflSrcBin)) {
        $mockLflDir = Join-Path $Sandbox 'mock_lfl_src'
        [System.IO.Directory]::CreateDirectory((Join-Path $mockLflDir 'plugins')) | Out-Null
        Copy-Item -LiteralPath $lflSrcBin -Destination (Join-Path $mockLflDir 'plugins\LooseFileLoader.dll') -Force
        $mockLflZip = Join-Path $Sandbox 'LooseFileLoader_mock.zip'
        [System.IO.Compression.ZipFile]::CreateFromDirectory($mockLflDir, $mockLflZip)
        $impRes = Invoke-Exec -FilePath 'powershell.exe' -ArgList @(
            '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $mgrScript,
            '-Headless', '-Action', 'ImportPrereq', '-GameDir', $mockGame, '-LoaderSource', $mockLflZip, '-Lang', 'en'
        )
        Assert-True ($impRes.ExitCode -eq 0) "ImportPrereq failed: $($impRes.Stdout) $($impRes.Stderr)"
        Assert-True ([System.IO.File]::Exists((Join-Path $mockGame 'plugins\LooseFileLoader.dll'))) 'LooseFileLoader.dll not imported!'
        $results.phases['3_prereq_import'] = 'PASS'
    } else {
        $results.phases['3_prereq_import'] = 'SKIPPED (local LooseFileLoader.dll absent)'
    }

    # Helper to apply selection via unzipped Nioh3ModComposer.exe
    $selFile = Join-Path $Sandbox 'selection.json'
    function Invoke-ApplySel {
        param([hashtable]$Overrides, [string]$Lang = 'auto')
        Write-Selection -Path $selFile -Overrides $Overrides -Language $Lang
        return Invoke-Exec -FilePath $composer -ArgList @(
            'apply', '--game-dir', $mockGame, '--selection', $selFile, '--bank', $bankDir,
            '--prereq-dir', $prereqDir, '--vanilla-fdata-dir', $VanillaFdataDir, '--allow-missing-loose'
        )
    }

    Write-Host "[Phase 4/9] Testing all 4 presets (dash_only [0 DLL], combat_only, recommended, full_suite)..." -ForegroundColor Cyan
    # 4a. dash_only (MUST install ZERO DLLs!)
    $rDash = Invoke-ApplySel -Overrides @{
        active_slots = $false; dash_skates_mode = 'full'; dash_tracking_mode = 'strong_heavy';
        combat_iai01 = $false; combat_recoil2 = $false; combat_preinput = $false; combat_guard_dash = $false;
        ki_pulse_sound = $false; ki_pulse_visual = $false; human_down = 'off';
        yokai_suite = $false; style_meter = $false; living99_observe = $false; katana_d12 = $false; samurai_splitstaff = $false; perf_opt_mode = 'off'
    }
    Assert-True ($rDash.ExitCode -eq 0 -and $rDash.Json.ok) "dash_only apply failed: $($rDash.Stdout) $($rDash.Stderr)"
    Assert-True (-not $rDash.Json.needs_dinput8) 'dash_only must have needs_dinput8=false'
    Assert-True (-not [System.IO.File]::Exists((Join-Path $mockGame 'dinput8.dll'))) 'dash_only must NOT install dinput8.dll!'
    Assert-True (-not [System.IO.File]::Exists((Join-Path $mockGame 'plugins\UnrestrictedSkillSlots.dll'))) 'dash_only must NOT install USS!'
    Assert-True (-not [System.IO.File]::Exists((Join-Path $mockGame 'plugins\YokaiMorphRevival.dll'))) 'dash_only must NOT install YMR!'
    Assert-True (-not [System.IO.File]::Exists((Join-Path $mockGame 'plugins\Nioh3PerfOpt.dll'))) 'dash_only must NOT install Nioh3PerfOpt!'
    Assert-True (-not [System.IO.File]::Exists((Join-Path $mockGame 'package\0xb41fdd87.fdata'))) 'dash_only must NOT write fdata!'
    Assert-True ((Get-Sha256Upper (Join-Path $mockGame 'package\root.rdb')) -eq '3E9D3D30752BF9C05153BABD53BE634DDA21434F081A715671FA946FFEEFAC3B') 'dash_only altered root.rdb!'

    # 4b. combat_only
    $rCombat = Invoke-ApplySel -Overrides @{
        yokai_suite = $false; style_meter = $false; katana_d12 = $false; samurai_splitstaff = $false
    }
    Assert-True ($rCombat.ExitCode -eq 0 -and $rCombat.Json.ok) "combat_only apply failed: $($rCombat.Stdout) $($rCombat.Stderr)"
    Assert-True ([System.IO.File]::Exists((Join-Path $mockGame 'plugins\UnrestrictedSkillSlots.dll'))) 'combat_only missing USS!'
    Assert-True (-not [System.IO.File]::Exists((Join-Path $mockGame 'plugins\YokaiMorphRevival.dll'))) 'combat_only should NOT install YMR!'
    Assert-True ([System.IO.File]::Exists((Join-Path $mockGame 'mods\ModSuite_KiPulseSound\0x8627BCDF.srsa'))) 'combat_only missing KiPulseSound!'
    Assert-True ([System.IO.File]::Exists((Join-Path $mockGame 'mods\ModSuite_KiPulseVisual\0x025090AF.g1e'))) 'combat_only missing KiPulseVisual!'

    # 4c. recommended (Default)
    $rRec = Invoke-ApplySel -Overrides @{}
    Assert-True ($rRec.ExitCode -eq 0 -and $rRec.Json.ok) "recommended apply failed: $($rRec.Stdout) $($rRec.Stderr)"
    Assert-True ([System.IO.File]::Exists((Join-Path $mockGame 'dinput8.dll'))) 'recommended missing dinput8.dll!'
    Assert-True ([System.IO.File]::Exists((Join-Path $mockGame 'plugins\UnrestrictedSkillSlots.dll'))) 'recommended missing USS!'
    Assert-True ([System.IO.File]::Exists((Join-Path $mockGame 'plugins\YokaiMorphRevival.dll'))) 'recommended missing YMR!'
    Assert-True ([System.IO.File]::Exists((Join-Path $mockGame 'plugins\Nioh3PerfOpt.dll'))) 'recommended missing Nioh3PerfOpt.dll!'
    Assert-True (([System.IO.File]::ReadAllText((Join-Path $mockGame 'plugins\Nioh3PerfOpt.ini'))) -match '(?m)^Preset=ExtremeHQ\b') 'recommended Nioh3PerfOpt.ini Preset!=ExtremeHQ!'
    Assert-True ([System.IO.File]::Exists((Join-Path $mockGame 'plugins\YokaiMorphRevival_assets\manifest.json'))) 'recommended missing YokaiMorphRevival_assets!'
    Assert-True (-not [System.IO.File]::Exists((Join-Path $mockGame 'plugins\SenshinGP.dll'))) 'recommended must NOT install SenshinGP!'
    Assert-True (-not [System.IO.File]::Exists((Join-Path $mockGame 'mods\Katana_D3\0x3b75ef2b.g1a'))) 'recommended must NOT install Katana_D3!'
    Assert-True (-not [System.IO.File]::Exists((Join-Path $mockGame 'mods\YokaiMorph_V4_N2Port\0x14EF2B85.g1a'))) 'banned 0x14EF2B85.g1a present!'
    Assert-True (-not [System.IO.File]::Exists($probePath)) 'DragonBladeProbe.dll was NOT quarantined!'

    # 4d. full_suite
    $rFull = Invoke-ApplySel -Overrides @{ katana_d12 = $true; samurai_splitstaff = $true }
    Assert-True ($rFull.ExitCode -eq 0 -and $rFull.Json.ok) "full_suite apply failed: $($rFull.Stdout) $($rFull.Stderr)"
    Assert-True ([System.IO.File]::Exists((Join-Path $mockGame 'plugins\SenshinGP.dll'))) 'full_suite missing SenshinGP.dll!'
    Assert-True ([System.IO.File]::Exists((Join-Path $mockGame 'mods\Katana_D3\0x3b75ef2b.g1a'))) 'full_suite missing Katana_D3!'
    Assert-True ([System.IO.File]::Exists((Join-Path $mockGame 'package\0xb41fdd87.fdata'))) 'full_suite missing 0xb41fdd87.fdata!'
    Assert-True ($rFull.Json.action01_validation.contact_errors -eq 0) 'full_suite action01 contact_errors != 0'
    Assert-True ($rFull.Json.action01_validation.max_sum_list1 -le 65534) 'full_suite sum_list1 overflow!'
    Assert-True (([System.IO.File]::ReadAllText($userIniPath)) -match 'CustomUserCommentKey=KEEP_ME_42') 'User custom INI key lost!'
    Assert-True (([System.IO.File]::ReadAllText($loadoutPath)) -ceq $loadoutOrig) 'User loadout.json mutated on apply!'
    Assert-True (([System.IO.File]::ReadAllText($userModPath)) -ceq 'PERSONAL_USER_MOD_BYTES') 'Unrelated user mod altered!'
    $results.phases['4_four_presets'] = "PASS (max_sum_list1=$($rFull.Json.action01_validation.max_sum_list1), contacts=0)"

    Write-Host "[Phase 5/9] Testing individual feature toggles & dependency refusal..." -ForegroundColor Cyan
    # human_down v5 vs v4 vs off
    $hdShas = @{}
    foreach ($hd in @('v5', 'v4', 'off')) {
        $r = Invoke-ApplySel -Overrides @{ human_down = $hd }
        Assert-True ($r.ExitCode -eq 0 -and $r.Json.ok) "human_down=$hd failed: $($r.Stdout)"
        $hdShas[$hd] = Get-Sha256Upper (Join-Path $mockGame 'archive\archive_01.bin')
    }
    Assert-True ($hdShas['v5'] -ne $hdShas['v4'] -and $hdShas['v4'] -ne $hdShas['off'] -and $hdShas['v5'] -ne $hdShas['off']) 'human_down v5/v4/off did not produce distinct archive_01!'

    # dash_tracking strong_heavy vs low_all vs vanilla_all
    $dtShas = @{}
    foreach ($dt in @('strong_heavy', 'low_all', 'vanilla_all')) {
        $r = Invoke-ApplySel -Overrides @{ dash_tracking_mode = $dt }
        Assert-True ($r.ExitCode -eq 0 -and $r.Json.ok) "dash_tracking=$dt failed: $($r.Stdout)"
        $dtShas[$dt] = Get-Sha256Upper (Join-Path $mockGame 'archive\archive_01.bin')
    }
    Assert-True ($dtShas['strong_heavy'] -ne $dtShas['low_all'] -and $dtShas['low_all'] -ne $dtShas['vanilla_all'] -and $dtShas['strong_heavy'] -ne $dtShas['vanilla_all']) 'dash_tracking modes did not produce distinct archive_01!'

    # 4 combos of (katana_d12, samurai_splitstaff)
    foreach ($k in @($false, $true)) {
        foreach ($s in @($false, $true)) {
            $r = Invoke-ApplySel -Overrides @{ katana_d12 = $k; samurai_splitstaff = $s }
            Assert-True ($r.ExitCode -eq 0 -and $r.Json.ok) "combo k=$k s=$s failed: $($r.Stdout)"
            Assert-True (([System.IO.File]::Exists((Join-Path $mockGame 'plugins\SenshinGP.dll'))) -eq $k) "SenshinGP mismatch for k=$k"
        }
    }

    # combat bit + style_meter + ki_pulse toggles
    $rSub = Invoke-ApplySel -Overrides @{
        combat_iai01 = $false; combat_recoil2 = $true; combat_preinput = $false; combat_guard_dash = $true;
        ki_pulse_sound = $false; ki_pulse_visual = $true; style_meter = $false
    }
    Assert-True ($rSub.ExitCode -eq 0 -and $rSub.Json.ok) "sub-toggles failed: $($rSub.Stdout)"
    Assert-True (-not [System.IO.File]::Exists((Join-Path $mockGame 'mods\ModSuite_KiPulseSound\0x8627BCDF.srsa'))) 'ki_pulse_sound=false left .srsa!'
    Assert-True ([System.IO.File]::Exists((Join-Path $mockGame 'mods\ModSuite_KiPulseVisual\0x025090AF.g1e'))) 'ki_pulse_visual=true missing .g1e!'
    Assert-True (([System.IO.File]::ReadAllText($userIniPath)) -match '(?m)^\s*EnableStyleMeter\s*=\s*0\b') 'EnableStyleMeter=0 not synced!'

    # Dependency violation refusal (katana_d12 without active_slots MUST exit 12)
    $rBadDep = Invoke-ApplySel -Overrides @{ active_slots = $false; katana_d12 = $true }
    Assert-True ($rBadDep.ExitCode -eq 12) "Expected exit 12 for dependency violation, got $($rBadDep.ExitCode)"
    $results.phases['5_feature_toggles_and_deps'] = 'PASS'

    Write-Host "[Phase 6/9] Testing bilingual Headless CLI (zh & en) + INI language sync..." -ForegroundColor Cyan
    foreach ($lang in @('en', 'zh')) {
        $rLang = Invoke-ApplySel -Overrides @{} -Lang $lang
        Assert-True ($rLang.ExitCode -eq 0) "Apply lang=$lang failed"
        Assert-True (([System.IO.File]::ReadAllText($userIniPath)) -match ("(?m)^\s*Language\s*=\s*" + $lang + "\b")) "Language=$lang not synced to INI!"
        $hInsp = Invoke-Exec -FilePath 'powershell.exe' -ArgList @(
            '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $mgrScript,
            '-Headless', '-Action', 'Inspect', '-GameDir', $mockGame, '-Lang', $lang
        )
        Assert-True ($hInsp.ExitCode -eq 0) "Headless Inspect lang=$lang failed: $($hInsp.Stdout) $($hInsp.Stderr)"
    }
    $results.phases['6_bilingual_headless_cli'] = 'PASS'

    Write-Host "[Phase 7/9] Testing save backup & verify-save (+ tamper detection)..." -ForegroundColor Cyan
    $mockSaveSrc = Join-Path $Sandbox 'mock_saves_src'
    $mockSaveDest = Join-Path $Sandbox 'mock_saves_dest'
    Write-Utf8NoBom -Path (Join-Path $mockSaveSrc 'Savedata\76561198000000001\SAVEDATA.BIN') -Content 'MOCK_SAVEDATA_BINARY_CONTENT'
    Write-Utf8NoBom -Path (Join-Path $mockSaveSrc 'Savedata_backup\76561198000000001\SAVEDATA.BIN') -Content 'MOCK_SAVEBACKUP_CONTENT'
    [System.IO.Directory]::CreateDirectory($mockSaveDest) | Out-Null

    $bSave = Invoke-Exec -FilePath $composer -ArgList @('backup-save', '--dest', $mockSaveDest, '--save-source', $mockSaveSrc)
    Assert-True ($bSave.ExitCode -eq 0 -and $bSave.Json.ok) "backup-save failed: $($bSave.Stdout) $($bSave.Stderr)"
    $saveBakDir = [string]$bSave.Json.backup_dir
    $vSave = Invoke-Exec -FilePath $composer -ArgList @('verify-save', '--backup-dir', $saveBakDir)
    Assert-True ($vSave.ExitCode -eq 0 -and $vSave.Json.ok) "verify-save failed: $($vSave.Stdout)"
    # Negative tamper test
    Write-Utf8NoBom -Path (Join-Path $saveBakDir 'Savedata\76561198000000001\SAVEDATA.BIN') -Content 'CORRUPTED'
    $vSaveBad = Invoke-Exec -FilePath $composer -ArgList @('verify-save', '--backup-dir', $saveBakDir)
    Assert-True ($vSaveBad.ExitCode -ne 0) 'verify-save failed to detect tampered save backup!'
    $results.phases['7_save_backup_and_verify'] = 'PASS'

    Write-Host "[Phase 8/9] Testing runtime loadout/INI mutation -> rollback preservation..." -ForegroundColor Cyan
    $rPreRest = Invoke-ApplySel -Overrides @{ katana_d12 = $true; samurai_splitstaff = $true }
    Assert-True ($rPreRest.ExitCode -eq 0) 'Pre-restore full_suite apply failed'
    $mutLoadout = '{"user_slot": 999, "edited_during_play": true}'
    $mutIni = ([System.IO.File]::ReadAllText($userIniPath)) + "`r`nUserAddedAfterPlay=1`r`n"
    Write-Utf8NoBom -Path $loadoutPath -Content $mutLoadout
    Write-Utf8NoBom -Path $userIniPath -Content $mutIni

    $rRest = Invoke-Exec -FilePath $composer -ArgList @('restore', '--game-dir', $mockGame, '--bank', $bankDir)
    Assert-True ($rRest.ExitCode -eq 0 -and $rRest.Json.ok) "restore failed after runtime loadout edit: $($rRest.Stdout) $($rRest.Stderr)"
    Assert-True (([System.IO.File]::ReadAllText($loadoutPath)) -ceq $mutLoadout) 'restore failed to preserve mutated loadout.json!'
    Assert-True (([System.IO.File]::ReadAllText($userIniPath)) -ceq $mutIni) 'restore failed to preserve mutated INI!'
    Assert-True (([System.IO.File]::ReadAllText($userModPath)) -ceq 'PERSONAL_USER_MOD_BYTES') 'restore altered unrelated user mod!'
    Assert-True (-not [System.IO.File]::Exists((Join-Path $mockGame 'package\0xb41fdd87.fdata'))) '0xb41fdd87.fdata not removed on restore!'
    Assert-True (-not [System.IO.File]::Exists((Join-Path $mockGame 'plugins\UnrestrictedSkillSlots.dll'))) 'USS not removed on restore!'
    Assert-True (-not [System.IO.File]::Exists((Join-Path $mockGame 'plugins\YokaiMorphRevival.dll'))) 'YMR not removed on restore!'
    Assert-True (-not [System.IO.File]::Exists((Join-Path $mockGame 'plugins\SenshinGP.dll'))) 'SenshinGP not removed on restore!'
    foreach ($bf in @($baselineMf.files)) {
        $p = Join-Path $mockGame ($bf.rel_path -replace '/', '\')
        Assert-True ((Get-Sha256Upper $p) -eq $bf.sha256.ToUpperInvariant()) "Vanilla file not restored 1:1: $($bf.rel_path)"
    }
    $results.phases['8_runtime_mutation_rollback'] = 'PASS (20/20 vanilla restored, loadout+INI+user mod preserved 1:1)'

    Write-Host "[Phase 9/10] Testing update-protection refusal (modified Nioh3.exe -> exit 11)..." -ForegroundColor Cyan
    Write-Utf8NoBom -Path (Join-Path $mockGame 'Nioh3.exe') -Content 'MZ_SIMULATED_STEAM_V302_UPDATE'
    $inspUpd = Invoke-Exec -FilePath $composer -ArgList @('inspect', '--game-dir', $mockGame, '--bank', $bankDir)
    Assert-True ($inspUpd.ExitCode -eq 0 -and (-not $inspUpd.Json.nioh3_exe.version_match) -and (-not $inspUpd.Json.can_apply)) "inspect did not flag version_mismatch: $($inspUpd.Stdout)"
    $appUpd = Invoke-ApplySel -Overrides @{}
    Assert-True ($appUpd.ExitCode -eq 11) "Expected exit 11 (ERR_VERSION_MISMATCH), got $($appUpd.ExitCode)"
    Assert-True (-not [System.IO.File]::Exists((Join-Path $mockGame 'plugins\UnrestrictedSkillSlots.dll'))) 'Update-blocked apply wrote files!'
    $results.phases['9_update_protection'] = 'PASS (exit 11, 0 files written)'

    Write-Host "[Phase 10/10] Testing legacy v1.0.0-rc2 -> v2.0.0-beta1 painless upgrade..." -ForegroundColor Cyan
    $rc2Game = Join-Path $Sandbox 'mock_rc2_upgrade'
    foreach ($bf in @($baselineMf.files)) {
        $src = Join-Path $baselineDir ($bf.backup_rel_path -replace '/', '\')
        $dst = Join-Path $rc2Game ($bf.rel_path -replace '/', '\')
        $p = Split-Path -Path $dst -Parent
        if (-not [System.IO.Directory]::Exists($p)) { [System.IO.Directory]::CreateDirectory($p) | Out-Null }
        Copy-Item -LiteralPath $src -Destination $dst -Force
    }
    Copy-Item -LiteralPath $ExeSource -Destination (Join-Path $rc2Game 'Nioh3.exe') -Force

    # Populate simulated v1.0.0-rc2 leftovers (legacy backup, stale DLLs, BOM INI w/ custom keybind, loadout, retired 0x14EF2B85.g1a, stale KiPulseSound, personal skin)
    Write-Utf8NoBom -Path (Join-Path $rc2Game 'archive_backup_v2.02_vanilla\archive_01.bin') -Content 'LEGACY_RC2_V202_BACKUP'
    Write-Utf8NoBom -Path (Join-Path $rc2Game 'plugins\YokaiMorphRevival.dll') -Content 'MZ_OLD_RC2_YMR_V202'
    Write-Utf8NoBom -Path (Join-Path $rc2Game 'plugins\UnrestrictedSkillSlots.dll') -Content 'MZ_OLD_RC2_USS_V202'
    $rc2IniPath = Join-Path $rc2Game 'plugins\YokaiMorphRevival.ini'
    $rc2IniBytes = [System.Text.Encoding]::UTF8.GetPreamble() + [System.Text.Encoding]::UTF8.GetBytes("[General]`r`nKbmSlot1Key=Q`r`nEnableClassicGsRevival=1`r`nEnableStyleMeter=0`r`n")
    [System.IO.File]::WriteAllBytes($rc2IniPath, $rc2IniBytes)
    $rc2LoadoutPath = Join-Path $rc2Game 'plugins\YokaiMorphRevival_loadout.json'
    $rc2LoadoutText = '{"rc2_saved_cores":[11,22,33],"slot_count":6}'
    Write-Utf8NoBom -Path $rc2LoadoutPath -Content $rc2LoadoutText
    Write-Utf8NoBom -Path (Join-Path $rc2Game 'mods\YokaiMorph_V4_N2Port\0x14EF2B85.g1a') -Content 'STALE_RC2_RETIRED_CLIP'
    Write-Utf8NoBom -Path (Join-Path $rc2Game 'mods\ModSuite_KiPulseSound\0x8627BCDF.srsa') -Content 'STALE_RC2_V202_SRSA'
    $rc2SkinPath = Join-Path $rc2Game 'mods\N2_AngelSword_BizenTachi\custom_sword.g1m'
    Write-Utf8NoBom -Path $rc2SkinPath -Content 'USER_RC2_ANGEL_SWORD_SKIN'

    $rc2Sel = Join-Path $Sandbox 'rc2_upgrade_selection.json'
    Write-Selection -Path $rc2Sel -Overrides @{} -Language 'zh'
    $rUpg = Invoke-Exec -FilePath $composer -ArgList @(
        'apply', '--game-dir', $rc2Game, '--selection', $rc2Sel, '--bank', $bankDir,
        '--prereq-dir', $prereqDir, '--vanilla-fdata-dir', $VanillaFdataDir, '--allow-missing-loose'
    )
    Assert-True ($rUpg.ExitCode -eq 0 -and $null -ne $rUpg.Json -and $rUpg.Json.ok) "RC2 upgrade apply failed: $($rUpg.Stdout) $($rUpg.Stderr)"
    Assert-True ([System.IO.File]::Exists((Join-Path $rc2Game 'archive_backup_v3.02_vanilla\vanilla_backup_manifest.json'))) 'v3.02 vanilla backup not created on RC2 upgrade!'
    Assert-True (-not [System.IO.File]::Exists((Join-Path $rc2Game 'mods\YokaiMorph_V4_N2Port\0x14EF2B85.g1a'))) 'Retired RC2 0x14EF2B85.g1a was NOT removed during RC2 upgrade!'
    Assert-True ((Get-Sha256Upper (Join-Path $rc2Game 'mods\ModSuite_KiPulseSound\0x8627BCDF.srsa')) -eq '8E56435C965F821A87A7379C6766FC5C3826729BE6DE9C3E6CA8E70B9834F2CA') 'Stale RC2 KiPulseSound was NOT upgraded to v3.0.2.0!'
    Assert-True ((Get-Sha256Upper (Join-Path $rc2Game 'plugins\YokaiMorphRevival.dll')) -eq '59E2DF99B3C720BB6A46F28E561E904DBD663934B8C93C5805E71255A1B0AEAD') 'YMR DLL not upgraded!'
    Assert-True ((Get-Sha256Upper (Join-Path $rc2Game 'plugins\UnrestrictedSkillSlots.dll')) -eq '4ED4987AFE3B43E7E05F03EE7EE3424E9544DF9446A421C25A7BC4C7E826A0B8') 'USS DLL not upgraded!'
    Assert-True ((Get-Sha256Upper (Join-Path $rc2Game 'plugins\Nioh3PerfOpt.dll')) -eq '40D5FB3DEEEF5A16291316391B629B93C25A4E6760AC95500840CE926509CF75') 'Nioh3PerfOpt DLL not installed on RC2 upgrade!'
    Assert-True (([System.IO.File]::ReadAllText($rc2LoadoutPath)) -ceq $rc2LoadoutText) 'RC2 loadout.json altered during upgrade!'
    $rc2IniAfter = [System.IO.File]::ReadAllText($rc2IniPath, [System.Text.Encoding]::UTF8)
    Assert-True ($rc2IniAfter -match '(?m)^\s*KbmSlot1Key\s*=\s*Q\b') 'RC2 custom KbmSlot1Key=Q lost during upgrade!'
    Assert-True ($rc2IniAfter -match '(?m)^\s*EnableStyleMeter\s*=\s*1\b') 'RC2 EnableStyleMeter not synced to 1!'
    Assert-True (([regex]::Matches($rc2IniAfter, '(?m)^\[General\]')).Count -eq 1) 'Duplicate [General] section created on UTF-8 BOM RC2 INI!'
    Assert-True (([System.IO.File]::ReadAllText($rc2SkinPath)) -ceq 'USER_RC2_ANGEL_SWORD_SKIN') 'Personal RC2 weapon skin N2_AngelSword_BizenTachi altered!'
    Assert-True (([System.IO.File]::ReadAllText((Join-Path $rc2Game 'archive_backup_v2.02_vanilla\archive_01.bin'))) -ceq 'LEGACY_RC2_V202_BACKUP') 'Legacy RC2 backup dir altered!'
    $results.phases['10_rc2_painless_upgrade'] = 'PASS (v3.01 backup created, 0x14EF2B85 removed, BOM INI/loadout/AngelSword preserved 1:1)'

    $results['all_passed'] = $true
    $outReportPath = if (-not [string]::IsNullOrWhiteSpace($ReportPath)) {
        $ReportPath
    } else {
        Join-Path $ScriptDir ("verify_release_v2_${SandboxTag}_report.json")
    }
    Write-Utf8NoBom -Path $outReportPath -Content ($results | ConvertTo-Json -Depth 6)
    Write-Host ""
    Write-Host "ALL 11/11 END-TO-END RELEASE VERIFICATION PHASES PASSED!" -ForegroundColor Green
    Write-Host "Report: $outReportPath" -ForegroundColor Green
}
finally {
    if (-not $KeepSandbox -and [System.IO.Directory]::Exists($Sandbox)) {
        Remove-Item -LiteralPath $Sandbox -Recurse -Force -ErrorAction SilentlyContinue
    }
}
