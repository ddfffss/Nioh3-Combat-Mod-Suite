#Requires -Version 5.1
[CmdletBinding()]
param(
    [switch]$Headless,

    [ValidateSet('Gui', 'Inspect', 'Apply', 'Restore', 'BackupSave', 'VerifySave', 'ImportPrereq')]
    [string]$Action = 'Gui',

    [string]$GameDir = '',
    [string]$SelectionPath = '',

    [ValidateSet('', 'recommended', 'full_suite', 'combat_only', 'dash_only')]
    [string]$Preset = '',

    [ValidateSet('auto', 'zh', 'en', 'zh-CN', 'en-US')]
    [string]$Lang = 'auto',

    [string]$BackupDest = '',
    [string]$BackupDir = '',
    [string]$SaveSource = '',
    [string]$LoaderSource = '',
    [string]$ComposerPath = '',
    [string]$BankDir = '',
    [string]$PrereqDir = '',
    [string]$VanillaFdataDir = '',

    [switch]$AllowMissingLoose,
    [switch]$SkipProcessCheck,
    [switch]$JsonOutput,
    [switch]$GuiSmokeTest
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

try {
    [Console]::OutputEncoding = New-Object System.Text.UTF8Encoding($false)
}
catch {}

$PackageRoot = Split-Path -Parent $PSScriptRoot
$CoreModule = Join-Path $PSScriptRoot 'Nioh3ModManagerCore.psm1'
if (-not [System.IO.File]::Exists($CoreModule)) {
    Write-Error "Core module not found: $CoreModule"
    exit 1
}
Import-Module $CoreModule -Force

# =============================================================================
# HEADLESS CLI MODE (Zero WPF Dependency - ideal for automated verification)
# =============================================================================
if ($Headless -or ($Action -ne 'Gui')) {
    $effectiveAction = if ($Action -eq 'Gui') { 'Inspect' } else { $Action }
    $resolvedLocale = Resolve-Nioh3Locale -Lang $Lang
    $i18n = Import-Nioh3I18n -PackageRoot $PackageRoot -Locale $resolvedLocale
    $langCode = Get-Nioh3LangCode -Locale $resolvedLocale

    try {
        if (-not $JsonOutput) {
            Write-Host (Get-Nioh3Text -I18n $i18n -Key 'cli.started' -FormatArgs @($effectiveAction))
        }

        switch ($effectiveAction) {
            'Inspect' {
                $targetDir = if (-not [string]::IsNullOrWhiteSpace($GameDir)) { ConvertTo-Nioh3CleanPath -Path $GameDir } else { Find-Nioh3GameDirectory -PackageRoot $PackageRoot }
                $rep = Get-Nioh3InspectionReport -GameDir $targetDir -PackageRoot $PackageRoot -ComposerPath $ComposerPath -BankDir $BankDir
                $outObj = [ordered]@{
                    ok     = $rep.game_dir_valid
                    action = 'Inspect'
                    locale = $resolvedLocale
                    report = $rep
                }
                Write-Output ($outObj | ConvertTo-Json -Depth 8)
                if (-not $rep.game_dir_valid) { exit 2 }
                exit 0
            }
            'Apply' {
                $targetDir = if (-not [string]::IsNullOrWhiteSpace($GameDir)) { ConvertTo-Nioh3CleanPath -Path $GameDir } else { Find-Nioh3GameDirectory -PackageRoot $PackageRoot }
                if (-not (Test-Nioh3GameDirectory -GameDir $targetDir)) {
                    throw (Get-Nioh3Text -I18n $i18n -Key 'dialogs.invalid_game_dir')
                }

                $selDoc = $null
                if (-not [string]::IsNullOrWhiteSpace($SelectionPath)) {
                    $selClean = ConvertTo-Nioh3CleanPath -Path $SelectionPath
                    if (-not [System.IO.File]::Exists($selClean)) {
                        throw "Selection JSON not found: $selClean"
                    }
                    $rawSel = [System.IO.File]::ReadAllText($selClean, [System.Text.Encoding]::UTF8) | ConvertFrom-Json
                    $featInput = Get-Nioh3PropValue -Object $rawSel -Name 'features' -Default $rawSel
                    $selLang = if ($Lang -ne 'auto') { $langCode } else { [string](Get-Nioh3PropValue -Object $rawSel -Name 'language' -Default $langCode) }
                    $selDoc = New-Nioh3SelectionDocument -Features $featInput -Language $selLang
                }
                else {
                    $usePreset = if ([string]::IsNullOrWhiteSpace($Preset)) { 'recommended' } else { $Preset }
                    $feats = Get-Nioh3PresetFeatures -PresetId $usePreset
                    $selDoc = New-Nioh3SelectionDocument -Features $feats -Language $langCode
                }

                # Optional auto-import from explicit LoaderSource or drop folder if LooseFileLoader needed & missing
                $depInfo = Resolve-Nioh3FeatureDependencies -Features $selDoc.features
                $lflDest = [System.IO.Path]::Combine($targetDir, 'plugins\LooseFileLoader.dll')
                if ($depInfo.NeedsLooseFileLoader -and -not [System.IO.File]::Exists($lflDest)) {
                    $dropSrc = Find-Nioh3DropFolderLooseSource -PackageRoot $PackageRoot -ExplicitPath $LoaderSource
                    if (-not [string]::IsNullOrEmpty($dropSrc)) {
                        [void](Import-Nioh3LooseFileLoader -GameDir $targetDir -SourcePath $dropSrc -SkipProcessCheck:$SkipProcessCheck)
                    }
                }

                $res = Invoke-Nioh3ApplySelection `
                    -GameDir $targetDir `
                    -SelectionDoc $selDoc `
                    -PackageRoot $PackageRoot `
                    -ComposerPath $ComposerPath `
                    -BankDir $BankDir `
                    -PrereqDir $PrereqDir `
                    -VanillaFdataDir $VanillaFdataDir `
                    -AllowMissingLoose:$AllowMissingLoose `
                    -SkipProcessCheck:$SkipProcessCheck

                $outObj = [ordered]@{
                    ok        = $true
                    action    = 'Apply'
                    locale    = $resolvedLocale
                    selection = $selDoc
                    composer  = $(if ($null -ne $res.Json) { $res.Json } else { $res.Stdout })
                }
                Write-Output ($outObj | ConvertTo-Json -Depth 8)
                exit 0
            }
            'Restore' {
                $targetDir = if (-not [string]::IsNullOrWhiteSpace($GameDir)) { ConvertTo-Nioh3CleanPath -Path $GameDir } else { Find-Nioh3GameDirectory -PackageRoot $PackageRoot }
                if (-not (Test-Nioh3GameDirectory -GameDir $targetDir)) {
                    throw (Get-Nioh3Text -I18n $i18n -Key 'dialogs.invalid_game_dir')
                }
                $res = Invoke-Nioh3RestoreVanilla `
                    -GameDir $targetDir `
                    -PackageRoot $PackageRoot `
                    -ComposerPath $ComposerPath `
                    -BankDir $BankDir `
                    -SkipProcessCheck:$SkipProcessCheck
                $outObj = [ordered]@{
                    ok       = $true
                    action   = 'Restore'
                    locale   = $resolvedLocale
                    composer = $(if ($null -ne $res.Json) { $res.Json } else { $res.Stdout })
                }
                Write-Output ($outObj | ConvertTo-Json -Depth 8)
                exit 0
            }
            'BackupSave' {
                if ([string]::IsNullOrWhiteSpace($BackupDest)) {
                    throw '-BackupDest is required for -Action BackupSave.'
                }
                $res = Invoke-Nioh3SaveBackup `
                    -DestinationDir $BackupDest `
                    -PackageRoot $PackageRoot `
                    -ComposerPath $ComposerPath `
                    -SaveRootOverride $SaveSource `
                    -SkipProcessCheck:$SkipProcessCheck
                $outObj = [ordered]@{
                    ok         = $true
                    action     = 'BackupSave'
                    locale     = $resolvedLocale
                    backup_dir = $res.BackupDir
                    file_count = $res.FileCount
                    source     = $res.Source
                }
                Write-Output ($outObj | ConvertTo-Json -Depth 6)
                exit 0
            }
            'VerifySave' {
                if ([string]::IsNullOrWhiteSpace($BackupDir)) {
                    throw '-BackupDir is required for -Action VerifySave.'
                }
                $res = Invoke-Nioh3SaveVerify -BackupDir $BackupDir -PackageRoot $PackageRoot -ComposerPath $ComposerPath
                $outObj = [ordered]@{
                    ok         = $res.Verified
                    action     = 'VerifySave'
                    locale     = $resolvedLocale
                    file_count = $res.FileCount
                    source     = $res.Source
                }
                Write-Output ($outObj | ConvertTo-Json -Depth 6)
                exit 0
            }
            'ImportPrereq' {
                $targetDir = if (-not [string]::IsNullOrWhiteSpace($GameDir)) { ConvertTo-Nioh3CleanPath -Path $GameDir } else { Find-Nioh3GameDirectory -PackageRoot $PackageRoot }
                if (-not (Test-Nioh3GameDirectory -GameDir $targetDir)) {
                    throw (Get-Nioh3Text -I18n $i18n -Key 'dialogs.invalid_game_dir')
                }
                $src = Find-Nioh3DropFolderLooseSource -PackageRoot $PackageRoot -ExplicitPath $LoaderSource
                if ([string]::IsNullOrEmpty($src)) {
                    throw 'No LooseFileLoader archive or DLL found.'
                }
                $res = Import-Nioh3LooseFileLoader -GameDir $targetDir -SourcePath $src -SkipProcessCheck:$SkipProcessCheck
                $outObj = [ordered]@{
                    ok          = $true
                    action      = 'ImportPrereq'
                    locale      = $resolvedLocale
                    dll_path    = $res.DllPath
                    ini_path    = $res.IniPath
                    ini_created = $res.IniCreated
                    sha256      = $res.Sha256
                }
                Write-Output ($outObj | ConvertTo-Json -Depth 6)
                exit 0
            }
        }
    }
    catch {
        $errObj = [ordered]@{
            ok     = $false
            action = $effectiveAction
            error  = $_.Exception.Message
        }
        Write-Output ($errObj | ConvertTo-Json -Depth 4)
        exit 1
    }
}

# =============================================================================
# NATIVE WPF DESKTOP GUI MODE (Windows PowerShell 5.1 -STA)
# =============================================================================

function Show-Nioh3FatalGuiError {
    param([string]$Message)
    if ($GuiSmokeTest) {
        [Console]::Error.WriteLine($Message)
        return
    }
    try {
        Add-Type -AssemblyName System.Windows.Forms -ErrorAction Stop
        [System.Windows.Forms.MessageBox]::Show(
            $Message,
            'Nioh 3 Mod Manager - Startup Error',
            [System.Windows.Forms.MessageBoxButtons]::OK,
            [System.Windows.Forms.MessageBoxIcon]::Error
        ) | Out-Null
        return
    }
    catch {}
    try {
        $ws = New-Object -ComObject WScript.Shell
        [void]$ws.Popup($Message, 0, 'Nioh 3 Mod Manager - Startup Error', 16)
    }
    catch {
        Write-Error $Message
    }
}

try {
if ([System.Threading.Thread]::CurrentThread.ApartmentState -ne [System.Threading.ApartmentState]::STA) {
    $relaunchArgs = @(
        '-NoProfile', '-ExecutionPolicy', 'Bypass', '-STA', '-WindowStyle', 'Hidden',
        '-File', $PSCommandPath
    )
    if (-not [string]::IsNullOrWhiteSpace($GameDir)) { $relaunchArgs += @('-GameDir', $GameDir) }
    if ($Lang -ne 'auto') { $relaunchArgs += @('-Lang', $Lang) }
    Start-Process -FilePath 'powershell.exe' -ArgumentList $relaunchArgs
    exit 0
}

Add-Type -AssemblyName PresentationFramework, PresentationCore, WindowsBase, System.Windows.Forms

$xamlPath = Join-Path $PSScriptRoot 'MainWindow.xaml'
if (-not [System.IO.File]::Exists($xamlPath)) {
    [System.Windows.MessageBox]::Show("Missing UI layout file: $xamlPath", 'Nioh 3 Mod Manager', 'OK', 'Error') | Out-Null
    exit 1
}

$xamlText = [System.IO.File]::ReadAllText($xamlPath, [System.Text.Encoding]::UTF8)
$window = [Windows.Markup.XamlReader]::Parse($xamlText)

# Helper to lookup named controls cleanly
$script:Controls = @{}
function Get-Ctrl {
    param([string]$Name)
    if (-not $script:Controls.ContainsKey($Name)) {
        $script:Controls[$Name] = $window.FindName($Name)
    }
    return $script:Controls[$Name]
}

# Load persisted settings & determine startup locale
$script:Settings = Get-Nioh3ManagerSettings -PackageRoot $PackageRoot
$initialLang = if ($Lang -ne 'auto') {
    Resolve-Nioh3Locale -Lang $Lang
}
elseif (-not [string]::IsNullOrWhiteSpace([string]$script:Settings.language)) {
    Resolve-Nioh3Locale -Lang ([string]$script:Settings.language)
}
else {
    Get-Nioh3DefaultLocale
}

$script:CurrentLocale = $initialLang
$script:I18n = Import-Nioh3I18n -PackageRoot $PackageRoot -Locale $script:CurrentLocale
$script:CurrentInspectorFeature = ''
$script:LastInspectReport = $null
$script:InstalledFeaturesSnapshot = $null
$script:SuppressFeatureEvents = $false
$script:ConfirmedExpSignature = ''
$script:LoggedLegacyRc2Hint = $false

function T {
    param([string]$Key, [object[]]$Fmt = @())
    return (Get-Nioh3Text -I18n $script:I18n -Key $Key -FormatArgs $Fmt)
}

function Add-ActivityLog {
    param([string]$Message)
    $stamp = Get-Date -Format 'HH:mm:ss'
    $tb = Get-Ctrl 'txtActivityLog'
    $line = "[$stamp] $Message"
    if ([string]::IsNullOrEmpty($tb.Text)) {
        $tb.Text = $line
    }
    else {
        $tb.AppendText("`r`n" + $line)
    }
    $tb.ScrollToEnd()
}

function Set-PillStyle {
    param(
        [System.Windows.Controls.Border]$Border,
        [System.Windows.Controls.TextBlock]$TextBlock,
        [ValidateSet('green', 'amber', 'red', 'blue')]
        [string]$Kind,
        [string]$Text
    )
    $bgKey = switch ($Kind) { 'green' { 'GreenBg' }; 'amber' { 'AmberBg' }; 'red' { 'RedBg' }; 'blue' { 'BlueBg' } }
    $bdKey = switch ($Kind) { 'green' { 'GreenBorder' }; 'amber' { 'AmberBorder' }; 'red' { 'RedBorder' }; 'blue' { 'BlueBorder' } }
    $fgKey = switch ($Kind) { 'green' { 'GreenText' }; 'amber' { 'AmberText' }; 'red' { 'RedText' }; 'blue' { 'BlueText' } }
    $Border.Background = $window.Resources[$bgKey]
    $Border.BorderBrush = $window.Resources[$bdKey]
    $TextBlock.Foreground = $window.Resources[$fgKey]
    $TextBlock.Text = $Text
}

function Get-ComboSelectedTag {
    param([System.Windows.Controls.ComboBox]$Combo, [string]$Fallback)
    if ($null -ne $Combo.SelectedItem -and $null -ne $Combo.SelectedItem.Tag) {
        return [string]$Combo.SelectedItem.Tag
    }
    return $Fallback
}

function Set-ComboByTag {
    param([System.Windows.Controls.ComboBox]$Combo, [string]$TagValue)
    foreach ($item in $Combo.Items) {
        if ([string]$item.Tag -ieq $TagValue) {
            $Combo.SelectedItem = $item
            return
        }
    }
    if ($Combo.Items.Count -gt 0) { $Combo.SelectedIndex = 0 }
}

function Get-CurrentUiFeatures {
    return [ordered]@{
        active_slots       = [bool](Get-Ctrl 'chkActiveSlots').IsChecked
        dash_skates_mode   = Get-ComboSelectedTag -Combo (Get-Ctrl 'cmbDashSkates') -Fallback 'full'
        dash_tracking_mode = Get-ComboSelectedTag -Combo (Get-Ctrl 'cmbDashTracking') -Fallback 'strong_heavy'
        combat_iai01       = [bool](Get-Ctrl 'chkCombatIai01').IsChecked
        combat_recoil2     = [bool](Get-Ctrl 'chkCombatRecoil2').IsChecked
        combat_preinput    = [bool](Get-Ctrl 'chkCombatPreinput').IsChecked
        combat_guard_dash  = [bool](Get-Ctrl 'chkCombatGuardDash').IsChecked
        ki_pulse_sound     = [bool](Get-Ctrl 'chkKiPulseSound').IsChecked
        ki_pulse_visual    = [bool](Get-Ctrl 'chkKiPulseVisual').IsChecked
        human_down         = Get-ComboSelectedTag -Combo (Get-Ctrl 'cmbHumanDown') -Fallback 'v5'
        yokai_suite        = [bool](Get-Ctrl 'chkYokaiSuite').IsChecked
        style_meter        = [bool](Get-Ctrl 'chkStyleMeter').IsChecked
        living99_observe   = [bool](Get-Ctrl 'chkLiving99Observe').IsChecked
        katana_d12         = [bool](Get-Ctrl 'chkKatanaD12').IsChecked
        samurai_splitstaff = [bool](Get-Ctrl 'chkSamuraiSplitstaff').IsChecked
        perf_opt_mode      = Get-ComboSelectedTag -Combo (Get-Ctrl 'cmbPerfOpt') -Fallback 'ExtremeHQ'
    }
}

function Update-CombatMasterCheckbox {
    $vals = @(
        [bool](Get-Ctrl 'chkCombatIai01').IsChecked,
        [bool](Get-Ctrl 'chkCombatRecoil2').IsChecked,
        [bool](Get-Ctrl 'chkCombatPreinput').IsChecked,
        [bool](Get-Ctrl 'chkCombatGuardDash').IsChecked,
        [bool](Get-Ctrl 'chkKiPulseSound').IsChecked,
        [bool](Get-Ctrl 'chkKiPulseVisual').IsChecked
    )
    $onCount = @($vals | Where-Object { $_ }).Count
    $prev = $script:SuppressFeatureEvents
    $script:SuppressFeatureEvents = $true
    try {
        if ($onCount -eq $vals.Count) {
            (Get-Ctrl 'chkCombatMaster').IsChecked = $true
        }
        elseif ($onCount -eq 0) {
            (Get-Ctrl 'chkCombatMaster').IsChecked = $false
        }
        else {
            (Get-Ctrl 'chkCombatMaster').IsChecked = $null
        }
    }
    finally {
        $script:SuppressFeatureEvents = $prev
    }
}

function Update-LiveSelectionSummary {
    $rawFeats = Get-CurrentUiFeatures
    $dep = Resolve-Nioh3FeatureDependencies -Features $rawFeats

    $prev = $script:SuppressFeatureEvents
    $script:SuppressFeatureEvents = $true
    try {
        if ($dep.ActiveSlotsLocked) {
            (Get-Ctrl 'chkActiveSlots').IsChecked = $true
            (Get-Ctrl 'chkActiveSlots').IsEnabled = $false
            (Get-Ctrl 'txtActiveSlotsLockBadge').Visibility = 'Visible'
            (Get-Ctrl 'txtSummaryDepNotice').Visibility = 'Visible'
        }
        else {
            (Get-Ctrl 'chkActiveSlots').IsEnabled = $true
            (Get-Ctrl 'txtActiveSlotsLockBadge').Visibility = 'Collapsed'
            (Get-Ctrl 'txtSummaryDepNotice').Visibility = 'Collapsed'
        }

        $dashOff = ($dep.Features['dash_skates_mode'] -eq 'off')
        (Get-Ctrl 'cmbDashTracking').IsEnabled = (-not $dashOff)
    }
    finally {
        $script:SuppressFeatureEvents = $prev
    }

    (Get-Ctrl 'txtSummaryDll').Text = if ($dep.NeedsPluginLoader) { T 'inspector.summary_dll_yes' } else { T 'inspector.summary_dll_no' }
    (Get-Ctrl 'txtSummaryLfl').Text = if ($dep.NeedsLooseFileLoader) { T 'inspector.summary_lfl_yes' } else { T 'inspector.summary_lfl_no' }
    $txtSave = Get-Ctrl 'txtSummarySave'
    if ($dep.HasExperimentalSaveRisk) {
        $txtSave.Text = T 'inspector.summary_save_exp'
        $txtSave.Foreground = $window.Resources['AmberText']
    }
    else {
        $txtSave.Text = T 'inspector.summary_save_safe'
        $txtSave.Foreground = $window.Resources['GreenText']
    }

    # Highlight matching preset button border
    $matched = Get-Nioh3MatchingPresetId -Features $dep.Features
    $presetButtons = @{
        recommended = (Get-Ctrl 'btnPresetRecommended')
        full_suite  = (Get-Ctrl 'btnPresetFullSuite')
        combat_only = (Get-Ctrl 'btnPresetCombatOnly')
        dash_only   = (Get-Ctrl 'btnPresetDashOnly')
    }
    foreach ($presetId in @($presetButtons.Keys)) {
        $btn = $presetButtons[$presetId]
        if ($presetId -eq $matched) {
            $btn.BorderBrush = $window.Resources['GoldBrush']
            $btn.Background = $window.Resources['GoldSubtleBg']
        }
        else {
            $btn.BorderBrush = $window.Resources['BorderSubtle']
            $btn.Background = $window.Resources['BgCard']
        }
    }
}

function Set-UiFeatures {
    param([object]$Features)
    $dep = Resolve-Nioh3FeatureDependencies -Features $Features
    $f = $dep.Features
    $prev = $script:SuppressFeatureEvents
    $script:SuppressFeatureEvents = $true
    try {
        (Get-Ctrl 'chkActiveSlots').IsChecked       = [bool]$f['active_slots']
        Set-ComboByTag -Combo (Get-Ctrl 'cmbDashSkates') -TagValue ([string]$f['dash_skates_mode'])
        Set-ComboByTag -Combo (Get-Ctrl 'cmbDashTracking') -TagValue ([string]$f['dash_tracking_mode'])
        (Get-Ctrl 'chkCombatIai01').IsChecked       = [bool]$f['combat_iai01']
        (Get-Ctrl 'chkCombatRecoil2').IsChecked     = [bool]$f['combat_recoil2']
        (Get-Ctrl 'chkCombatPreinput').IsChecked    = [bool]$f['combat_preinput']
        (Get-Ctrl 'chkCombatGuardDash').IsChecked   = [bool]$f['combat_guard_dash']
        (Get-Ctrl 'chkKiPulseSound').IsChecked      = [bool]$f['ki_pulse_sound']
        (Get-Ctrl 'chkKiPulseVisual').IsChecked     = [bool]$f['ki_pulse_visual']
        Set-ComboByTag -Combo (Get-Ctrl 'cmbHumanDown') -TagValue ([string]$f['human_down'])
        (Get-Ctrl 'chkYokaiSuite').IsChecked        = [bool]$f['yokai_suite']
        (Get-Ctrl 'chkStyleMeter').IsChecked        = [bool]$f['style_meter']
        (Get-Ctrl 'chkLiving99Observe').IsChecked   = [bool]$f['living99_observe']
        (Get-Ctrl 'chkKatanaD12').IsChecked         = [bool]$f['katana_d12']
        (Get-Ctrl 'chkSamuraiSplitstaff').IsChecked = [bool]$f['samurai_splitstaff']
        Set-ComboByTag -Combo (Get-Ctrl 'cmbPerfOpt') -TagValue ([string]$f['perf_opt_mode'])
    }
    finally {
        $script:SuppressFeatureEvents = $prev
    }
    Update-CombatMasterCheckbox
    Update-LiveSelectionSummary
}

function Show-FeatureInspector {
    param([string]$FeatureKey)
    $script:CurrentInspectorFeature = $FeatureKey
    if ([string]::IsNullOrEmpty($FeatureKey)) {
        (Get-Ctrl 'txtInspTitle').Text = T 'inspector.default_title'
        (Get-Ctrl 'txtInspDesc').Text = T 'inspector.default_desc'
        (Get-Ctrl 'pnlInspDetails').Visibility = 'Collapsed'
        return
    }
    (Get-Ctrl 'txtInspTitle').Text = T ("features.$FeatureKey.title")
    (Get-Ctrl 'txtInspDesc').Text = T ("features.$FeatureKey.desc")
    (Get-Ctrl 'txtInspControls').Text = T ("features.$FeatureKey.controls")
    (Get-Ctrl 'txtInspDeps').Text = T ("features.$FeatureKey.deps")
    (Get-Ctrl 'txtInspSafety').Text = T ("features.$FeatureKey.safety")
    (Get-Ctrl 'pnlInspDetails').Visibility = 'Visible'

    $bdSafety = Get-Ctrl 'bdInspSafety'
    if ($FeatureKey -in @('katana_d12', 'samurai_splitstaff')) {
        $bdSafety.Background = $window.Resources['AmberBg']
        $bdSafety.BorderBrush = $window.Resources['AmberBorder']
    }
    else {
        $bdSafety.Background = $window.Resources['BgCardInner']
        $bdSafety.BorderBrush = $window.Resources['BorderSubtle']
    }
}

# -----------------------------------------------------------------------------
# Save-Safety Guard Modal (Dark WPF Dialog with Embedded Backup Saves Now!)
# -----------------------------------------------------------------------------

function Invoke-SaveBackupDialogFlow {
    param([System.Windows.Window]$OwnerWindow)
    $fbd = New-Object System.Windows.Forms.FolderBrowserDialog
    $fbd.Description = T 'dialogs.browse_backup_dest_title'
    if (-not [string]::IsNullOrWhiteSpace([string]$script:Settings.last_save_backup_dest) -and
        [System.IO.Directory]::Exists([string]$script:Settings.last_save_backup_dest)) {
        $fbd.SelectedPath = [string]$script:Settings.last_save_backup_dest
    }
    if ($fbd.ShowDialog() -ne [System.Windows.Forms.DialogResult]::OK) {
        return $null
    }
    $dest = $fbd.SelectedPath
    $script:Settings.last_save_backup_dest = $dest
    Save-Nioh3ManagerSettings -PackageRoot $PackageRoot -Settings $script:Settings | Out-Null
    $res = Invoke-Nioh3SaveBackup -DestinationDir $dest -PackageRoot $PackageRoot -ComposerPath $ComposerPath -SkipProcessCheck:$SkipProcessCheck
    Add-ActivityLog (T 'tools.save_backup_ok' @($res.BackupDir, $res.FileCount))
    return $res
}

function Show-Nioh3SaveSafetyModal {
    param(
        [string]$Mode, # 'enabling' or 'disabling'
        [string[]]$AffectedFeatureKeys
    )
    $names = @($AffectedFeatureKeys | ForEach-Object { T ("features.$_.title") }) -join ', '
    $leadText = if ($Mode -eq 'disabling') {
        T 'modals.save_safety.disabling_msg' @($names)
    }
    else {
        T 'modals.save_safety.enabling_msg' @($names)
    }

    $dlg = New-Object System.Windows.Window
    $dlg.Owner = $window
    $dlg.WindowStartupLocation = 'CenterOwner'
    $dlg.ResizeMode = 'NoResize'
    $dlg.SizeToContent = 'Height'
    $dlg.Width = 560
    $dlg.Title = T 'modals.save_safety.title'
    $dlg.Background = $window.Resources['BgDeep']
    $dlg.Foreground = $window.Resources['TextPrimary']
    $dlg.FontFamily = $window.FontFamily
    $dlg.FontSize = 13

    $root = New-Object System.Windows.Controls.StackPanel
    $root.Margin = '18,16,18,16'

    $hdrBorder = New-Object System.Windows.Controls.Border
    $hdrBorder.Background = $window.Resources['AmberBg']
    $hdrBorder.BorderBrush = $window.Resources['AmberBorder']
    $hdrBorder.BorderThickness = '1'
    $hdrBorder.CornerRadius = '7'
    $hdrBorder.Padding = '12,10'
    $hdrBorder.Margin = '0,0,0,12'

    $hdrStack = New-Object System.Windows.Controls.StackPanel
    $tbTitle = New-Object System.Windows.Controls.TextBlock
    $tbTitle.Text = T 'modals.save_safety.title'
    $tbTitle.FontSize = 15.5
    $tbTitle.FontWeight = 'Bold'
    $tbTitle.Foreground = $window.Resources['AmberText']
    $hdrStack.Children.Add($tbTitle) | Out-Null

    $tbSub = New-Object System.Windows.Controls.TextBlock
    $tbSub.Text = T 'modals.save_safety.subtitle'
    $tbSub.FontSize = 12
    $tbSub.Foreground = $window.Resources['TextPrimary']
    $tbSub.TextWrapping = 'Wrap'
    $tbSub.Margin = '0,3,0,0'
    $hdrStack.Children.Add($tbSub) | Out-Null
    $hdrBorder.Child = $hdrStack
    $root.Children.Add($hdrBorder) | Out-Null

    $tbLead = New-Object System.Windows.Controls.TextBlock
    $tbLead.Text = $leadText
    $tbLead.TextWrapping = 'Wrap'
    $tbLead.Margin = '0,0,0,10'
    $root.Children.Add($tbLead) | Out-Null

    foreach ($bk in @('bullet_1', 'bullet_2', 'bullet_3', 'bullet_4')) {
        $tbB = New-Object System.Windows.Controls.TextBlock
        $tbB.Text = '* ' + (T ("modals.save_safety.$bk"))
        $tbB.TextWrapping = 'Wrap'
        $tbB.Foreground = $window.Resources['TextSecondary']
        $tbB.FontSize = 12
        $tbB.Margin = '4,0,0,5'
        $root.Children.Add($tbB) | Out-Null
    }

    $tbBackupFeedback = New-Object System.Windows.Controls.TextBlock
    $tbBackupFeedback.Text = ''
    $tbBackupFeedback.TextWrapping = 'Wrap'
    $tbBackupFeedback.FontSize = 12
    $tbBackupFeedback.FontWeight = 'SemiBold'
    $tbBackupFeedback.Margin = '0,8,0,10'
    $root.Children.Add($tbBackupFeedback) | Out-Null

    $btnBar = New-Object System.Windows.Controls.DockPanel
    $btnBar.Margin = '0,6,0,0'

    $btnBackup = New-Object System.Windows.Controls.Button
    $btnBackup.Content = T 'modals.save_safety.btn_backup_now'
    $btnBackup.Style = $window.Resources['PrimaryButtonStyle']
    $btnBackup.Padding = '14,8'
    [System.Windows.Controls.DockPanel]::SetDock($btnBackup, 'Left')
    $btnBackup.Add_Click({
        try {
            $bRes = Invoke-SaveBackupDialogFlow -OwnerWindow $dlg
            if ($null -ne $bRes) {
                $tbBackupFeedback.Foreground = $window.Resources['GreenText']
                $tbBackupFeedback.Text = T 'modals.save_safety.backup_done_fmt' @($bRes.BackupDir, $bRes.FileCount)
            }
        }
        catch {
            $tbBackupFeedback.Foreground = $window.Resources['RedText']
            $tbBackupFeedback.Text = T 'modals.save_safety.backup_failed_fmt' @($_.Exception.Message)
        }
    })
    $btnBar.Children.Add($btnBackup) | Out-Null

    $rightStack = New-Object System.Windows.Controls.StackPanel
    $rightStack.Orientation = 'Horizontal'
    $rightStack.HorizontalAlignment = 'Right'

    $btnCancel = New-Object System.Windows.Controls.Button
    $btnCancel.Content = T 'modals.save_safety.btn_cancel'
    $btnCancel.Style = $window.Resources['SecondaryButtonStyle']
    $btnCancel.Margin = '0,0,8,0'
    $btnCancel.Add_Click({ $dlg.DialogResult = $false; $dlg.Close() })
    $rightStack.Children.Add($btnCancel) | Out-Null

    $btnProceed = New-Object System.Windows.Controls.Button
    $btnProceed.Content = T 'modals.save_safety.btn_proceed'
    $btnProceed.Style = $window.Resources['DangerButtonStyle']
    $btnProceed.Add_Click({ $dlg.DialogResult = $true; $dlg.Close() })
    $rightStack.Children.Add($btnProceed) | Out-Null

    $btnBar.Children.Add($rightStack) | Out-Null
    $root.Children.Add($btnBar) | Out-Null
    $dlg.Content = $root

    return [bool]($dlg.ShowDialog())
}

function Show-Nioh3ComposerErrorDialog {
    param([Parameter(Mandatory = $true)][System.Exception]$Exception)
    $cJson = if ($null -ne $Exception.Data -and $Exception.Data.Contains('ComposerJson')) { $Exception.Data['ComposerJson'] } else { $null }
    $cExit = if ($null -ne $Exception.Data -and $Exception.Data.Contains('ComposerExitCode')) { [int]$Exception.Data['ComposerExitCode'] } else { 0 }
    $fmt = Format-Nioh3ComposerError -ErrorMessage $Exception.Message -ComposerJson $cJson -ExitCode $cExit -I18n $script:I18n

    $dlg = New-Object System.Windows.Window
    $dlg.Owner = $window
    $dlg.WindowStartupLocation = 'CenterOwner'
    $dlg.ResizeMode = 'NoResize'
    $dlg.SizeToContent = 'Height'
    $dlg.Width = 560
    $dlg.Title = $fmt.Title
    $dlg.Background = $window.Resources['BgDeep']
    $dlg.Foreground = $window.Resources['TextPrimary']
    $dlg.FontFamily = $window.FontFamily
    $dlg.FontSize = 13

    $root = New-Object System.Windows.Controls.StackPanel
    $root.Margin = '18,16,18,16'

    $hdr = New-Object System.Windows.Controls.Border
    $hdr.Background = if ($fmt.OfferSteamVerify) { $window.Resources['AmberBg'] } else { $window.Resources['RedBg'] }
    $hdr.BorderBrush = if ($fmt.OfferSteamVerify) { $window.Resources['AmberBorder'] } else { $window.Resources['RedBorder'] }
    $hdr.BorderThickness = '1'
    $hdr.CornerRadius = '7'
    $hdr.Padding = '12,9'
    $hdr.Margin = '0,0,0,12'

    $tbTitle = New-Object System.Windows.Controls.TextBlock
    $tbTitle.Text = if ([string]::IsNullOrEmpty($fmt.ErrorCode)) { $fmt.Title } else { $fmt.Title + ' (' + $fmt.ErrorCode + ')' }
    $tbTitle.FontSize = 15
    $tbTitle.FontWeight = 'Bold'
    $tbTitle.Foreground = if ($fmt.OfferSteamVerify) { $window.Resources['AmberText'] } else { $window.Resources['RedText'] }
    $hdr.Child = $tbTitle
    $root.Children.Add($hdr) | Out-Null

    $tbBody = New-Object System.Windows.Controls.TextBlock
    $tbBody.Text = $fmt.Body
    $tbBody.TextWrapping = 'Wrap'
    $tbBody.LineHeight = 20
    $tbBody.Margin = '0,0,0,10'
    $root.Children.Add($tbBody) | Out-Null

    if (@($fmt.MismatchedFiles).Count -gt 0) {
        $tbListHead = New-Object System.Windows.Controls.TextBlock
        $tbListHead.Text = T 'modals.composer_errors.mismatched_heading'
        $tbListHead.Foreground = $window.Resources['AmberText']
        $tbListHead.FontSize = 12
        $tbListHead.FontWeight = 'SemiBold'
        $tbListHead.Margin = '0,0,0,5'
        $root.Children.Add($tbListHead) | Out-Null

        $listBox = New-Object System.Windows.Controls.TextBox
        $listBox.Text = (@($fmt.MismatchedFiles) -join "`r`n")
        $listBox.IsReadOnly = $true
        $listBox.MaxHeight = 140
        $listBox.VerticalScrollBarVisibility = 'Auto'
        $listBox.Background = $window.Resources['BgInput']
        $listBox.Foreground = $window.Resources['TextSecondary']
        $listBox.BorderBrush = $window.Resources['BorderSubtle']
        $listBox.BorderThickness = '1'
        $listBox.FontFamily = New-Object System.Windows.Media.FontFamily 'Consolas, Microsoft YaHei UI'
        $listBox.FontSize = 11.5
        $listBox.Padding = '8,6'
        $listBox.Margin = '0,0,0,12'
        $root.Children.Add($listBox) | Out-Null
    }

    $btnBar = New-Object System.Windows.Controls.DockPanel
    $btnBar.Margin = '0,4,0,0'

    if ($fmt.OfferSteamVerify) {
        $btnSteam = New-Object System.Windows.Controls.Button
        $btnSteam.Content = T 'modals.composer_errors.btn_verify_steam'
        $btnSteam.Style = $window.Resources['PrimaryButtonStyle']
        $btnSteam.Padding = '14,8'
        [System.Windows.Controls.DockPanel]::SetDock($btnSteam, 'Left')
        $validateUrl = $fmt.SteamValidateUrl
        $btnSteam.Add_Click({
            try {
                Start-Process $validateUrl
                Add-ActivityLog (T 'tools.diag_steam_verify_launched')
            }
            catch {}
            $dlg.Close()
        }.GetNewClosure())
        $btnBar.Children.Add($btnSteam) | Out-Null
    }

    $btnClose = New-Object System.Windows.Controls.Button
    $btnClose.Content = T 'modals.composer_errors.btn_close'
    $btnClose.Style = $window.Resources['SecondaryButtonStyle']
    $btnClose.HorizontalAlignment = 'Right'
    $btnClose.MinWidth = 90
    $btnClose.Add_Click({ $dlg.Close() })
    $btnBar.Children.Add($btnClose) | Out-Null

    $root.Children.Add($btnBar) | Out-Null
    $dlg.Content = $root
    [void]$dlg.ShowDialog()
    return $fmt
}

# -----------------------------------------------------------------------------
# Tuning Tab Load / Save Helpers (1:1 with ini_schema.json!)
# -----------------------------------------------------------------------------

function ConvertTo-Nioh3IniBool {
    param([string]$Value, [bool]$Default)
    if ([string]::IsNullOrWhiteSpace($Value)) { return $Default }
    $v = $Value.Trim().ToLowerInvariant()
    if ($v -in @('1', 'true', 'yes', 'on')) { return $true }
    if ($v -in @('0', 'false', 'no', 'off')) { return $false }
    return $Default
}

function Load-TuningTabFromGameDir {
    $gdir = (Get-Ctrl 'txtGameDir').Text.Trim()
    $ymrIniPath = if (Test-Nioh3GameDirectory -GameDir $gdir) { [System.IO.Path]::Combine($gdir, 'plugins\YokaiMorphRevival.ini') } else { '' }
    $ussIniPath = if (Test-Nioh3GameDirectory -GameDir $gdir) { [System.IO.Path]::Combine($gdir, 'plugins\UnrestrictedSkillSlots.ini') } else { '' }

    $ymr = if (-not [string]::IsNullOrEmpty($ymrIniPath)) { Read-Nioh3IniFile -Path $ymrIniPath } else { [ordered]@{} }
    $uss = if (-not [string]::IsNullOrEmpty($ussIniPath)) { Read-Nioh3IniFile -Path $ussIniPath } else { [ordered]@{} }

    $langVal = Get-Nioh3IniValue -IniData $ymr -Sections @('General') -Key 'Language' -Default 'auto'
    Set-ComboByTag -Combo (Get-Ctrl 'cmbIniLanguage') -TagValue $langVal

    # [Features] takes precedence over [General], matching ini_schema.json parser_rules!
    (Get-Ctrl 'chkIniEnableYokaiMorph').IsChecked      = ConvertTo-Nioh3IniBool (Get-Nioh3IniValue -IniData $ymr -Sections @('Features', 'General') -Key 'EnableYokaiMorph' -Default '1') $true
    (Get-Ctrl 'chkIniEnableBurstCounter').IsChecked    = ConvertTo-Nioh3IniBool (Get-Nioh3IniValue -IniData $ymr -Sections @('Features', 'General') -Key 'EnableBurstCounter' -Default '1') $true
    $gsRaw = Get-Nioh3IniValue -IniData $ymr -Sections @('Features', 'General') -Key 'EnableGuardianSpirit' -Default ''
    if ([string]::IsNullOrEmpty($gsRaw)) {
        $gsRaw = Get-Nioh3IniValue -IniData $ymr -Sections @('Features', 'General') -Key 'EnableClassicGsRevival' -Default '1'
    }
    (Get-Ctrl 'chkIniEnableGuardianSpirit').IsChecked  = ConvertTo-Nioh3IniBool $gsRaw $true
    (Get-Ctrl 'chkIniEnableStyleMeter').IsChecked      = ConvertTo-Nioh3IniBool (Get-Nioh3IniValue -IniData $ymr -Sections @('Features', 'General') -Key 'EnableStyleMeter' -Default '1') $true
    (Get-Ctrl 'chkIniEnableLiving99Observe').IsChecked = ConvertTo-Nioh3IniBool (Get-Nioh3IniValue -IniData $ymr -Sections @('Features', 'General') -Key 'EnableLiving99Observe' -Default '0') $false

    (Get-Ctrl 'chkIniMatchNativeCost').IsChecked       = ConvertTo-Nioh3IniBool (Get-Nioh3IniValue -IniData $ymr -Sections @('General') -Key 'YokaiMatchNativeCost' -Default '1') $true
    (Get-Ctrl 'txtIniSoulCoreScaleMax').Text           = Get-Nioh3IniValue -IniData $ymr -Sections @('General') -Key 'SoulCoreStatScaleMax' -Default '3.50'
    (Get-Ctrl 'txtIniMorphDmgMult').Text               = Get-Nioh3IniValue -IniData $ymr -Sections @('General') -Key 'MorphDamageMultiplier' -Default '0.50'
    (Get-Ctrl 'txtIniReiryokuCostScale').Text          = Get-Nioh3IniValue -IniData $ymr -Sections @('General') -Key 'ReiryokuCostScale' -Default '1.0'
    (Get-Ctrl 'chkIniSuperArmor').IsChecked            = ConvertTo-Nioh3IniBool (Get-Nioh3IniValue -IniData $ymr -Sections @('General') -Key 'EnableSuperArmor' -Default '1') $true
    (Get-Ctrl 'chkIniGrabImmunity').IsChecked          = ConvertTo-Nioh3IniBool (Get-Nioh3IniValue -IniData $ymr -Sections @('General') -Key 'EnableGrabImmunity' -Default '1') $true

    (Get-Ctrl 'chkIniOverlayUi').IsChecked             = ConvertTo-Nioh3IniBool (Get-Nioh3IniValue -IniData $ymr -Sections @('General') -Key 'EnableOverlayUI' -Default '1') $true
    (Get-Ctrl 'chkIniCombatHud').IsChecked             = ConvertTo-Nioh3IniBool (Get-Nioh3IniValue -IniData $ymr -Sections @('General') -Key 'EnableCombatHud' -Default '1') $true
    (Get-Ctrl 'chkIniShrineMenu').IsChecked            = ConvertTo-Nioh3IniBool (Get-Nioh3IniValue -IniData $ymr -Sections @('General') -Key 'EnableShrineMenu' -Default '1') $true
    $orbScale = Get-Nioh3IniValue -IniData $ymr -Sections @('General') -Key 'HudOrbScale' -Default ''
    if ([string]::IsNullOrEmpty($orbScale)) {
        $orbScale = Get-Nioh3IniValue -IniData $ymr -Sections @('General') -Key 'HudScale' -Default '1.0'
    }
    (Get-Ctrl 'txtIniHudOrbScale').Text                = $orbScale

    $aimVal = Get-Nioh3IniValue -IniData $ymr -Sections @('General') -Key 'AimMode' -Default 'DoubleTapLT_Or_LTL3'
    Set-ComboByTag -Combo (Get-Ctrl 'cmbIniAimMode') -TagValue $aimVal
    (Get-Ctrl 'chkIniKbmLAltRemap').IsChecked          = ConvertTo-Nioh3IniBool (Get-Nioh3IniValue -IniData $ymr -Sections @('General') -Key 'EnableKbmLAltRemap' -Default '1') $true
    (Get-Ctrl 'txtIniKbmModKey').Text                  = Get-Nioh3IniValue -IniData $ymr -Sections @('General') -Key 'KbmYokaiModKey' -Default 'LAlt'
    (Get-Ctrl 'txtIniKbmSlot1').Text                   = Get-Nioh3IniValue -IniData $ymr -Sections @('General') -Key 'KbmSlot1Key' -Default 'Q'
    (Get-Ctrl 'txtIniKbmSlot2').Text                   = Get-Nioh3IniValue -IniData $ymr -Sections @('General') -Key 'KbmSlot2Key' -Default 'E'
    (Get-Ctrl 'txtIniKbmSlot3').Text                   = Get-Nioh3IniValue -IniData $ymr -Sections @('General') -Key 'KbmSlot3Key' -Default 'M4'
    (Get-Ctrl 'txtIniKbmBurst').Text                   = Get-Nioh3IniValue -IniData $ymr -Sections @('General') -Key 'KbmBurstKey' -Default 'F'
    (Get-Ctrl 'txtIniKbmUltGs').Text                   = Get-Nioh3IniValue -IniData $ymr -Sections @('General') -Key 'KbmUltGsKey' -Default 'M5'
    (Get-Ctrl 'txtIniKbmShrine').Text                  = Get-Nioh3IniValue -IniData $ymr -Sections @('General') -Key 'KbmShrineMenuKey' -Default 'L'
    (Get-Ctrl 'chkIniYmrDebugLog').IsChecked           = ConvertTo-Nioh3IniBool (Get-Nioh3IniValue -IniData $ymr -Sections @('General') -Key 'EnableDebugLog' -Default '0') $false

    (Get-Ctrl 'chkIniUssEnabled').IsChecked            = ConvertTo-Nioh3IniBool (Get-Nioh3IniValue -IniData $uss -Sections @('General', 'UnrestrictedSkillSlots') -Key 'Enabled' -Default '1') $true
    (Get-Ctrl 'chkIniEnableSkillScroll').IsChecked     = ConvertTo-Nioh3IniBool (Get-Nioh3IniValue -IniData $uss -Sections @('General', 'UnrestrictedSkillSlots') -Key 'EnableSkillScroll' -Default '1') $true
    (Get-Ctrl 'chkIniUssDebugLog').IsChecked           = ConvertTo-Nioh3IniBool (Get-Nioh3IniValue -IniData $uss -Sections @('General', 'UnrestrictedSkillSlots') -Key 'EnableDebugLog' -Default '0') $false
}

function Save-TuningTabToGameDir {
    $gdir = (Get-Ctrl 'txtGameDir').Text.Trim()
    if (-not (Test-Nioh3GameDirectory -GameDir $gdir)) {
        (Get-Ctrl 'txtTuningStatus').Foreground = $window.Resources['AmberText']
        (Get-Ctrl 'txtTuningStatus').Text = T 'tuning.status_no_game_dir'
        return
    }
    $pluginsDir = Join-Path $gdir 'plugins'
    if (-not [System.IO.Directory]::Exists($pluginsDir)) {
        [System.IO.Directory]::CreateDirectory($pluginsDir) | Out-Null
    }
    $ymrPath = Join-Path $pluginsDir 'YokaiMorphRevival.ini'
    $ussPath = Join-Path $pluginsDir 'UnrestrictedSkillSlots.ini'

    $b = { param([bool]$v) if ($v) { '1' } else { '0' } }

    $ymrUpdates = [ordered]@{
        'General'  = [ordered]@{
            'Language'              = Get-ComboSelectedTag -Combo (Get-Ctrl 'cmbIniLanguage') -Fallback 'auto'
            'YokaiMatchNativeCost'  = (& $b ([bool](Get-Ctrl 'chkIniMatchNativeCost').IsChecked))
            'SoulCoreStatScaleMax'  = (Get-Ctrl 'txtIniSoulCoreScaleMax').Text.Trim()
            'MorphDamageMultiplier' = (Get-Ctrl 'txtIniMorphDmgMult').Text.Trim()
            'ReiryokuCostScale'     = (Get-Ctrl 'txtIniReiryokuCostScale').Text.Trim()
            'EnableSuperArmor'      = (& $b ([bool](Get-Ctrl 'chkIniSuperArmor').IsChecked))
            'EnableGrabImmunity'    = (& $b ([bool](Get-Ctrl 'chkIniGrabImmunity').IsChecked))
            'EnableOverlayUI'       = (& $b ([bool](Get-Ctrl 'chkIniOverlayUi').IsChecked))
            'EnableCombatHud'       = (& $b ([bool](Get-Ctrl 'chkIniCombatHud').IsChecked))
            'EnableShrineMenu'      = (& $b ([bool](Get-Ctrl 'chkIniShrineMenu').IsChecked))
            'HudOrbScale'           = (Get-Ctrl 'txtIniHudOrbScale').Text.Trim()
            'AimMode'               = Get-ComboSelectedTag -Combo (Get-Ctrl 'cmbIniAimMode') -Fallback 'DoubleTapLT_Or_LTL3'
            'EnableKbmLAltRemap'    = (& $b ([bool](Get-Ctrl 'chkIniKbmLAltRemap').IsChecked))
            'KbmYokaiModKey'        = (Get-Ctrl 'txtIniKbmModKey').Text.Trim()
            'KbmSlot1Key'           = (Get-Ctrl 'txtIniKbmSlot1').Text.Trim()
            'KbmSlot2Key'           = (Get-Ctrl 'txtIniKbmSlot2').Text.Trim()
            'KbmSlot3Key'           = (Get-Ctrl 'txtIniKbmSlot3').Text.Trim()
            'KbmBurstKey'           = (Get-Ctrl 'txtIniKbmBurst').Text.Trim()
            'KbmUltGsKey'           = (Get-Ctrl 'txtIniKbmUltGs').Text.Trim()
            'KbmShrineMenuKey'      = (Get-Ctrl 'txtIniKbmShrine').Text.Trim()
            'EnableDebugLog'        = (& $b ([bool](Get-Ctrl 'chkIniYmrDebugLog').IsChecked))
        }
        'Features' = [ordered]@{
            'EnableYokaiMorph'      = (& $b ([bool](Get-Ctrl 'chkIniEnableYokaiMorph').IsChecked))
            'EnableBurstCounter'    = (& $b ([bool](Get-Ctrl 'chkIniEnableBurstCounter').IsChecked))
            'EnableGuardianSpirit'  = (& $b ([bool](Get-Ctrl 'chkIniEnableGuardianSpirit').IsChecked))
            'EnableStyleMeter'      = (& $b ([bool](Get-Ctrl 'chkIniEnableStyleMeter').IsChecked))
            'EnableLiving99Observe' = (& $b ([bool](Get-Ctrl 'chkIniEnableLiving99Observe').IsChecked))
        }
    }
    Update-Nioh3IniFile -Path $ymrPath -Updates $ymrUpdates

    $ussUpdates = [ordered]@{
        'General' = [ordered]@{
            'Enabled'           = (& $b ([bool](Get-Ctrl 'chkIniUssEnabled').IsChecked))
            'EnableSkillScroll' = (& $b ([bool](Get-Ctrl 'chkIniEnableSkillScroll').IsChecked))
            'EnableDebugLog'    = (& $b ([bool](Get-Ctrl 'chkIniUssDebugLog').IsChecked))
        }
    }
    Update-Nioh3IniFile -Path $ussPath -Updates $ussUpdates

    (Get-Ctrl 'txtTuningStatus').Foreground = $window.Resources['GreenText']
    (Get-Ctrl 'txtTuningStatus').Text = T 'tuning.status_saved'
    Add-ActivityLog (T 'tuning.status_saved')
}

# -----------------------------------------------------------------------------
# Refresh Inspection Status Pills & Diagnostics
# -----------------------------------------------------------------------------

function Render-InspectionStatus {
    $rep = $script:LastInspectReport
    if ($null -eq $rep -or -not $rep.game_dir_valid) {
        (Get-Ctrl 'borderLegacyRc2Hint').Visibility = 'Collapsed'
        Set-PillStyle -Border (Get-Ctrl 'pillVersion') -TextBlock (Get-Ctrl 'txtPillVersion') -Kind 'blue' -Text (T 'header.pill_version_unknown')
        Set-PillStyle -Border (Get-Ctrl 'pillBackup') -TextBlock (Get-Ctrl 'txtPillBackup') -Kind 'amber' -Text (T 'header.pill_backup_missing')
        Set-PillStyle -Border (Get-Ctrl 'pillPrereq') -TextBlock (Get-Ctrl 'txtPillPrereq') -Kind 'amber' -Text (T 'header.pill_prereq_missing')
        $procRun = Test-Nioh3ProcessRunning
        if ($procRun) {
            Set-PillStyle -Border (Get-Ctrl 'pillProcess') -TextBlock (Get-Ctrl 'txtPillProcess') -Kind 'red' -Text (T 'header.pill_proc_running')
        }
        else {
            Set-PillStyle -Border (Get-Ctrl 'pillProcess') -TextBlock (Get-Ctrl 'txtPillProcess') -Kind 'green' -Text (T 'header.pill_proc_closed')
        }
        return
    }

    if ($rep.exe_match) {
        Set-PillStyle -Border (Get-Ctrl 'pillVersion') -TextBlock (Get-Ctrl 'txtPillVersion') -Kind 'green' -Text (T 'header.pill_version_ok')
    }
    else {
        Set-PillStyle -Border (Get-Ctrl 'pillVersion') -TextBlock (Get-Ctrl 'txtPillVersion') -Kind 'red' -Text (T 'header.pill_version_mismatch')
    }

    switch ($rep.backup_state) {
        'ready'   { Set-PillStyle -Border (Get-Ctrl 'pillBackup') -TextBlock (Get-Ctrl 'txtPillBackup') -Kind 'green' -Text (T 'header.pill_backup_ready') }
        'corrupt' { Set-PillStyle -Border (Get-Ctrl 'pillBackup') -TextBlock (Get-Ctrl 'txtPillBackup') -Kind 'red'   -Text (T 'header.pill_backup_corrupt') }
        default   { Set-PillStyle -Border (Get-Ctrl 'pillBackup') -TextBlock (Get-Ctrl 'txtPillBackup') -Kind 'amber' -Text (T 'header.pill_backup_missing') }
    }

    if (($rep.dinput8_present -and -not $rep.dinput8_x64) -or ($rep.lfl_present -and -not $rep.lfl_x64)) {
        Set-PillStyle -Border (Get-Ctrl 'pillPrereq') -TextBlock (Get-Ctrl 'txtPillPrereq') -Kind 'red' -Text (T 'header.pill_prereq_invalid')
    }
    elseif ($rep.dinput8_x64 -and $rep.lfl_x64) {
        Set-PillStyle -Border (Get-Ctrl 'pillPrereq') -TextBlock (Get-Ctrl 'txtPillPrereq') -Kind 'green' -Text (T 'header.pill_prereq_ready')
    }
    elseif ($rep.dinput8_x64) {
        Set-PillStyle -Border (Get-Ctrl 'pillPrereq') -TextBlock (Get-Ctrl 'txtPillPrereq') -Kind 'amber' -Text (T 'header.pill_prereq_dinput_only')
    }
    else {
        Set-PillStyle -Border (Get-Ctrl 'pillPrereq') -TextBlock (Get-Ctrl 'txtPillPrereq') -Kind 'amber' -Text (T 'header.pill_prereq_missing')
    }

    if ($rep.game_running) {
        Set-PillStyle -Border (Get-Ctrl 'pillProcess') -TextBlock (Get-Ctrl 'txtPillProcess') -Kind 'red' -Text (T 'header.pill_proc_running')
    }
    else {
        Set-PillStyle -Border (Get-Ctrl 'pillProcess') -TextBlock (Get-Ctrl 'txtPillProcess') -Kind 'green' -Text (T 'header.pill_proc_closed')
    }

    # Tab 3 Prerequisite Card Pills
    if ($rep.dinput8_x64) {
        Set-PillStyle -Border (Get-Ctrl 'pillToolsDinput8') -TextBlock (Get-Ctrl 'txtToolsDinput8Status') -Kind 'green' -Text (T 'tools.diag_status_ok')
    }
    elseif ($rep.dinput8_present) {
        Set-PillStyle -Border (Get-Ctrl 'pillToolsDinput8') -TextBlock (Get-Ctrl 'txtToolsDinput8Status') -Kind 'red' -Text (T 'tools.diag_status_error')
    }
    else {
        Set-PillStyle -Border (Get-Ctrl 'pillToolsDinput8') -TextBlock (Get-Ctrl 'txtToolsDinput8Status') -Kind 'amber' -Text (T 'tools.diag_status_missing')
    }

    if ($rep.lfl_x64) {
        Set-PillStyle -Border (Get-Ctrl 'pillToolsLfl') -TextBlock (Get-Ctrl 'txtToolsLflStatus') -Kind 'green' -Text (T 'tools.diag_status_ok')
    }
    elseif ($rep.lfl_present) {
        Set-PillStyle -Border (Get-Ctrl 'pillToolsLfl') -TextBlock (Get-Ctrl 'txtToolsLflStatus') -Kind 'red' -Text (T 'tools.diag_status_error')
    }
    else {
        Set-PillStyle -Border (Get-Ctrl 'pillToolsLfl') -TextBlock (Get-Ctrl 'txtToolsLflStatus') -Kind 'amber' -Text (T 'tools.diag_status_missing')
    }

    # Tab 3 Live Plugin Diagnostics Table
    $diagRows = @(
        @{ Key = 'dinput8';                Pill = 'pillDiagDinput8'; Status = 'txtDiagDinput8Status'; Detail = 'txtDiagDinput8Detail' },
        @{ Key = 'LooseFileLoader';        Pill = 'pillDiagLfl';     Status = 'txtDiagLflStatus';     Detail = 'txtDiagLflDetail' },
        @{ Key = 'YokaiMorphRevival';      Pill = 'pillDiagYmr';     Status = 'txtDiagYmrStatus';     Detail = 'txtDiagYmrDetail' },
        @{ Key = 'UnrestrictedSkillSlots'; Pill = 'pillDiagUss';     Status = 'txtDiagUssStatus';     Detail = 'txtDiagUssDetail' },
        @{ Key = 'SenshinGP';              Pill = 'pillDiagSenshin'; Status = 'txtDiagSenshinStatus'; Detail = 'txtDiagSenshinDetail' },
        @{ Key = 'Nioh3PerfOpt';           Pill = 'pillDiagPerfOpt'; Status = 'txtDiagPerfOptStatus'; Detail = 'txtDiagPerfOptDetail' }
    )
    foreach ($dr in $diagRows) {
        $info = Get-Nioh3PropValue -Object $rep.plugins -Name $dr.Key -Default $null
        $st = [string](Get-Nioh3PropValue -Object $info -Name 'status' -Default 'missing')
        $dt = [string](Get-Nioh3PropValue -Object $info -Name 'detail' -Default '-')
        $kind = switch ($st) {
            'ok'       { 'green' }
            'warn'     { 'amber' }
            'missing'  { 'amber' }
            'error'    { 'red' }
            'inactive' { 'blue' }
            default    { 'amber' }
        }
        $lblKey = switch ($st) {
            'ok'       { 'tools.diag_status_ok' }
            'warn'     { 'tools.diag_status_warn' }
            'error'    { 'tools.diag_status_error' }
            'inactive' { 'tools.diag_status_inactive' }
            default    { 'tools.diag_status_missing' }
        }
        Set-PillStyle -Border (Get-Ctrl $dr.Pill) -TextBlock (Get-Ctrl $dr.Status) -Kind $kind -Text (T $lblKey)
        (Get-Ctrl $dr.Detail).Text = $dt
    }

    $rc2Banner = Get-Ctrl 'borderLegacyRc2Hint'
    if ([bool](Get-Nioh3PropValue -Object $rep -Name 'legacy_rc2_detected' -Default $false)) {
        $rc2Banner.Visibility = 'Visible'
        if (-not $script:LoggedLegacyRc2Hint) {
            $script:LoggedLegacyRc2Hint = $true
            Add-ActivityLog (T 'header.legacy_rc2_hint')
        }
    }
    else {
        $rc2Banner.Visibility = 'Collapsed'
    }
}

function Invoke-RefreshInspection {
    param([switch]$SyncFeaturesFromInstalled)
    $gdir = (Get-Ctrl 'txtGameDir').Text.Trim()
    $script:LastInspectReport = Get-Nioh3InspectionReport -GameDir $gdir -PackageRoot $PackageRoot -ComposerPath $ComposerPath -BankDir $BankDir
    if ($script:LastInspectReport.game_dir_valid) {
        $script:Settings.last_game_dir = $script:LastInspectReport.game_dir
        if (-not $GuiSmokeTest) {
            Save-Nioh3ManagerSettings -PackageRoot $PackageRoot -Settings $script:Settings | Out-Null
        }
        $script:InstalledFeaturesSnapshot = $script:LastInspectReport.installed_features
        if ($SyncFeaturesFromInstalled -and $null -ne $script:InstalledFeaturesSnapshot) {
            Set-UiFeatures -Features $script:InstalledFeaturesSnapshot
        }
        Load-TuningTabFromGameDir
    }
    Render-InspectionStatus
}

# -----------------------------------------------------------------------------
# Real-Time Bilingual UI Updater (Zero Restart!)
# -----------------------------------------------------------------------------

function Walk-LogicalTreeAndLocalize {
    param([object]$Node)
    if ($null -eq $Node) { return }
    if ($Node -is [System.Windows.FrameworkElement]) {
        $tagStr = if ($null -ne $Node.Tag) { [string]$Node.Tag } else { '' }
        if ($tagStr.StartsWith('i18n:')) {
            $k = $tagStr.Substring(5)
            $val = T $k
            if ($Node -is [System.Windows.Controls.TextBlock]) {
                $Node.Text = $val
            }
            elseif ($Node -is [System.Windows.Controls.TabItem]) {
                $Node.Header = $val
            }
            elseif ($Node -is [System.Windows.Controls.ContentControl]) {
                $Node.Content = $val
            }
        }
    }
    if ($Node -is [System.Windows.DependencyObject]) {
        foreach ($child in [System.Windows.LogicalTreeHelper]::GetChildren($Node)) {
            Walk-LogicalTreeAndLocalize -Node $child
        }
    }
}

function Apply-GuiLanguage {
    param([string]$Locale, [switch]$Persist)
    $resolved = Resolve-Nioh3Locale -Lang $Locale
    $script:CurrentLocale = $resolved
    $script:I18n = Import-Nioh3I18n -PackageRoot $PackageRoot -Locale $resolved

    $window.Title = T 'app.window_title'
    Walk-LogicalTreeAndLocalize -Node $window
    (Get-Ctrl 'btnLangToggle').ToolTip = T 'app.lang_toggle_tooltip'

    # ComboBox option texts (preserve Tag values!)
    (Get-Ctrl 'optDashSkatesFull').Content       = T 'features.dash_skates_full'
    (Get-Ctrl 'optDashSkatesBalanced').Content   = T 'features.dash_skates_balanced'
    (Get-Ctrl 'optDashSkatesOff').Content        = T 'features.dash_skates_off'
    (Get-Ctrl 'optDashTrackStrongHeavy').Content = T 'features.dash_tracking_strong_heavy'
    (Get-Ctrl 'optDashTrackLowAll').Content      = T 'features.dash_tracking_low_all'
    (Get-Ctrl 'optDashTrackVanillaAll').Content  = T 'features.dash_tracking_vanilla_all'
    (Get-Ctrl 'optHumanDownV5').Content          = T 'features.human_down_v5'
    (Get-Ctrl 'optHumanDownV4').Content          = T 'features.human_down_v4'
    (Get-Ctrl 'optHumanDownOff').Content         = T 'features.human_down_off'
    (Get-Ctrl 'optPerfOptExtremeHQ').Content     = T 'features.perf_opt_extreme_hq'
    (Get-Ctrl 'optPerfOptBalancedHQ').Content    = T 'features.perf_opt_balanced_hq'
    (Get-Ctrl 'optPerfOptPureArch').Content      = T 'features.perf_opt_pure_arch'
    (Get-Ctrl 'optPerfOptPerformance').Content   = T 'features.perf_opt_performance'
    (Get-Ctrl 'optPerfOptOff').Content           = T 'features.perf_opt_off'
    (Get-Ctrl 'optIniLangAuto').Content          = T 'tuning.opt_lang_auto'
    (Get-Ctrl 'optIniLangZh').Content            = T 'tuning.opt_lang_zh'
    (Get-Ctrl 'optIniLangEn').Content            = T 'tuning.opt_lang_en'

    Show-FeatureInspector -FeatureKey $script:CurrentInspectorFeature
    Update-LiveSelectionSummary
    Render-InspectionStatus

    if ($Persist) {
        $script:Settings.language = $resolved
        Save-Nioh3ManagerSettings -PackageRoot $PackageRoot -Settings $script:Settings | Out-Null
    }
}

# -----------------------------------------------------------------------------
# Event Wiring
# -----------------------------------------------------------------------------

# Language Toggle Pill
(Get-Ctrl 'btnLangToggle').Add_Click({
    $nextLoc = if ($script:CurrentLocale -eq 'zh-CN') { 'en-US' } else { 'zh-CN' }
    Apply-GuiLanguage -Locale $nextLoc -Persist
    Add-ActivityLog ("Language switched -> $nextLoc")
})

# Header Game Dir Browse / Refresh / Drag-Drop
(Get-Ctrl 'btnBrowseGameDir').Add_Click({
    $fbd = New-Object System.Windows.Forms.FolderBrowserDialog
    $fbd.Description = T 'dialogs.browse_game_title'
    $cur = (Get-Ctrl 'txtGameDir').Text.Trim()
    if (-not [string]::IsNullOrWhiteSpace($cur) -and [System.IO.Directory]::Exists($cur)) {
        $fbd.SelectedPath = $cur
    }
    if ($fbd.ShowDialog() -eq [System.Windows.Forms.DialogResult]::OK) {
        (Get-Ctrl 'txtGameDir').Text = $fbd.SelectedPath
        if (-not (Test-Nioh3GameDirectory -GameDir $fbd.SelectedPath)) {
            [System.Windows.MessageBox]::Show((T 'dialogs.invalid_game_dir'), (T 'dialogs.error_title'), 'OK', 'Warning') | Out-Null
        }
        Invoke-RefreshInspection -SyncFeaturesFromInstalled
    }
})

(Get-Ctrl 'btnRefreshStatus').Add_Click({
    Invoke-RefreshInspection
    Add-ActivityLog 'Inspection status refreshed.'
})

(Get-Ctrl 'txtGameDir').Add_PreviewDragOver({
    param($s, $e)
    if ($e.Data.GetDataPresent([System.Windows.DataFormats]::FileDrop)) {
        $e.Effects = [System.Windows.DragDropEffects]::Copy
        $e.Handled = $true
    }
})

(Get-Ctrl 'txtGameDir').Add_Drop({
    param($s, $e)
    if ($e.Data.GetDataPresent([System.Windows.DataFormats]::FileDrop)) {
        $dropped = @($e.Data.GetData([System.Windows.DataFormats]::FileDrop))
        if ($dropped.Count -gt 0) {
            (Get-Ctrl 'txtGameDir').Text = $dropped[0]
            Invoke-RefreshInspection -SyncFeaturesFromInstalled
        }
    }
})

# Presets
(Get-Ctrl 'btnPresetRecommended').Add_Click({
    $cur = Get-CurrentUiFeatures
    $next = Get-Nioh3PresetFeatures -PresetId 'recommended'
    if ($cur['katana_d12'] -or $cur['samurai_splitstaff']) {
        $dis = @()
        if ($cur['katana_d12']) { $dis += 'katana_d12' }
        if ($cur['samurai_splitstaff']) { $dis += 'samurai_splitstaff' }
        if (-not (Show-Nioh3SaveSafetyModal -Mode 'disabling' -AffectedFeatureKeys $dis)) { return }
    }
    Set-UiFeatures -Features $next
    Add-ActivityLog 'Preset selected: Recommended'
})

(Get-Ctrl 'btnPresetFullSuite').Add_Click({
    $next = Get-Nioh3PresetFeatures -PresetId 'full_suite'
    if (-not (Show-Nioh3SaveSafetyModal -Mode 'enabling' -AffectedFeatureKeys @('katana_d12', 'samurai_splitstaff'))) {
        return
    }
    $script:ConfirmedExpSignature = 'katana=True;staff=True'
    Set-UiFeatures -Features $next
    Add-ActivityLog 'Preset selected: Full Suite (Exp.)'
})

(Get-Ctrl 'btnPresetCombatOnly').Add_Click({
    $cur = Get-CurrentUiFeatures
    if ($cur['katana_d12'] -or $cur['samurai_splitstaff']) {
        $dis = @()
        if ($cur['katana_d12']) { $dis += 'katana_d12' }
        if ($cur['samurai_splitstaff']) { $dis += 'samurai_splitstaff' }
        if (-not (Show-Nioh3SaveSafetyModal -Mode 'disabling' -AffectedFeatureKeys $dis)) { return }
    }
    Set-UiFeatures -Features (Get-Nioh3PresetFeatures -PresetId 'combat_only')
    Add-ActivityLog 'Preset selected: Combat Feel Only'
})

(Get-Ctrl 'btnPresetDashOnly').Add_Click({
    $cur = Get-CurrentUiFeatures
    if ($cur['katana_d12'] -or $cur['samurai_splitstaff']) {
        $dis = @()
        if ($cur['katana_d12']) { $dis += 'katana_d12' }
        if ($cur['samurai_splitstaff']) { $dis += 'samurai_splitstaff' }
        if (-not (Show-Nioh3SaveSafetyModal -Mode 'disabling' -AffectedFeatureKeys $dis)) { return }
    }
    Set-UiFeatures -Features (Get-Nioh3PresetFeatures -PresetId 'dash_only')
    Add-ActivityLog 'Preset selected: Dash Skates Only (Zero DLL)'
})

# Combat Master 3-state checkbox
(Get-Ctrl 'chkCombatMaster').Add_Click({
    if ($script:SuppressFeatureEvents) { return }
    $target = if ((Get-Ctrl 'chkCombatMaster').IsChecked -eq $true) { $true } else { $false }
    $script:SuppressFeatureEvents = $true
    try {
        (Get-Ctrl 'chkCombatMaster').IsChecked = $target
        (Get-Ctrl 'chkCombatIai01').IsChecked = $target
        (Get-Ctrl 'chkCombatRecoil2').IsChecked = $target
        (Get-Ctrl 'chkCombatPreinput').IsChecked = $target
        (Get-Ctrl 'chkCombatGuardDash').IsChecked = $target
        (Get-Ctrl 'chkKiPulseSound').IsChecked = $target
        (Get-Ctrl 'chkKiPulseVisual').IsChecked = $target
    }
    finally {
        $script:SuppressFeatureEvents = $false
    }
    Update-LiveSelectionSummary
})

foreach ($subChkName in @('chkCombatIai01', 'chkCombatRecoil2', 'chkCombatPreinput', 'chkCombatGuardDash', 'chkKiPulseSound', 'chkKiPulseVisual')) {
    (Get-Ctrl $subChkName).Add_Click({
        if ($script:SuppressFeatureEvents) { return }
        Update-CombatMasterCheckbox
        Update-LiveSelectionSummary
    })
}

foreach ($chkName in @('chkActiveSlots', 'chkYokaiSuite', 'chkStyleMeter', 'chkLiving99Observe')) {
    (Get-Ctrl $chkName).Add_Click({
        if ($script:SuppressFeatureEvents) { return }
        Update-LiveSelectionSummary
    })
}

foreach ($cmbName in @('cmbDashSkates', 'cmbDashTracking', 'cmbHumanDown', 'cmbPerfOpt')) {
    (Get-Ctrl $cmbName).Add_SelectionChanged({
        if ($script:SuppressFeatureEvents) { return }
        Update-LiveSelectionSummary
    })
}

# Experimental toggles with Save-Safety Guard Modal on enable OR disable!
$handleExpToggle = {
    param([string]$CtrlName, [string]$FeatureKey)
    if ($script:SuppressFeatureEvents) { return }
    $chk = Get-Ctrl $CtrlName
    $isNowOn = [bool]$chk.IsChecked
    $mode = if ($isNowOn) { 'enabling' } else { 'disabling' }
    if (-not (Show-Nioh3SaveSafetyModal -Mode $mode -AffectedFeatureKeys @($FeatureKey))) {
        $script:SuppressFeatureEvents = $true
        try { $chk.IsChecked = (-not $isNowOn) } finally { $script:SuppressFeatureEvents = $false }
        return
    }
    $curF = Get-CurrentUiFeatures
    $script:ConfirmedExpSignature = ('katana=' + $curF['katana_d12'] + ';staff=' + $curF['samurai_splitstaff'])
    Update-LiveSelectionSummary
}

(Get-Ctrl 'chkKatanaD12').Add_Click({ & $handleExpToggle 'chkKatanaD12' 'katana_d12' })
(Get-Ctrl 'chkSamuraiSplitstaff').Add_Click({ & $handleExpToggle 'chkSamuraiSplitstaff' 'samurai_splitstaff' })

# Live Inspector Hover & Click wiring for every feature row
$inspectorRows = [ordered]@{
    'row_active_slots'       = 'active_slots'
    'row_dash_skates'        = 'dash_skates'
    'row_dash_tracking'      = 'dash_tracking'
    'row_combat_master'      = 'combat_master'
    'row_combat_iai01'       = 'combat_iai01'
    'row_combat_recoil2'     = 'combat_recoil2'
    'row_combat_preinput'    = 'combat_preinput'
    'row_combat_guard_dash'  = 'combat_guard_dash'
    'row_ki_pulse_sound'     = 'ki_pulse_sound'
    'row_ki_pulse_visual'    = 'ki_pulse_visual'
    'row_human_down'         = 'human_down'
    'row_yokai_suite'        = 'yokai_suite'
    'row_style_meter'        = 'style_meter'
    'row_perf_opt'           = 'perf_opt'
    'row_living99_observe'   = 'living99_observe'
    'row_katana_d12'         = 'katana_d12'
    'row_samurai_splitstaff' = 'samurai_splitstaff'
}
foreach ($rowName in @($inspectorRows.Keys)) {
    $ctrl = Get-Ctrl $rowName
    if ($null -ne $ctrl) {
        $fk = $inspectorRows[$rowName]
        $handler = { param($srcObj, $e) Show-FeatureInspector -FeatureKey $fk }.GetNewClosure()
        $ctrl.Add_MouseEnter($handler)
        $ctrl.Add_PreviewMouseDown($handler)
    }
}

# Bottom Action Bar: Apply Changes, Restore Vanilla, Backup Saves, Clear/Copy Log
(Get-Ctrl 'btnClearLog').Add_Click({ (Get-Ctrl 'txtActivityLog').Text = '' })
(Get-Ctrl 'btnCopyLog').Add_Click({
    try { [System.Windows.Clipboard]::SetText((Get-Ctrl 'txtActivityLog').Text) } catch {}
})

(Get-Ctrl 'btnBackupSaves').Add_Click({
    try {
        $bRes = Invoke-SaveBackupDialogFlow -OwnerWindow $window
        if ($null -ne $bRes) {
            [System.Windows.MessageBox]::Show((T 'tools.save_backup_ok' @($bRes.BackupDir, $bRes.FileCount)), (T 'dialogs.success_title'), 'OK', 'Information') | Out-Null
        }
    }
    catch {
        [System.Windows.MessageBox]::Show($_.Exception.Message, (T 'dialogs.error_title'), 'OK', 'Warning') | Out-Null
    }
})

(Get-Ctrl 'btnApplyChanges').Add_Click({
    $gdir = (Get-Ctrl 'txtGameDir').Text.Trim()
    if (-not (Test-Nioh3GameDirectory -GameDir $gdir)) {
        [System.Windows.MessageBox]::Show((T 'dialogs.invalid_game_dir'), (T 'dialogs.error_title'), 'OK', 'Warning') | Out-Null
        return
    }
    if (-not $SkipProcessCheck -and (Test-Nioh3ProcessRunning)) {
        [System.Windows.MessageBox]::Show((T 'modals.game_running.body'), (T 'modals.game_running.title'), 'OK', 'Warning') | Out-Null
        return
    }
    Invoke-RefreshInspection
    if (-not $script:LastInspectReport.exe_match) {
        [System.Windows.MessageBox]::Show((T 'modals.update_lock.body'), (T 'modals.update_lock.title'), 'OK', 'Error') | Out-Null
        return
    }

    $rawFeats = Get-CurrentUiFeatures
    $dep = Resolve-Nioh3FeatureDependencies -Features $rawFeats
    $expSig = ('katana=' + $dep.Features['katana_d12'] + ';staff=' + $dep.Features['samurai_splitstaff'])
    $trans = Test-Nioh3ExperimentalTransition -PreviousFeatures $script:InstalledFeaturesSnapshot -NextFeatures $dep.Features
    if ($trans.NeedsGuard -and ($script:ConfirmedExpSignature -ne $expSig)) {
        $affected = if ($trans.Enabling.Count -gt 0) { $trans.Enabling } elseif ($trans.Disabling.Count -gt 0) { $trans.Disabling } else { @('katana_d12', 'samurai_splitstaff') }
        $mode = if ($trans.Disabling.Count -gt 0 -and $trans.Enabling.Count -eq 0) { 'disabling' } else { 'enabling' }
        if (-not (Show-Nioh3SaveSafetyModal -Mode $mode -AffectedFeatureKeys $affected)) { return }
        $script:ConfirmedExpSignature = $expSig
    }

    # Auto-import LooseFileLoader from drop folder if needed and missing
    $lflPath = [System.IO.Path]::Combine($gdir, 'plugins\LooseFileLoader.dll')
    if ($dep.NeedsLooseFileLoader -and -not [System.IO.File]::Exists($lflPath)) {
        try {
            $dropSrc = Find-Nioh3DropFolderLooseSource -PackageRoot $PackageRoot
            if (-not [string]::IsNullOrEmpty($dropSrc)) {
                $impRes = Import-Nioh3LooseFileLoader -GameDir $gdir -SourcePath $dropSrc -SkipProcessCheck:$SkipProcessCheck
                Add-ActivityLog (T 'tools.lfl_import_ok' @($impRes.Sha256))
            }
        }
        catch {
            Add-ActivityLog (T 'tools.lfl_import_err' @($_.Exception.Message))
        }
    }

    $selDoc = New-Nioh3SelectionDocument -Features $dep.Features -Language (Get-Nioh3LangCode -Locale $script:CurrentLocale)
    $pb = Get-Ctrl 'pbAction'
    $txtSt = Get-Ctrl 'txtActionStatus'
    $pb.IsIndeterminate = $true
    $txtSt.Text = T 'actions.applying'
    $window.Dispatcher.Invoke([Action]{}, [System.Windows.Threading.DispatcherPriority]::Background)

    try {
        $res = Invoke-Nioh3ApplySelection `
            -GameDir $gdir `
            -SelectionDoc $selDoc `
            -PackageRoot $PackageRoot `
            -ComposerPath $ComposerPath `
            -BankDir $BankDir `
            -PrereqDir $PrereqDir `
            -VanillaFdataDir $VanillaFdataDir `
            -AllowMissingLoose `
            -SkipProcessCheck:$SkipProcessCheck

        $pb.IsIndeterminate = $false
        $pb.Value = 100
        $txtSt.Text = T 'actions.apply_success'
        Add-ActivityLog (T 'actions.apply_success')
        Invoke-RefreshInspection
        [System.Windows.MessageBox]::Show((T 'actions.apply_success'), (T 'dialogs.success_title'), 'OK', 'Information') | Out-Null
    }
    catch {
        $pb.IsIndeterminate = $false
        $pb.Value = 0
        $fmtErr = Show-Nioh3ComposerErrorDialog -Exception $_.Exception
        $shortSummary = if (-not [string]::IsNullOrEmpty($fmtErr.ErrorCode)) { $fmtErr.ErrorCode } else { $fmtErr.RawDetail }
        $msg = T 'actions.apply_failed' @($shortSummary)
        $txtSt.Text = $msg
        Add-ActivityLog ($msg + ' | ' + ($fmtErr.Body -replace '\r?\n', ' '))
    }
})

(Get-Ctrl 'btnRestoreVanilla').Add_Click({
    $gdir = (Get-Ctrl 'txtGameDir').Text.Trim()
    if (-not (Test-Nioh3GameDirectory -GameDir $gdir)) {
        [System.Windows.MessageBox]::Show((T 'dialogs.invalid_game_dir'), (T 'dialogs.error_title'), 'OK', 'Warning') | Out-Null
        return
    }
    if (-not $SkipProcessCheck -and (Test-Nioh3ProcessRunning)) {
        [System.Windows.MessageBox]::Show((T 'modals.game_running.body'), (T 'modals.game_running.title'), 'OK', 'Warning') | Out-Null
        return
    }
    Invoke-RefreshInspection
    if (-not $script:LastInspectReport.exe_match) {
        [System.Windows.MessageBox]::Show((T 'modals.update_lock.body'), (T 'modals.update_lock.title'), 'OK', 'Error') | Out-Null
        return
    }

    $confirm = [System.Windows.MessageBox]::Show((T 'modals.restore.body'), (T 'modals.restore.title'), 'YesNo', 'Warning')
    if ($confirm -ne [System.Windows.MessageBoxResult]::Yes) { return }

    $pb = Get-Ctrl 'pbAction'
    $txtSt = Get-Ctrl 'txtActionStatus'
    $pb.IsIndeterminate = $true
    $txtSt.Text = T 'actions.restoring'
    $window.Dispatcher.Invoke([Action]{}, [System.Windows.Threading.DispatcherPriority]::Background)

    try {
        [void](Invoke-Nioh3RestoreVanilla -GameDir $gdir -PackageRoot $PackageRoot -ComposerPath $ComposerPath -BankDir $BankDir -SkipProcessCheck:$SkipProcessCheck)
        $pb.IsIndeterminate = $false
        $pb.Value = 100
        $txtSt.Text = T 'actions.restore_success'
        Add-ActivityLog (T 'actions.restore_success')
        Invoke-RefreshInspection
        [System.Windows.MessageBox]::Show((T 'actions.restore_success'), (T 'dialogs.success_title'), 'OK', 'Information') | Out-Null
    }
    catch {
        $pb.IsIndeterminate = $false
        $pb.Value = 0
        $fmtErr = Show-Nioh3ComposerErrorDialog -Exception $_.Exception
        $shortSummary = if (-not [string]::IsNullOrEmpty($fmtErr.ErrorCode)) { $fmtErr.ErrorCode } else { $fmtErr.RawDetail }
        $msg = T 'actions.restore_failed' @($shortSummary)
        $txtSt.Text = $msg
        Add-ActivityLog ($msg + ' | ' + ($fmtErr.Body -replace '\r?\n', ' '))
    }
})

# Tab 2 Tuning Buttons
(Get-Ctrl 'btnTuningSave').Add_Click({
    try { Save-TuningTabToGameDir }
    catch {
        (Get-Ctrl 'txtTuningStatus').Foreground = $window.Resources['RedText']
        (Get-Ctrl 'txtTuningStatus').Text = $_.Exception.Message
    }
})

(Get-Ctrl 'btnTuningReload').Add_Click({
    Load-TuningTabFromGameDir
    (Get-Ctrl 'txtTuningStatus').Foreground = $window.Resources['BlueText']
    (Get-Ctrl 'txtTuningStatus').Text = T 'tuning.status_reloaded'
})

(Get-Ctrl 'btnTuningReset').Add_Click({
    $gdir = (Get-Ctrl 'txtGameDir').Text.Trim()
    if (-not (Test-Nioh3GameDirectory -GameDir $gdir)) {
        (Get-Ctrl 'txtTuningStatus').Foreground = $window.Resources['AmberText']
        (Get-Ctrl 'txtTuningStatus').Text = T 'tuning.status_no_game_dir'
        return
    }
    $ans = [System.Windows.MessageBox]::Show((T 'modals.reset_ini.body'), (T 'modals.reset_ini.title'), 'YesNo', 'Question')
    if ($ans -ne [System.Windows.MessageBoxResult]::Yes) { return }
    try {
        [void](Reset-Nioh3PluginInis -GameDir $gdir -Language (Get-Nioh3LangCode -Locale $script:CurrentLocale))
        Load-TuningTabFromGameDir
        (Get-Ctrl 'txtTuningStatus').Foreground = $window.Resources['GreenText']
        (Get-Ctrl 'txtTuningStatus').Text = T 'tuning.status_reset'
        Add-ActivityLog (T 'tuning.status_reset')
    }
    catch {
        (Get-Ctrl 'txtTuningStatus').Foreground = $window.Resources['RedText']
        (Get-Ctrl 'txtTuningStatus').Text = $_.Exception.Message
    }
})

# Tab 3 Tools & Diagnostics Buttons
(Get-Ctrl 'btnOpenGithubLoader').Add_Click({ Start-Process 'https://github.com/kassent/NIOH3-Plugin-Loader' })
(Get-Ctrl 'btnOpenNexusLfl').Add_Click({ Start-Process 'https://www.nexusmods.com/nioh3/mods/90' })

(Get-Ctrl 'btnImportLfl').Add_Click({
    $gdir = (Get-Ctrl 'txtGameDir').Text.Trim()
    if (-not (Test-Nioh3GameDirectory -GameDir $gdir)) {
        [System.Windows.MessageBox]::Show((T 'dialogs.invalid_game_dir'), (T 'dialogs.error_title'), 'OK', 'Warning') | Out-Null
        return
    }
    $ofd = New-Object Microsoft.Win32.OpenFileDialog
    $ofd.Title = T 'dialogs.import_lfl_title'
    $ofd.Filter = T 'dialogs.import_lfl_filter'
    if ($ofd.ShowDialog() -eq $true) {
        try {
            $res = Import-Nioh3LooseFileLoader -GameDir $gdir -SourcePath $ofd.FileName -SkipProcessCheck:$SkipProcessCheck
            $msg = T 'tools.lfl_import_ok' @($res.Sha256)
            (Get-Ctrl 'txtImportLflStatus').Foreground = $window.Resources['GreenText']
            (Get-Ctrl 'txtImportLflStatus').Text = $msg
            Add-ActivityLog $msg
            Invoke-RefreshInspection
        }
        catch {
            $msg = T 'tools.lfl_import_err' @($_.Exception.Message)
            (Get-Ctrl 'txtImportLflStatus').Foreground = $window.Resources['RedText']
            (Get-Ctrl 'txtImportLflStatus').Text = $msg
            Add-ActivityLog $msg
        }
    }
})

(Get-Ctrl 'btnToolsBackupSave').Add_Click({
    try {
        $bRes = Invoke-SaveBackupDialogFlow -OwnerWindow $window
        if ($null -ne $bRes) {
            $msg = T 'tools.save_backup_ok' @($bRes.BackupDir, $bRes.FileCount)
            (Get-Ctrl 'txtSaveToolStatus').Foreground = $window.Resources['GreenText']
            (Get-Ctrl 'txtSaveToolStatus').Text = $msg
        }
    }
    catch {
        (Get-Ctrl 'txtSaveToolStatus').Foreground = $window.Resources['RedText']
        (Get-Ctrl 'txtSaveToolStatus').Text = $_.Exception.Message
    }
})

(Get-Ctrl 'btnToolsVerifySave').Add_Click({
    $fbd = New-Object System.Windows.Forms.FolderBrowserDialog
    $fbd.Description = T 'dialogs.browse_verify_dir_title'
    if ($fbd.ShowDialog() -eq [System.Windows.Forms.DialogResult]::OK) {
        try {
            $vRes = Invoke-Nioh3SaveVerify -BackupDir $fbd.SelectedPath -PackageRoot $PackageRoot -ComposerPath $ComposerPath
            $msg = T 'tools.save_verify_ok' @($vRes.FileCount)
            (Get-Ctrl 'txtSaveToolStatus').Foreground = $window.Resources['GreenText']
            (Get-Ctrl 'txtSaveToolStatus').Text = $msg
            Add-ActivityLog $msg
        }
        catch {
            $msg = T 'tools.save_verify_err' @($_.Exception.Message)
            (Get-Ctrl 'txtSaveToolStatus').Foreground = $window.Resources['RedText']
            (Get-Ctrl 'txtSaveToolStatus').Text = $msg
            Add-ActivityLog $msg
        }
    }
})

(Get-Ctrl 'btnDiagRefresh').Add_Click({
    Invoke-RefreshInspection
    Add-ActivityLog 'Plugin diagnostics refreshed.'
})

(Get-Ctrl 'btnVerifySteamFiles').Add_Click({
    try {
        Start-Process 'steam://validate/3681010'
        Add-ActivityLog (T 'tools.diag_steam_verify_launched')
    }
    catch {
        [System.Windows.MessageBox]::Show($_.Exception.Message, (T 'dialogs.error_title'), 'OK', 'Warning') | Out-Null
    }
})

(Get-Ctrl 'btnDiagOpenLogs').Add_Click({
    $gdir = (Get-Ctrl 'txtGameDir').Text.Trim()
    $p = if (Test-Nioh3GameDirectory -GameDir $gdir) { Join-Path $gdir 'logs' } else { '' }
    if (-not [string]::IsNullOrEmpty($p) -and [System.IO.Directory]::Exists($p)) {
        Start-Process 'explorer.exe' -ArgumentList $p
    }
    else {
        [System.Windows.MessageBox]::Show((T 'dialogs.folder_not_found' @($p)), (T 'dialogs.error_title'), 'OK', 'Information') | Out-Null
    }
})

(Get-Ctrl 'btnDiagOpenPlugins').Add_Click({
    $gdir = (Get-Ctrl 'txtGameDir').Text.Trim()
    $p = if (Test-Nioh3GameDirectory -GameDir $gdir) { Join-Path $gdir 'plugins' } else { '' }
    if (-not [string]::IsNullOrEmpty($p) -and [System.IO.Directory]::Exists($p)) {
        Start-Process 'explorer.exe' -ArgumentList $p
    }
    else {
        [System.Windows.MessageBox]::Show((T 'dialogs.folder_not_found' @($p)), (T 'dialogs.error_title'), 'OK', 'Information') | Out-Null
    }
})

(Get-Ctrl 'btnDiagCopy').Add_Click({
    if ($null -ne $script:LastInspectReport) {
        try {
            $summary = $script:LastInspectReport | ConvertTo-Json -Depth 6
            [System.Windows.Clipboard]::SetText($summary)
            Add-ActivityLog (T 'tools.diag_copied')
        }
        catch {}
    }
})

# -----------------------------------------------------------------------------
# Initial Population & Show Window
# -----------------------------------------------------------------------------

(Get-Ctrl 'txtSaveRootPath').Text = Get-Nioh3DefaultSaveRoot

$startupGameDir = Find-Nioh3GameDirectory -PreferredGameDir $(if (-not [string]::IsNullOrWhiteSpace($GameDir)) { $GameDir } else { [string]$script:Settings.last_game_dir }) -PackageRoot $PackageRoot
if (-not [string]::IsNullOrWhiteSpace($startupGameDir)) {
    (Get-Ctrl 'txtGameDir').Text = $startupGameDir
}

Set-UiFeatures -Features (Get-Nioh3PresetFeatures -PresetId 'recommended')
Apply-GuiLanguage -Locale $script:CurrentLocale
Invoke-RefreshInspection -SyncFeaturesFromInstalled
Add-ActivityLog ("Nioh 3 Mod Manager v2.1.0 ready (locale=$script:CurrentLocale).")

if ($GuiSmokeTest) {
    $script:SmokeTestError = ''
    $script:SmokeTestResult = $null
    $window.ShowInTaskbar = $false
    $window.WindowStartupLocation = 'Manual'
    $window.Left = -20000
    $window.Top = -20000
    $window.Add_ContentRendered({
        try {
            # 1. Live EN / ZH language switch
            Apply-GuiLanguage -Locale 'en-US'
            $enTitle = $window.Title
            if ($enTitle -notlike '*Nioh 3 Mod Manager*') { throw "EN title mismatch: $enTitle" }
            Apply-GuiLanguage -Locale 'zh-CN'
            $zhTitle = $window.Title
            if ($zhTitle -eq $enTitle -or [string]::IsNullOrWhiteSpace($zhTitle)) { throw "ZH title did not switch: $zhTitle" }

            # 2. All 4 presets + dependency locks + dash_tracking disable on off
            $presetsChecked = New-Object System.Collections.Generic.List[string]
            foreach ($pName in @('recommended', 'full_suite', 'combat_only', 'dash_only')) {
                Set-UiFeatures -Features (Get-Nioh3PresetFeatures -PresetId $pName)
                $curUi = Get-CurrentUiFeatures
                $matchedNow = Get-Nioh3MatchingPresetId -Features $curUi
                if ($matchedNow -ne $pName) { throw "Preset $pName did not round-trip (got $matchedNow)" }
                if ($pName -eq 'full_suite' -and (Get-Ctrl 'chkActiveSlots').IsEnabled) { throw 'full_suite must lock chkActiveSlots' }
                if ($pName -eq 'dash_only' -and -not (Get-Ctrl 'chkActiveSlots').IsEnabled) { throw 'dash_only must unlock chkActiveSlots' }
                $presetsChecked.Add($pName)
            }
            Set-ComboByTag -Combo (Get-Ctrl 'cmbDashSkates') -TagValue 'off'
            Update-LiveSelectionSummary
            if ((Get-Ctrl 'cmbDashTracking').IsEnabled) { throw 'cmbDashTracking must disable when dash_skates=off' }
            Set-UiFeatures -Features (Get-Nioh3PresetFeatures -PresetId 'recommended')
            if (-not (Get-Ctrl 'cmbDashTracking').IsEnabled) { throw 'cmbDashTracking must re-enable when dash_skates=full' }

            # 3. 3-state chkCombatMaster sync
            (Get-Ctrl 'chkCombatIai01').IsChecked = $false
            Update-CombatMasterCheckbox
            if ($null -ne (Get-Ctrl 'chkCombatMaster').IsChecked) { throw 'chkCombatMaster should be indeterminate ($null)' }
            (Get-Ctrl 'chkCombatIai01').IsChecked = $true
            Update-CombatMasterCheckbox
            if ((Get-Ctrl 'chkCombatMaster').IsChecked -ne $true) { throw 'chkCombatMaster should be checked ($true)' }

            # 4. Hover/select inspector updates
            foreach ($fk in @('active_slots', 'dash_tracking', 'perf_opt', 'katana_d12', 'samurai_splitstaff')) {
                Show-FeatureInspector -FeatureKey $fk
                if ([string]::IsNullOrWhiteSpace((Get-Ctrl 'txtInspDesc').Text)) { throw "Empty inspector desc for $fk" }
            }

            # 5. Switch across all 3 tabs + reload tuning + render diagnostics
            $tabCtrl = Get-Ctrl 'tabMain'
            foreach ($idx in @(0, 1, 2, 0)) {
                $tabCtrl.SelectedIndex = $idx
                $window.Dispatcher.Invoke([Action]{}, [System.Windows.Threading.DispatcherPriority]::Background)
            }
            Load-TuningTabFromGameDir
            Render-InspectionStatus

            $script:SmokeTestResult = [ordered]@{
                ok              = $true
                gui_smoke_test  = 'passed'
                game_dir        = (Get-Ctrl 'txtGameDir').Text
                en_title        = $enTitle
                zh_title        = $zhTitle
                presets_checked = @($presetsChecked.ToArray())
                tabs_checked    = $tabCtrl.Items.Count
                final_locale    = $script:CurrentLocale
            }
        }
        catch {
            $script:SmokeTestError = $_.Exception.Message + "`r`n" + $_.ScriptStackTrace
        }
        finally {
            $window.Close()
        }
    })
    [void]$window.ShowDialog()
    if (-not [string]::IsNullOrEmpty($script:SmokeTestError)) {
        [Console]::Error.WriteLine($script:SmokeTestError)
        exit 1
    }
    Write-Output ($script:SmokeTestResult | ConvertTo-Json -Depth 5)
    exit 0
}

[void]$window.ShowDialog()
exit 0
}
catch {
    $errDetails = "Failed to start Nioh 3 Mod Manager GUI:`r`n`r`n" + $_.Exception.Message + "`r`n`r`n" + $_.ScriptStackTrace
    Show-Nioh3FatalGuiError -Message $errDetails
    exit 1
}
