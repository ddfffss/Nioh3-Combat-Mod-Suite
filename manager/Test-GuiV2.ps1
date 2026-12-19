#Requires -Version 5.1
# Automated Windows PowerShell 5.1 STA verification for Nioh3_ModSuite_v2.0.0-beta2 GUI & Core
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

if ([System.Threading.Thread]::CurrentThread.ApartmentState -ne [System.Threading.ApartmentState]::STA) {
    throw 'Test-GuiV2.ps1 must be run with powershell.exe -STA'
}

$GuiRoot = $PSScriptRoot
$CoreModule = Join-Path $GuiRoot 'scripts\Nioh3ModManagerCore.psm1'
$ManagerScript = Join-Path $GuiRoot 'scripts\Nioh3ModManager.ps1'
$XamlPath = Join-Path $GuiRoot 'scripts\MainWindow.xaml'

Import-Module $CoreModule -Force
Add-Type -AssemblyName PresentationFramework, PresentationCore, WindowsBase, System.IO.Compression, System.IO.Compression.FileSystem

$passed = 0
function Assert-True {
    param([bool]$Cond, [string]$Message)
    if (-not $Cond) { throw "ASSERTION FAILED: $Message" }
    $script:passed++
}

Write-Host '[1/9] Parsing MainWindow.xaml in real WPF STA & checking all bindings...'
$xamlText = [System.IO.File]::ReadAllText($XamlPath, [System.Text.Encoding]::UTF8)
$win = [Windows.Markup.XamlReader]::Parse($xamlText)
Assert-True ($win -is [System.Windows.Window]) 'MainWindow parsed as System.Windows.Window'

$ps1Text = [System.IO.File]::ReadAllText($ManagerScript, [System.Text.Encoding]::UTF8)
$ctrlMatches = [regex]::Matches($ps1Text, "Get-Ctrl\s+'([^']+)'")
$checkedCtrls = @{}
foreach ($m in $ctrlMatches) {
    $cname = $m.Groups[1].Value
    if (-not $checkedCtrls.ContainsKey($cname)) {
        $found = $win.FindName($cname)
        Assert-True ($null -ne $found) "WPF FindName('$cname') must exist in MainWindow.xaml"
        $checkedCtrls[$cname] = $true
    }
}
Write-Host ("  OK: Verified {0} distinct named WPF controls." -f $checkedCtrls.Count)

Write-Host '[2/9] Walking WPF LogicalTree for zh-CN & en-US live localization...'
$zh = Import-Nioh3I18n -PackageRoot $GuiRoot -Locale 'zh-CN'
$en = Import-Nioh3I18n -PackageRoot $GuiRoot -Locale 'en-US'

$i18nTagCount = 0
function Test-TreeTags {
    param([object]$Node)
    if ($null -eq $Node) { return }
    if ($Node -is [System.Windows.FrameworkElement]) {
        $tagStr = if ($null -ne $Node.Tag) { [string]$Node.Tag } else { '' }
        if ($tagStr.StartsWith('i18n:')) {
            $k = $tagStr.Substring(5)
            $vz = Get-Nioh3Text -I18n $zh -Key $k
            $ve = Get-Nioh3Text -I18n $en -Key $k
            Assert-True (-not $vz.StartsWith('[') -and -not [string]::IsNullOrWhiteSpace($vz)) "zh-CN key valid: $k"
            Assert-True (-not $ve.StartsWith('[') -and -not [string]::IsNullOrWhiteSpace($ve)) "en-US key valid: $k"
            $script:i18nTagCount++
        }
    }
    if ($Node -is [System.Windows.DependencyObject]) {
        foreach ($ch in [System.Windows.LogicalTreeHelper]::GetChildren($Node)) {
            Test-TreeTags -Node $ch
        }
    }
}
Test-TreeTags -Node $win
Assert-True ($i18nTagCount -ge 70) "Expected >= 70 localized XAML elements, got $i18nTagCount"
Write-Host ("  OK: Verified {0} i18n-tagged WPF elements in both zh-CN and en-US." -f $i18nTagCount)

Write-Host '[3/9] Verifying all 4 presets, dependency auto-enforcement & save-safety transitions...'
$pRec = Resolve-Nioh3FeatureDependencies -Features (Get-Nioh3PresetFeatures -PresetId 'recommended')
Assert-True ($pRec.Features.active_slots -eq $true) 'recommended: active_slots=true'
Assert-True ($pRec.Features.dash_skates_mode -eq 'full') 'recommended: dash_skates=full'
Assert-True ($pRec.Features.dash_tracking_mode -eq 'strong_heavy') 'recommended: dash_tracking=strong_heavy'
Assert-True ($pRec.Features.combat_iai01 -and $pRec.Features.combat_recoil2 -and $pRec.Features.combat_preinput -and $pRec.Features.combat_guard_dash) 'recommended: combat 4 bits true'
Assert-True ($pRec.Features.ki_pulse_sound -and $pRec.Features.ki_pulse_visual) 'recommended: ki pulse true'
Assert-True ($pRec.Features.human_down -eq 'v5') 'recommended: human_down=v5'
Assert-True ($pRec.Features.yokai_suite -eq $true) 'recommended: yokai_suite=true'
Assert-True ($pRec.Features.style_meter -eq $true) 'recommended: style_meter=true (default ON)'
Assert-True ($pRec.Features.perf_opt_mode -eq 'ExtremeHQ') 'recommended: perf_opt_mode=ExtremeHQ'
Assert-True ($pRec.Features.living99_observe -eq $false) 'recommended: living99_observe=false (default OFF)'
Assert-True ($pRec.Features.katana_d12 -eq $false -and $pRec.Features.samurai_splitstaff -eq $false) 'recommended: exp OFF'
Assert-True ($pRec.HasExperimentalSaveRisk -eq $false) 'recommended: zero save risk'
Assert-True ((Get-Nioh3MatchingPresetId -Features $pRec.Features) -eq 'recommended') 'preset match recommended'

$pFull = Resolve-Nioh3FeatureDependencies -Features (Get-Nioh3PresetFeatures -PresetId 'full_suite')
Assert-True ($pFull.Features.katana_d12 -and $pFull.Features.samurai_splitstaff) 'full_suite: both exp ON'
Assert-True ($pFull.HasExperimentalSaveRisk -and $pFull.ActiveSlotsLocked) 'full_suite: exp risk + active_slots locked'
Assert-True ((Get-Nioh3MatchingPresetId -Features $pFull.Features) -eq 'full_suite') 'preset match full_suite'

$pCombat = Resolve-Nioh3FeatureDependencies -Features (Get-Nioh3PresetFeatures -PresetId 'combat_only')
Assert-True ($pCombat.Features.active_slots -and -not $pCombat.Features.yokai_suite -and -not $pCombat.Features.style_meter -and $pCombat.Features.perf_opt_mode -eq 'ExtremeHQ') 'combat_only: no yokai/style, perf_opt=ExtremeHQ'
Assert-True ((Get-Nioh3MatchingPresetId -Features $pCombat.Features) -eq 'combat_only') 'preset match combat_only'

$pDash = Resolve-Nioh3FeatureDependencies -Features (Get-Nioh3PresetFeatures -PresetId 'dash_only')
Assert-True ($pDash.Features.dash_skates_mode -eq 'full' -and $pDash.Features.dash_tracking_mode -eq 'strong_heavy') 'dash_only: skates + strong_heavy'
Assert-True ($pDash.Features.perf_opt_mode -eq 'off') 'dash_only: perf_opt_mode=off'
Assert-True (-not $pDash.NeedsPluginLoader -and -not $pDash.NeedsLooseFileLoader) 'dash_only: ZERO DLL / ZERO LFL'
Assert-True ($pDash.Features.human_down -eq 'off' -and -not $pDash.Features.active_slots) 'dash_only: clean minimal'
Assert-True ((Get-Nioh3MatchingPresetId -Features $pDash.Features) -eq 'dash_only') 'preset match dash_only'

# Dependency auto-enforcement: katana_d12 or samurai_splitstaff forces active_slots=true
$depK = Resolve-Nioh3FeatureDependencies -Features @{ active_slots = $false; katana_d12 = $true; samurai_splitstaff = $false }
Assert-True ($depK.Features.active_slots -eq $true -and $depK.AutoEnforcedActiveSlots -eq $true) 'katana_d12 forces active_slots'

$depS = Resolve-Nioh3FeatureDependencies -Features @{ active_slots = $false; katana_d12 = $false; samurai_splitstaff = $true }
Assert-True ($depS.Features.active_slots -eq $true -and $depS.AutoEnforcedActiveSlots -eq $true) 'samurai_splitstaff forces active_slots'

# Experimental save-safety transition detection (both enable AND disable!)
$tSafe = Test-Nioh3ExperimentalTransition -PreviousFeatures $pRec.Features -NextFeatures $pCombat.Features
Assert-True (-not $tSafe.NeedsGuard) 'safe->safe needs no guard'
$tEn = Test-Nioh3ExperimentalTransition -PreviousFeatures $pRec.Features -NextFeatures $pFull.Features
Assert-True ($tEn.NeedsGuard -and $tEn.Enabling.Count -eq 2) 'safe->full triggers guard (enabling 2)'
$tDis = Test-Nioh3ExperimentalTransition -PreviousFeatures $pFull.Features -NextFeatures $pRec.Features
Assert-True ($tDis.NeedsGuard -and $tDis.Disabling.Count -eq 2) 'full->safe triggers guard (disabling 2)'

# Create isolated temp sandbox for steps 4..7
$tmpRoot = Join-Path ([System.IO.Path]::GetTempPath()) ('nioh3_gui_v2_test_' + [Guid]::NewGuid().ToString('N').Substring(0, 8))
[System.IO.Directory]::CreateDirectory($tmpRoot) | Out-Null
try {
    $mockGame = Join-Path $tmpRoot 'MockNioh3'
    [System.IO.Directory]::CreateDirectory((Join-Path $mockGame 'archive')) | Out-Null
    [System.IO.Directory]::CreateDirectory((Join-Path $mockGame 'plugins')) | Out-Null
    [System.IO.File]::WriteAllBytes((Join-Path $mockGame 'Nioh3.exe'), [byte[]](0x4D, 0x5A, 0x00, 0x00))

    Write-Host '[4/9] Testing comment/unknown-key-preserving INI round-trip & loadout protection...'
    $ymrIni = Join-Path $mockGame 'plugins\YokaiMorphRevival.ini'
    $ussIni = Join-Path $mockGame 'plugins\UnrestrictedSkillSlots.ini'
    $loadoutJson = Join-Path $mockGame 'plugins\YokaiMorphRevival_loadout.json'

    $origYmr = @"
; Keep this user header comment!
[General]
Enabled=1
Language=zh
; User customized slot 1 key
KbmSlot1Key=Z
MyUnknownUserSetting=keep_me_42
EnableClassicGsRevival=1

[CustomUserSection]
SpecialFlag=hello_world
"@
    $origLoadout = '{"samurai":[303,589,112],"ninja":[101,202,303]}'
    Write-Nioh3Utf8Atomic -Path $ymrIni -Content $origYmr
    Write-Nioh3Utf8Atomic -Path $loadoutJson -Content $origLoadout
    $loadoutShaBefore = Get-Nioh3FileSha256 -Path $loadoutJson

    Update-Nioh3IniFile -Path $ymrIni -Updates ([ordered]@{
        'General'  = [ordered]@{
            'Language'             = 'en'
            'YokaiMatchNativeCost' = '1'
            'SoulCoreStatScaleMax' = '4.25'
            'EnableKbmLAltRemap'   = '1'
        }
        'Features' = [ordered]@{
            'EnableYokaiMorph'      = '0'
            'EnableBurstCounter'    = '1'
            'EnableGuardianSpirit'  = '1'
            'EnableStyleMeter'      = '1'
            'EnableLiving99Observe' = '0'
        }
    })

    $updatedText = [System.IO.File]::ReadAllText($ymrIni, [System.Text.Encoding]::UTF8)
    Assert-True ($updatedText.Contains('; Keep this user header comment!')) 'header comment preserved'
    Assert-True ($updatedText.Contains('; User customized slot 1 key')) 'inline comment preserved'
    Assert-True ($updatedText.Contains('KbmSlot1Key=Z')) 'user keybind preserved'
    Assert-True ($updatedText.Contains('MyUnknownUserSetting=keep_me_42')) 'unknown key preserved'
    Assert-True ($updatedText.Contains('[CustomUserSection]') -and $updatedText.Contains('SpecialFlag=hello_world')) 'unknown section preserved'
    $parsedYmr = Read-Nioh3IniFile -Path $ymrIni
    Assert-True ((Get-Nioh3IniValue -IniData $parsedYmr -Sections @('General') -Key 'Language') -eq 'en') 'Language updated to en'
    Assert-True ((Get-Nioh3IniValue -IniData $parsedYmr -Sections @('General') -Key 'YokaiMatchNativeCost') -eq '1') 'YokaiMatchNativeCost=1'
    Assert-True ((Get-Nioh3IniValue -IniData $parsedYmr -Sections @('Features') -Key 'EnableYokaiMorph') -eq '0') '[Features] EnableYokaiMorph=0'
    Assert-True ((Get-Nioh3IniValue -IniData $parsedYmr -Sections @('Features') -Key 'EnableStyleMeter') -eq '1') '[Features] EnableStyleMeter=1'

    # Ensure loadout.json is explicitly refused & untouched
    $refusedLoadout = $false
    try {
        Update-Nioh3IniFile -Path $loadoutJson -Updates @{ 'General' = @{ 'X' = '1' } }
    }
    catch {
        $refusedLoadout = $true
    }
    Assert-True $refusedLoadout 'Update-Nioh3IniFile must refuse YokaiMorphRevival_loadout.json'
    Assert-True ((Get-Nioh3FileSha256 -Path $loadoutJson) -eq $loadoutShaBefore) 'loadout.json untouched after INI update'

    # Test Reset-Nioh3PluginInis backup + defaults + loadout untouched
    $resetRes = Reset-Nioh3PluginInis -GameDir $mockGame -Language 'en'
    Assert-True ($resetRes.BackupFiles.Count -ge 1) 'Reset creates .bak backup of previous INI'
    Assert-True ((Get-Nioh3FileSha256 -Path $loadoutJson) -eq $loadoutShaBefore) 'loadout.json untouched after Reset'
    $resetYmr = Read-Nioh3IniFile -Path $ymrIni
    Assert-True ((Get-Nioh3IniValue -IniData $resetYmr -Sections @('General') -Key 'YokaiMatchNativeCost') -eq '1') 'v2 default YokaiMatchNativeCost=1'
    Assert-True ((Get-Nioh3IniValue -IniData $resetYmr -Sections @('Features') -Key 'EnableStyleMeter') -eq '1') 'v2 default EnableStyleMeter=1'
    Assert-True ((Get-Nioh3IniValue -IniData $resetYmr -Sections @('Features') -Key 'EnableLiving99Observe') -eq '0') 'v2 default EnableLiving99Observe=0'
    $resetUss = Read-Nioh3IniFile -Path $ussIni
    Assert-True ((Get-Nioh3IniValue -IniData $resetUss -Sections @('General') -Key 'EnableSkillScroll') -eq '1') 'v2 default EnableSkillScroll=1'

    Write-Host '[5/9] Testing LooseFileLoader.dll ZIP archive import & PE64 validation...'
    # Build minimal valid x64 PE32+ header + signature markers
    $pe = New-Object byte[] 512
    $pe[0] = 0x4D; $pe[1] = 0x5A # MZ
    $pe[0x3C] = 0x80             # e_lfanew = 0x80
    $pe[0x80] = 0x50; $pe[0x81] = 0x45; $pe[0x82] = 0x00; $pe[0x83] = 0x00 # PE\0\0
    $pe[0x84] = 0x64; $pe[0x85] = 0x86 # Machine = 0x8664 (AMD64)
    $pe[0x94] = 0xF0; $pe[0x95] = 0x00 # SizeOfOptionalHeader = 240
    $pe[0x96] = 0x22; $pe[0x97] = 0x20 # Characteristics = 0x2022 (IMAGE_FILE_DLL | EXECUTABLE_IMAGE)
    $pe[0x98] = 0x0B; $pe[0x99] = 0x02 # OptionalHeader.Magic = 0x020B (PE32+)
    $sigBytes = [System.Text.Encoding]::ASCII.GetBytes('nioh3_plugin_initialize LooseFileLoader EnableAssetLoadingLog')
    [Array]::Copy($sigBytes, 0, $pe, 0x100, $sigBytes.Length)

    $zipSrc = Join-Path $tmpRoot 'LooseFileLoader_test.zip'
    $zip = [System.IO.Compression.ZipFile]::Open($zipSrc, [System.IO.Compression.ZipArchiveMode]::Create)
    try {
        $ent = $zip.CreateEntry('plugins/LooseFileLoader.dll')
        $es = $ent.Open()
        try { $es.Write($pe, 0, $pe.Length) } finally { $es.Dispose() }
    }
    finally { $zip.Dispose() }

    $imp = Import-Nioh3LooseFileLoader -GameDir $mockGame -SourcePath $zipSrc -SkipProcessCheck
    Assert-True ([System.IO.File]::Exists($imp.DllPath)) 'LooseFileLoader.dll imported'
    Assert-True ($imp.IniCreated -eq $true -and [System.IO.File]::Exists($imp.IniPath)) 'LooseFileLoader.ini created when missing'
    Assert-True ($imp.Sha256 -eq (Get-Nioh3BytesSha256 -Bytes $pe)) 'Imported DLL SHA-256 matches exact bytes'

    # Reject bad non-PE64 file
    $badDll = Join-Path $tmpRoot 'LooseFileLoader.dll'
    [System.IO.File]::WriteAllBytes($badDll, [byte[]](1, 2, 3, 4, 5, 6))
    $rejectedBad = $false
    try { Import-Nioh3LooseFileLoader -GameDir $mockGame -SourcePath $badDll -SkipProcessCheck | Out-Null } catch { $rejectedBad = $true }
    Assert-True $rejectedBad 'Invalid non-x64 LooseFileLoader.dll rejected'

    Write-Host '[6/9] Testing Headless CLI (Inspect, BackupSave, VerifySave + tamper detect, ImportPrereq)...'
    $inspectOut = & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $ManagerScript -Headless -Action Inspect -GameDir $mockGame -Lang en -JsonOutput
    Assert-True ($LASTEXITCODE -eq 0) 'Headless Inspect exited 0'
    $inspectObj = ($inspectOut -join "`n") | ConvertFrom-Json
    Assert-True ($inspectObj.ok -eq $true -and $inspectObj.locale -eq 'en-US') 'Headless Inspect EN JSON ok'
    Assert-True ($inspectObj.report.exe_match -eq $false) 'Dummy Nioh3.exe properly flagged as version mismatch (Update Protection)'
    Assert-True ($inspectObj.report.lfl_x64 -eq $true) 'Imported LooseFileLoader detected as x64 OK'

    # Save backup & verify (using isolated mock Savedata, NEVER touching real user saves)
    $mockSaveRoot = Join-Path $tmpRoot 'MockLocalAppData_NIOH3'
    $mockSaveSlot = Join-Path $mockSaveRoot 'Savedata\12345678\SAVEDATA00'
    [System.IO.Directory]::CreateDirectory($mockSaveSlot) | Out-Null
    [System.IO.File]::WriteAllText((Join-Path $mockSaveSlot 'SAVEDATA.BIN'), 'dummy-save-bytes-v301')
    $backupDest = Join-Path $tmpRoot 'SaveBackupDest'
    [System.IO.Directory]::CreateDirectory($backupDest) | Out-Null

    $bakOut = & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $ManagerScript -Headless -Action BackupSave -BackupDest $backupDest -SaveSource $mockSaveRoot -SkipProcessCheck -JsonOutput
    Assert-True ($LASTEXITCODE -eq 0) 'Headless BackupSave exited 0'
    $bakObj = ($bakOut -join "`n") | ConvertFrom-Json
    Assert-True ($bakObj.ok -eq $true -and $bakObj.file_count -eq 1) 'Headless BackupSave copied 1 file'

    $verOut = & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $ManagerScript -Headless -Action VerifySave -BackupDir $bakObj.backup_dir -JsonOutput
    Assert-True ($LASTEXITCODE -eq 0) 'Headless VerifySave exited 0'
    $verObj = ($verOut -join "`n") | ConvertFrom-Json
    Assert-True ($verObj.ok -eq $true -and $verObj.file_count -eq 1) 'Headless VerifySave verified 1 file'

    # Tamper 1 byte in backup and confirm VerifySave fails!
    $copiedSave = Join-Path $bakObj.backup_dir 'Savedata\12345678\SAVEDATA00\SAVEDATA.BIN'
    [System.IO.File]::WriteAllText($copiedSave, 'TAMPERED-save-bytes-v301')
    $tamperOut = & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $ManagerScript -Headless -Action VerifySave -BackupDir $bakObj.backup_dir -JsonOutput
    Assert-True ($LASTEXITCODE -ne 0) 'Headless VerifySave detects tampered backup file'

    Write-Host '[7/9] Testing both .bat launchers (ASCII & ZH) in headless passthrough mode...'
    $batEn = Join-Path $GuiRoot 'Nioh3ModManager.bat'
    $batEnOut = & $batEn -Headless -Action Inspect -GameDir $mockGame -Lang en -JsonOutput
    Assert-True ($LASTEXITCODE -eq 0) "Nioh3ModManager.bat exited 0 (actual=$LASTEXITCODE)"
    $batEnObj = ($batEnOut -join "`n") | ConvertFrom-Json
    Assert-True ($batEnObj.ok -eq $true -and $batEnObj.locale -eq 'en-US') 'Nioh3ModManager.bat JSON valid'

    $batZh = Join-Path $GuiRoot ((-join [char[]]@(0x4E00, 0x952E, 0x542F, 0x52A8)) + 'Mod' + (-join [char[]]@(0x7BA1, 0x7406, 0x5668)) + '.bat')
    Assert-True ([System.IO.File]::Exists($batZh)) 'Chinese batch launcher file exists'
    $batZhOut = & $batZh -Headless -Action Inspect -GameDir $mockGame -Lang zh -JsonOutput
    Assert-True ($LASTEXITCODE -eq 0) "Chinese .bat launcher exited 0 (actual=$LASTEXITCODE)"
    $batZhObj = ($batZhOut -join "`n") | ConvertFrom-Json
    Assert-True ($batZhObj.ok -eq $true -and $batZhObj.locale -eq 'zh-CN') 'Chinese .bat launcher JSON valid'

    Write-Host '[8/9] Running PowerShell AST automatic/read-only variable audit & parent GameDir detection...'
    $reservedVars = @{}
    foreach ($rv in (Get-Variable)) {
        if (($rv.Options -band [System.Management.Automation.ScopedItemOptions]::ReadOnly) -or
            ($rv.Options -band [System.Management.Automation.ScopedItemOptions]::Constant)) {
            $reservedVars[$rv.Name.ToLowerInvariant()] = $rv.Options.ToString()
        }
    }
    foreach ($autoName in @(
        'pid', 'host', 'home', 'pshome', 'shellid', 'psversiontable', 'true', 'false', 'null',
        'error', 'input', 'args', 'this', 'myinvocation', 'executioncontext', 'psscriptroot',
        'pscommandpath', 'matches', 'lastexitcode', 'foreach', 'switch', 'psitem', '_',
        'profile', 'pwd', 'stacktrace', 'ofs', 'pscmdlet', 'psboundparameters', 'sender',
        'event', 'eventargs', 'eventsubscriber', 'consolefilename'
    )) {
        if (-not $reservedVars.ContainsKey($autoName)) { $reservedVars[$autoName] = 'Automatic' }
    }

    $astCollisions = New-Object System.Collections.Generic.List[string]
    foreach ($scriptFile in @($CoreModule, $ManagerScript, $PSCommandPath)) {
        $toks = $null
        $perrs = $null
        $ast = [System.Management.Automation.Language.Parser]::ParseFile($scriptFile, [ref]$toks, [ref]$perrs)
        Assert-True ($perrs.Count -eq 0) ("AST parse errors in " + [System.IO.Path]::GetFileName($scriptFile) + ": " + $perrs.Count)
        foreach ($fe in $ast.FindAll({ param($n) $n -is [System.Management.Automation.Language.ForEachStatementAst] }, $true)) {
            $vn = $fe.Variable.VariablePath.UserPath.ToLowerInvariant()
            if ($reservedVars.ContainsKey($vn)) {
                $astCollisions.Add(([System.IO.Path]::GetFileName($scriptFile) + ':' + $fe.Extent.StartLineNumber + ' foreach $' + $vn))
            }
        }
        foreach ($asgn in $ast.FindAll({ param($n) $n -is [System.Management.Automation.Language.AssignmentStatementAst] }, $true)) {
            if ($asgn.Left -is [System.Management.Automation.Language.VariableExpressionAst]) {
                $vn = $asgn.Left.VariablePath.UserPath.ToLowerInvariant()
                if ($reservedVars.ContainsKey($vn)) {
                    $astCollisions.Add(([System.IO.Path]::GetFileName($scriptFile) + ':' + $asgn.Extent.StartLineNumber + ' assign $' + $vn))
                }
            }
        }
        foreach ($prm in $ast.FindAll({ param($n) $n -is [System.Management.Automation.Language.ParameterAst] }, $true)) {
            $vn = $prm.Name.VariablePath.UserPath.ToLowerInvariant()
            if ($reservedVars.ContainsKey($vn)) {
                $astCollisions.Add(([System.IO.Path]::GetFileName($scriptFile) + ':' + $prm.Extent.StartLineNumber + ' param $' + $vn))
            }
        }
    }
    Assert-True ($astCollisions.Count -eq 0) ('PowerShell AST reserved/automatic variable collisions found: ' + ($astCollisions -join '; '))

    # Test unzip-inside-game-dir auto-detection (e.g. <Nioh3>\Nioh3_ModSuite_v2.0.0-beta2-LocalOnly\)
    $nestedPkg = Join-Path $mockGame 'Nioh3_ModSuite_v2.0.0-beta2-LocalOnly'
    [System.IO.Directory]::CreateDirectory($nestedPkg) | Out-Null
    $detectedParent = Find-Nioh3GameDirectory -PackageRoot $nestedPkg
    Assert-True ($detectedParent -ieq $mockGame) "Find-Nioh3GameDirectory detects parent game dir when unzipped inside Nioh3 (got=$detectedParent)"

    # Test Format-Nioh3ComposerError (friendly ZH/EN guidance, NO raw JSON dump, Steam verify offer)
    $rawUnrec = 'Composer apply failed (exit 13): {"ok":false,"error_code":"ERR_UNRECOGNIZED_BASELINE","error":"Current game files do not match clean v3.0.2.0 vanilla.","mismatched_files":["archive/archive_01.bin","archive/archive_03.bin"]}'
    $fmtZh = Format-Nioh3ComposerError -ErrorMessage $rawUnrec -ExitCode 13 -I18n $zh
    Assert-True ($fmtZh.ErrorCode -eq 'ERR_UNRECOGNIZED_BASELINE') 'Format-Nioh3ComposerError extracts ERR_UNRECOGNIZED_BASELINE'
    Assert-True ($fmtZh.OfferSteamVerify -eq $true -and $fmtZh.SteamValidateUrl -eq 'steam://validate/3681010') 'ERR_UNRECOGNIZED_BASELINE offers steam://validate/3681010'
    Assert-True (-not $fmtZh.Body.Contains('{') -and $fmtZh.Body.Contains('YokaiMorphRevival_loadout.json')) 'ZH ERR_UNRECOGNIZED_BASELINE has clean guidance & no raw JSON'
    Assert-True (@($fmtZh.MismatchedFiles).Count -eq 2 -and $fmtZh.MismatchedFiles[0] -eq 'archive/archive_01.bin') 'ERR_UNRECOGNIZED_BASELINE lists mismatched files cleanly'

    $fmtEn = Format-Nioh3ComposerError -ErrorMessage $rawUnrec -ExitCode 13 -I18n $en
    Assert-True (-not $fmtEn.Body.Contains('{') -and $fmtEn.Body.Contains('Verify Game Files in Steam') -and $fmtEn.OfferSteamVerify) 'EN ERR_UNRECOGNIZED_BASELINE has clean guidance & no raw JSON'

    $fmtVer = Format-Nioh3ComposerError -ErrorMessage '{"error_code":"ERR_VERSION_MISMATCH","error":"wrong exe"}' -ExitCode 11 -I18n $en
    Assert-True ($fmtVer.ErrorCode -eq 'ERR_VERSION_MISMATCH' -and -not $fmtVer.OfferSteamVerify -and -not $fmtVer.Body.Contains('{')) 'ERR_VERSION_MISMATCH formatted cleanly'

    $fmtAct = Format-Nioh3ComposerError -ErrorMessage '{"error_code":"ERR_ACTION01_VALIDATION_FAILED","error":"u0e overflow"}' -ExitCode 20 -I18n $zh
    Assert-True ($fmtAct.ErrorCode -eq 'ERR_ACTION01_VALIDATION_FAILED' -and -not $fmtAct.Body.Contains('{')) 'ERR_ACTION01_VALIDATION_FAILED formatted cleanly'

    # Test legacy v1.0.0-rc2 detection (archive_backup_v2.02_vanilla present, archive_backup_v3.02_vanilla absent)
    $repBeforeRc2 = Get-Nioh3InspectionReport -GameDir $mockGame -PackageRoot $GuiRoot
    Assert-True ($repBeforeRc2.legacy_rc2_detected -eq $false) 'legacy_rc2_detected false without v2.02 backup dir'
    $legacyDir = Join-Path $mockGame 'archive_backup_v2.02_vanilla'
    [System.IO.Directory]::CreateDirectory($legacyDir) | Out-Null
    $repWithRc2 = Get-Nioh3InspectionReport -GameDir $mockGame -PackageRoot $GuiRoot
    Assert-True ($repWithRc2.legacy_rc2_detected -eq $true) 'legacy_rc2_detected true when archive_backup_v2.02_vanilla exists without v3.02 backup'

    Write-Host '[9/9] Running REAL end-to-end WPF GUI startup & interactive smoke test (-GuiSmokeTest)...'
    $settingsPath = Join-Path $GuiRoot 'manager_settings.json'
    $hadSettingsBefore = [System.IO.File]::Exists($settingsPath)
    $guiSmokeOut = & powershell.exe -NoProfile -ExecutionPolicy Bypass -STA -File $ManagerScript -GuiSmokeTest -GameDir $mockGame -SkipProcessCheck
    Assert-True ($LASTEXITCODE -eq 0) "Real WPF GUI -GuiSmokeTest exited 0 (actual=$LASTEXITCODE)"
    $guiSmokeObj = ($guiSmokeOut -join "`n") | ConvertFrom-Json
    Assert-True ($guiSmokeObj.ok -eq $true -and $guiSmokeObj.gui_smoke_test -eq 'passed') 'Real WPF GUI -GuiSmokeTest returned ok=true'
    Assert-True (@($guiSmokeObj.presets_checked).Count -eq 4) 'Real WPF GUI verified all 4 presets'
    Assert-True ($guiSmokeObj.tabs_checked -eq 3) 'Real WPF GUI verified all 3 tabs'
    Assert-True ($guiSmokeObj.game_dir -ieq $mockGame) 'Real WPF GUI bound GameDir textbox accurately'
    if (-not $hadSettingsBefore) {
        Assert-True (-not [System.IO.File]::Exists($settingsPath)) '-GuiSmokeTest must not leave stray manager_settings.json'
    }
}
finally {
    if ([System.IO.Directory]::Exists($tmpRoot)) {
        Remove-Item -LiteralPath $tmpRoot -Recurse -Force -ErrorAction SilentlyContinue
    }
}

Write-Host ("ALL PS5.1 WPF + GUI + HEADLESS CHECKS PASSED ({0} assertions)!" -f $passed) -ForegroundColor Green
exit 0
