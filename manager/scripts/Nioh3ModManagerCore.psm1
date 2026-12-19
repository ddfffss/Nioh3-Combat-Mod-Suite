#Requires -Version 5.1
Set-StrictMode -Version Latest

# =============================================================================
# Nioh3ModManagerCore.psm1 - Core Logic for Nioh3_ModSuite_v2.1.0
# Pure 7-bit ASCII source for 100% Windows PowerShell 5.1 locale safety.
# All UI strings are loaded from UTF-8 i18n JSON tables (zh-CN / en-US).
# =============================================================================

$script:ManagerVersion      = 'v2.1.0'
$script:SchemaVersion       = '2.0.0'
$script:TargetGameVersion   = '3.0.2.0'
$script:V301ExeSha256       = '1756A19A31BAD186C96E5E2FBEFD4513AEAAA83A428CCA127B1E742ADA4C19F2'
$script:V301ExeSize         = [int64]81250784
$script:BackupDirName       = 'archive_backup_v3.02_vanilla'
$script:LegacyBackupDirName = 'archive_backup_v2.02_vanilla'
$script:SteamValidateUrl    = 'steam://validate/3681010'
$script:ZhDropFolderName    = -join [char[]]@(0x524D, 0x7F6E)
$script:EnDropFolderName    = 'Prerequisites'
$script:NexusLflUrl         = 'https://www.nexusmods.com/nioh3/mods/90'
$script:GithubLoaderUrl     = 'https://github.com/kassent/NIOH3-Plugin-Loader'
$script:MuseBilibiliUrl     = 'https://space.bilibili.com/3706924560288576'

function Get-Nioh3PropValue {
    param(
        [Parameter(Mandatory = $false)][object]$Object,
        [Parameter(Mandatory = $true)][string]$Name,
        [Parameter(Mandatory = $false)][object]$Default = $null
    )
    if ($null -eq $Object) { return $Default }
    if ($Object -is [System.Collections.IDictionary]) {
        if ($Object.Contains($Name)) { return $Object[$Name] }
        return $Default
    }
    $prop = $Object.PSObject.Properties[$Name]
    if ($null -eq $prop) { return $Default }
    return $prop.Value
}

function ConvertTo-Nioh3CleanPath {
    param([string]$Path)
    if ([string]::IsNullOrWhiteSpace($Path)) { return '' }
    $cleaned = $Path.Trim().Trim('"').Trim("'").Trim()
    if ([string]::IsNullOrWhiteSpace($cleaned)) { return '' }
    try {
        $full = [System.IO.Path]::GetFullPath($cleaned)
        if ($full.Length -gt 3) { $full = $full.TrimEnd('\', '/') }
        return $full
    }
    catch {
        return $cleaned
    }
}

function Write-Nioh3Utf8Atomic {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][string]$Content
    )
    $parent = [System.IO.Path]::GetDirectoryName($Path)
    if (-not [string]::IsNullOrWhiteSpace($parent) -and -not [System.IO.Directory]::Exists($parent)) {
        [System.IO.Directory]::CreateDirectory($parent) | Out-Null
    }
    $tmp = $Path + '.tmp.' + [Guid]::NewGuid().ToString('N').Substring(0, 8)
    $utf8NoBom = New-Object System.Text.UTF8Encoding($false)
    try {
        [System.IO.File]::WriteAllText($tmp, $Content, $utf8NoBom)
        Move-Item -LiteralPath $tmp -Destination $Path -Force
    }
    finally {
        if ([System.IO.File]::Exists($tmp)) {
            Remove-Item -LiteralPath $tmp -Force -ErrorAction SilentlyContinue
        }
    }
}

function Write-Nioh3BytesAtomic {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][byte[]]$Bytes
    )
    $parent = [System.IO.Path]::GetDirectoryName($Path)
    if (-not [string]::IsNullOrWhiteSpace($parent) -and -not [System.IO.Directory]::Exists($parent)) {
        [System.IO.Directory]::CreateDirectory($parent) | Out-Null
    }
    $tmp = $Path + '.tmp.' + [Guid]::NewGuid().ToString('N').Substring(0, 8)
    try {
        [System.IO.File]::WriteAllBytes($tmp, $Bytes)
        Move-Item -LiteralPath $tmp -Destination $Path -Force
    }
    finally {
        if ([System.IO.File]::Exists($tmp)) {
            Remove-Item -LiteralPath $tmp -Force -ErrorAction SilentlyContinue
        }
    }
}

# -----------------------------------------------------------------------------
# Localization & Settings Persistence
# -----------------------------------------------------------------------------

function Get-Nioh3DefaultLocale {
    try {
        $uiName = [System.Globalization.CultureInfo]::CurrentUICulture.Name
        if ($uiName -like 'zh*') { return 'zh-CN' }
    }
    catch {
        # Fallback to en-US
    }
    return 'en-US'
}

function Resolve-Nioh3Locale {
    param([string]$Lang = 'auto')
    if ([string]::IsNullOrWhiteSpace($Lang) -or $Lang -ieq 'auto') {
        return Get-Nioh3DefaultLocale
    }
    $norm = $Lang.Trim().ToLowerInvariant()
    if ($norm -eq 'zh' -or $norm -like 'zh-*' -or $norm -eq 'cn') {
        return 'zh-CN'
    }
    if ($norm -eq 'en' -or $norm -like 'en-*') {
        return 'en-US'
    }
    return Get-Nioh3DefaultLocale
}

function Get-Nioh3LangCode {
    param([string]$Locale)
    $resolved = Resolve-Nioh3Locale -Lang $Locale
    if ($resolved -eq 'zh-CN') { return 'zh' }
    return 'en'
}

function Import-Nioh3I18n {
    param(
        [Parameter(Mandatory = $true)][string]$PackageRoot,
        [Parameter(Mandatory = $false)][string]$Locale = 'auto'
    )
    $resolved = Resolve-Nioh3Locale -Lang $Locale
    $i18nPath = [System.IO.Path]::Combine($PackageRoot, 'i18n', ($resolved + '.json'))
    if (-not [System.IO.File]::Exists($i18nPath)) {
        throw "i18n locale file not found: $i18nPath"
    }
    $raw = [System.IO.File]::ReadAllText($i18nPath, [System.Text.Encoding]::UTF8)
    return ($raw | ConvertFrom-Json)
}

function Get-Nioh3Text {
    param(
        [Parameter(Mandatory = $true)][object]$I18n,
        [Parameter(Mandatory = $true)][string]$Key,
        [Parameter(Mandatory = $false)][object[]]$FormatArgs = @()
    )
    $parts = $Key -split '\.'
    $cur = $I18n
    foreach ($p in $parts) {
        $cur = Get-Nioh3PropValue -Object $cur -Name $p -Default $null
        if ($null -eq $cur) {
            return ('[' + $Key + ']')
        }
    }
    $text = [string]$cur
    if ($null -ne $FormatArgs -and $FormatArgs.Count -gt 0) {
        try {
            return ([string]::Format($text, [object[]]$FormatArgs))
        }
        catch {
            return $text
        }
    }
    return $text
}

function Get-Nioh3ManagerSettings {
    param([Parameter(Mandatory = $true)][string]$PackageRoot)
    $path = Join-Path $PackageRoot 'manager_settings.json'
    $defaults = [ordered]@{
        schema_version        = $script:SchemaVersion
        language              = ''
        last_game_dir         = ''
        last_save_backup_dest = ''
    }
    if (-not [System.IO.File]::Exists($path)) {
        return [pscustomobject]$defaults
    }
    try {
        $raw = [System.IO.File]::ReadAllText($path, [System.Text.Encoding]::UTF8) | ConvertFrom-Json
        foreach ($k in @($defaults.Keys)) {
            $v = Get-Nioh3PropValue -Object $raw -Name $k -Default $null
            if ($null -ne $v) { $defaults[$k] = [string]$v }
        }
    }
    catch {
        # Return defaults on corrupted settings
    }
    return [pscustomobject]$defaults
}

function Save-Nioh3ManagerSettings {
    param(
        [Parameter(Mandatory = $true)][string]$PackageRoot,
        [Parameter(Mandatory = $true)][object]$Settings
    )
    $path = Join-Path $PackageRoot 'manager_settings.json'
    $payload = [ordered]@{
        schema_version        = $script:SchemaVersion
        language              = [string](Get-Nioh3PropValue -Object $Settings -Name 'language' -Default '')
        last_game_dir         = [string](Get-Nioh3PropValue -Object $Settings -Name 'last_game_dir' -Default '')
        last_save_backup_dest = [string](Get-Nioh3PropValue -Object $Settings -Name 'last_save_backup_dest' -Default '')
    }
    $json = $payload | ConvertTo-Json -Depth 4
    Write-Nioh3Utf8Atomic -Path $path -Content ($json + "`r`n")
    return $path
}

# -----------------------------------------------------------------------------
# Game Directory & Process Detection
# -----------------------------------------------------------------------------

function Test-Nioh3GameDirectory {
    param([string]$GameDir)
    $clean = ConvertTo-Nioh3CleanPath -Path $GameDir
    if ([string]::IsNullOrWhiteSpace($clean)) { return $false }
    if (-not [System.IO.Directory]::Exists($clean)) { return $false }
    $exePath = Join-Path $clean 'Nioh3.exe'
    $archiveDir = Join-Path $clean 'archive'
    return ([System.IO.File]::Exists($exePath) -and [System.IO.Directory]::Exists($archiveDir))
}

function Find-Nioh3GameDirectory {
    param(
        [string]$PreferredGameDir = '',
        [string]$PackageRoot = ''
    )
    if (-not [string]::IsNullOrWhiteSpace($PreferredGameDir)) {
        $cleaned = ConvertTo-Nioh3CleanPath -Path $PreferredGameDir
        if (Test-Nioh3GameDirectory -GameDir $cleaned) { return $cleaned }
    }

    if (-not [string]::IsNullOrWhiteSpace($PackageRoot)) {
        $pkgClean = ConvertTo-Nioh3CleanPath -Path $PackageRoot
        $parent1 = if (-not [string]::IsNullOrWhiteSpace($pkgClean)) { Split-Path -Parent $pkgClean } else { '' }
        $parent2 = if (-not [string]::IsNullOrWhiteSpace($parent1)) { Split-Path -Parent $parent1 } else { '' }
        foreach ($relCand in @($parent1, $pkgClean, $parent2)) {
            if (-not [string]::IsNullOrWhiteSpace($relCand) -and (Test-Nioh3GameDirectory -GameDir $relCand)) {
                return (ConvertTo-Nioh3CleanPath -Path $relCand)
            }
        }
    }

    $steamRoots = New-Object System.Collections.Generic.List[string]
    $regChecks = @(
        @{ Path = 'HKCU:\Software\Valve\Steam'; Name = 'SteamPath' },
        @{ Path = 'HKLM:\SOFTWARE\WOW6432Node\Valve\Steam'; Name = 'InstallPath' },
        @{ Path = 'HKLM:\SOFTWARE\Valve\Steam'; Name = 'InstallPath' }
    )
    foreach ($rc in $regChecks) {
        try {
            if (Test-Path -LiteralPath $rc.Path) {
                $item = Get-ItemProperty -LiteralPath $rc.Path -ErrorAction SilentlyContinue
                $val = [string](Get-Nioh3PropValue -Object $item -Name $rc.Name -Default '')
                if (-not [string]::IsNullOrWhiteSpace($val)) {
                    $normSteam = $val -replace '/', '\'
                    if (-not $steamRoots.Contains($normSteam)) { $steamRoots.Add($normSteam) }
                }
            }
        }
        catch {}
    }

    $libraryPaths = New-Object System.Collections.Generic.List[string]
    foreach ($sr in $steamRoots) {
        if (-not $libraryPaths.Contains($sr)) { $libraryPaths.Add($sr) }
        $vdfPath = [System.IO.Path]::Combine($sr, 'steamapps\libraryfolders.vdf')
        if ([System.IO.File]::Exists($vdfPath)) {
            try {
                $vdfText = [System.IO.File]::ReadAllText($vdfPath, [System.Text.Encoding]::UTF8)
                $vdfMatches = [regex]::Matches($vdfText, '"path"\s+"([^"]+)"')
                foreach ($m in $vdfMatches) {
                    $rawLib = ($m.Groups[1].Value -replace '\\\\', '\') -replace '/', '\'
                    if (-not [string]::IsNullOrWhiteSpace($rawLib) -and -not $libraryPaths.Contains($rawLib)) {
                        $libraryPaths.Add($rawLib)
                    }
                }
            }
            catch {}
        }
    }

    foreach ($lib in $libraryPaths) {
        $cand = [System.IO.Path]::Combine($lib, 'steamapps\common\Nioh3')
        if (Test-Nioh3GameDirectory -GameDir $cand) {
            return (ConvertTo-Nioh3CleanPath -Path $cand)
        }
    }

    try {
        foreach ($di in [System.IO.DriveInfo]::GetDrives()) {
            if ($di.DriveType -eq [System.IO.DriveType]::Fixed -and $di.IsReady) {
                $rootName = $di.RootDirectory.FullName
                if ($rootName -match '^[C-Zc-z]:\\$') {
                    foreach ($rel in @('SteamLibrary\steamapps\common\Nioh3', 'Program Files (x86)\Steam\steamapps\common\Nioh3')) {
                        $cand = [System.IO.Path]::Combine($rootName, $rel)
                        if (Test-Nioh3GameDirectory -GameDir $cand) {
                            return (ConvertTo-Nioh3CleanPath -Path $cand)
                        }
                    }
                }
            }
        }
    }
    catch {}

    return ''
}

function Test-Nioh3ProcessRunning {
    $procs = @(Get-Process -Name 'Nioh3' -ErrorAction SilentlyContinue)
    return ($procs.Count -gt 0)
}

# -----------------------------------------------------------------------------
# Hashing & PE64 Inspection
# -----------------------------------------------------------------------------

function Get-Nioh3BytesSha256 {
    param([Parameter(Mandatory = $true)][byte[]]$Bytes)
    $sha = [System.Security.Cryptography.SHA256]::Create()
    try {
        $hash = $sha.ComputeHash($Bytes)
        return ([System.BitConverter]::ToString($hash) -replace '-', '').ToUpperInvariant()
    }
    finally {
        $sha.Dispose()
    }
}

function Get-Nioh3FileSha256 {
    param([Parameter(Mandatory = $true)][string]$Path)
    if (-not [System.IO.File]::Exists($Path)) {
        throw "File does not exist for SHA-256: $Path"
    }
    $sha = [System.Security.Cryptography.SHA256]::Create()
    $stream = $null
    try {
        $stream = [System.IO.File]::Open($Path, [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read, [System.IO.FileShare]::ReadWrite)
        $hash = $sha.ComputeHash($stream)
        return ([System.BitConverter]::ToString($hash) -replace '-', '').ToUpperInvariant()
    }
    finally {
        if ($null -ne $stream) { $stream.Dispose() }
        $sha.Dispose()
    }
}

function Test-Nioh3Pe64Bytes {
    param([byte[]]$Bytes)
    if ($null -eq $Bytes -or $Bytes.Length -lt 0x40) { return $false }
    if ($Bytes[0] -ne 0x4D -or $Bytes[1] -ne 0x5A) { return $false }
    $peOff = [System.BitConverter]::ToInt32($Bytes, 0x3C)
    if ($peOff -lt 0 -or ($peOff + 0x1A) -gt $Bytes.Length) { return $false }
    if ($Bytes[$peOff] -ne 0x50 -or $Bytes[$peOff + 1] -ne 0x45 -or $Bytes[$peOff + 2] -ne 0 -or $Bytes[$peOff + 3] -ne 0) {
        return $false
    }
    $machine = [System.BitConverter]::ToUInt16($Bytes, $peOff + 4)
    $optMagic = [System.BitConverter]::ToUInt16($Bytes, $peOff + 24)
    return (($machine -eq 0x8664) -and ($optMagic -eq 0x020B))
}

function Test-Nioh3Pe64File {
    param([string]$Path)
    if (-not [System.IO.File]::Exists($Path)) { return $false }
    try {
        $fs = [System.IO.File]::Open($Path, [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read, [System.IO.FileShare]::ReadWrite)
        try {
            $len = [Math]::Min([int]$fs.Length, 4096)
            $buf = New-Object byte[] $len
            $read = $fs.Read($buf, 0, $len)
            if ($read -lt 0x40) { return $false }
            return (Test-Nioh3Pe64Bytes -Bytes $buf)
        }
        finally {
            $fs.Dispose()
        }
    }
    catch {
        return $false
    }
}

# -----------------------------------------------------------------------------
# Presets, Feature Dependency Enforcement & Selection JSON Contract
# -----------------------------------------------------------------------------

function Get-Nioh3PresetFeatures {
    param(
        [Parameter(Mandatory = $true)]
        [ValidateSet('recommended', 'full_suite', 'combat_only', 'dash_only')]
        [string]$PresetId
    )

    switch ($PresetId) {
        'recommended' {
            return [ordered]@{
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
        }
        'full_suite' {
            $f = Get-Nioh3PresetFeatures -PresetId 'recommended'
            $f['katana_d12'] = $true
            $f['samurai_splitstaff'] = $true
            return $f
        }
        'combat_only' {
            $f = Get-Nioh3PresetFeatures -PresetId 'recommended'
            $f['yokai_suite'] = $false
            $f['style_meter'] = $false
            return $f
        }
        'dash_only' {
            return [ordered]@{
                active_slots       = $false
                dash_skates_mode   = 'full'
                dash_tracking_mode = 'strong_heavy'
                combat_iai01       = $false
                combat_recoil2     = $false
                combat_preinput    = $false
                combat_guard_dash  = $false
                ki_pulse_sound     = $false
                ki_pulse_visual    = $false
                human_down         = 'off'
                yokai_suite        = $false
                style_meter        = $false
                living99_observe   = $false
                katana_d12         = $false
                samurai_splitstaff = $false
                perf_opt_mode      = 'off'
            }
        }
    }
}

function Resolve-Nioh3FeatureDependencies {
    param([Parameter(Mandatory = $true)][object]$Features)

    $base = Get-Nioh3PresetFeatures -PresetId 'recommended'
    $norm = [ordered]@{}
    foreach ($k in @($base.Keys)) {
        $v = Get-Nioh3PropValue -Object $Features -Name $k -Default $base[$k]
        if ($base[$k] -is [bool]) {
            $norm[$k] = [bool]$v
        }
        else {
            $norm[$k] = [string]$v
        }
    }

    if ($norm['dash_skates_mode'] -notin @('full', 'balanced', 'off')) {
        $norm['dash_skates_mode'] = 'full'
    }
    if ($norm['dash_tracking_mode'] -notin @('strong_heavy', 'low_all', 'vanilla_all')) {
        $norm['dash_tracking_mode'] = 'strong_heavy'
    }
    if ($norm['human_down'] -notin @('v5', 'v4', 'off')) {
        $norm['human_down'] = 'v5'
    }
    if ($norm['perf_opt_mode'] -notin @('ExtremeHQ', 'BalancedHQ', 'PureArch', 'Performance', 'off')) {
        $norm['perf_opt_mode'] = 'ExtremeHQ'
    }

    $autoEnforcedActive = $false
    if ($norm['katana_d12'] -or $norm['samurai_splitstaff']) {
        if (-not $norm['active_slots']) {
            $autoEnforcedActive = $true
        }
        $norm['active_slots'] = $true
    }

    $needsLoose = ($norm['yokai_suite'] -or $norm['katana_d12'] -or $norm['samurai_splitstaff'] -or $norm['ki_pulse_sound'] -or $norm['ki_pulse_visual'])
    $needsDll = ($needsLoose -or $norm['active_slots'] -or $norm['style_meter'] -or $norm['living99_observe'] -or ($norm['perf_opt_mode'] -ne 'off'))
    $hasExp = ($norm['katana_d12'] -or $norm['samurai_splitstaff'])

    return [pscustomobject]@{
        Features                 = $norm
        AutoEnforcedActiveSlots  = $autoEnforcedActive
        ActiveSlotsLocked        = $hasExp
        NeedsPluginLoader        = $needsDll
        NeedsLooseFileLoader     = $needsLoose
        HasExperimentalSaveRisk  = $hasExp
    }
}

function New-Nioh3SelectionDocument {
    param(
        [Parameter(Mandatory = $true)][object]$Features,
        [Parameter(Mandatory = $false)][string]$Language = 'auto'
    )
    $resolved = Resolve-Nioh3FeatureDependencies -Features $Features
    $langNorm = if ($Language -in @('zh', 'en', 'auto')) { $Language } else { Get-Nioh3LangCode -Locale $Language }
    return [ordered]@{
        schema_version = $script:SchemaVersion
        language       = $langNorm
        features       = $resolved.Features
    }
}

function Get-Nioh3MatchingPresetId {
    param([Parameter(Mandatory = $true)][object]$Features)
    $norm = (Resolve-Nioh3FeatureDependencies -Features $Features).Features
    foreach ($presetId in @('recommended', 'full_suite', 'combat_only', 'dash_only')) {
        $preset = Get-Nioh3PresetFeatures -PresetId $presetId
        $same = $true
        foreach ($k in @($preset.Keys)) {
            if ($norm[$k] -ne $preset[$k]) {
                $same = $false
                break
            }
        }
        if ($same) { return $presetId }
    }
    return 'custom'
}

function Test-Nioh3ExperimentalTransition {
    param(
        [Parameter(Mandatory = $false)][object]$PreviousFeatures = $null,
        [Parameter(Mandatory = $true)][object]$NextFeatures
    )
    $prevKatana = [bool](Get-Nioh3PropValue -Object $PreviousFeatures -Name 'katana_d12' -Default $false)
    $prevStaff  = [bool](Get-Nioh3PropValue -Object $PreviousFeatures -Name 'samurai_splitstaff' -Default $false)
    $nextKatana = [bool](Get-Nioh3PropValue -Object $NextFeatures -Name 'katana_d12' -Default $false)
    $nextStaff  = [bool](Get-Nioh3PropValue -Object $NextFeatures -Name 'samurai_splitstaff' -Default $false)

    $enabling = New-Object System.Collections.Generic.List[string]
    $disabling = New-Object System.Collections.Generic.List[string]

    if ($nextKatana -and -not $prevKatana) { $enabling.Add('katana_d12') }
    if ($nextStaff -and -not $prevStaff)   { $enabling.Add('samurai_splitstaff') }
    if (-not $nextKatana -and $prevKatana) { $disabling.Add('katana_d12') }
    if (-not $nextStaff -and $prevStaff)   { $disabling.Add('samurai_splitstaff') }

    $needsGuard = ($enabling.Count -gt 0) -or ($disabling.Count -gt 0) -or $nextKatana -or $nextStaff
    return [pscustomobject]@{
        NeedsGuard = $needsGuard
        Enabling   = @($enabling.ToArray())
        Disabling  = @($disabling.ToArray())
        AnyActive  = ($nextKatana -or $nextStaff)
    }
}

# -----------------------------------------------------------------------------
# Comment-Preserving & Unknown-Key-Preserving INI Engine
# NEVER touches YokaiMorphRevival_loadout.json!
# -----------------------------------------------------------------------------

function Read-Nioh3IniFile {
    param([Parameter(Mandatory = $true)][string]$Path)
    $sections = [ordered]@{}
    if (-not [System.IO.File]::Exists($Path)) {
        return $sections
    }
    $text = [System.IO.File]::ReadAllText($Path, [System.Text.Encoding]::UTF8)
    $lines = $text -split '\r?\n'
    $curSec = ''
    foreach ($line in $lines) {
        $trim = $line.Trim()
        if ([string]::IsNullOrWhiteSpace($trim) -or $trim.StartsWith(';') -or $trim.StartsWith('#')) {
            continue
        }
        if ($trim -match '^\[([^\]]+)\]\s*$') {
            $curSec = $Matches[1].Trim()
            if (-not $sections.Contains($curSec)) {
                $sections[$curSec] = [ordered]@{}
            }
            continue
        }
        $eqIdx = $line.IndexOf('=')
        if ($eqIdx -gt 0) {
            $k = $line.Substring(0, $eqIdx).Trim()
            $v = $line.Substring($eqIdx + 1).Trim()
            if (-not $sections.Contains($curSec)) {
                $sections[$curSec] = [ordered]@{}
            }
            $sections[$curSec][$k] = $v
        }
    }
    return $sections
}

function Get-Nioh3IniValue {
    param(
        [Parameter(Mandatory = $true)][System.Collections.IDictionary]$IniData,
        [Parameter(Mandatory = $true)][string[]]$Sections,
        [Parameter(Mandatory = $true)][string]$Key,
        [Parameter(Mandatory = $false)][string]$Default = ''
    )
    foreach ($secName in $Sections) {
        foreach ($existingSec in @($IniData.Keys)) {
            if ($existingSec -ieq $secName) {
                $map = $IniData[$existingSec]
                foreach ($existingKey in @($map.Keys)) {
                    if ($existingKey -ieq $Key) {
                        return [string]$map[$existingKey]
                    }
                }
            }
        }
    }
    return $Default
}

function Update-Nioh3IniFile {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][System.Collections.IDictionary]$Updates
    )
    $leaf = [System.IO.Path]::GetFileName($Path)
    if ($leaf -imatch 'loadout\.json$') {
        throw "Safety refusal: Update-Nioh3IniFile will never modify $leaf"
    }

    $nl = "`r`n"
    $lines = New-Object System.Collections.Generic.List[string]
    if ([System.IO.File]::Exists($Path)) {
        $raw = [System.IO.File]::ReadAllText($Path, [System.Text.Encoding]::UTF8)
        if ($raw.Contains("`n") -and -not $raw.Contains("`r`n")) {
            $nl = "`n"
        }
        $split = $raw -split '\r?\n'
        # Drop single trailing empty split if file ended with newline
        $count = $split.Length
        if ($count -gt 0 -and $split[$count - 1] -eq '') { $count-- }
        for ($i = 0; $i -lt $count; $i++) {
            $lines.Add($split[$i])
        }
    }

    # Track remaining keys to write per section (case-insensitive lookup)
    $pendingBySec = [ordered]@{}
    foreach ($secKey in @($Updates.Keys)) {
        $secMap = [ordered]@{}
        $inner = $Updates[$secKey]
        foreach ($k in @($inner.Keys)) {
            $secMap[$k] = [string]$inner[$k]
        }
        $pendingBySec[$secKey] = $secMap
    }

    $outLines = New-Object System.Collections.Generic.List[string]
    $currentSecKey = $null

    $flushPendingForSection = {
        param([string]$secName)
        if ([string]::IsNullOrEmpty($secName) -or -not $pendingBySec.Contains($secName)) { return }
        $rem = $pendingBySec[$secName]
        if ($rem.Count -eq 0) { return }
        # Insert before trailing blank lines of the section so formatting stays tidy
        $trailingBlanks = New-Object System.Collections.Generic.List[string]
        while ($outLines.Count -gt 0 -and [string]::IsNullOrWhiteSpace($outLines[$outLines.Count - 1])) {
            $trailingBlanks.Add($outLines[$outLines.Count - 1])
            $outLines.RemoveAt($outLines.Count - 1)
        }
        foreach ($rk in @($rem.Keys)) {
            $outLines.Add($rk + '=' + $rem[$rk])
        }
        $rem.Clear()
        for ($bi = $trailingBlanks.Count - 1; $bi -ge 0; $bi--) {
            $outLines.Add($trailingBlanks[$bi])
        }
    }

    foreach ($line in $lines) {
        $trim = $line.Trim()
        if ($trim -match '^\[([^\]]+)\]\s*$') {
            $secTitle = $Matches[1].Trim()
            if ($null -ne $currentSecKey) {
                & $flushPendingForSection $currentSecKey
            }
            $matchedPending = $null
            foreach ($pk in @($pendingBySec.Keys)) {
                if ($pk -ieq $secTitle) {
                    $matchedPending = $pk
                    break
                }
            }
            $currentSecKey = $matchedPending
            $outLines.Add($line)
            continue
        }

        if ($null -ne $currentSecKey -and -not [string]::IsNullOrWhiteSpace($trim) -and -not $trim.StartsWith(';') -and -not $trim.StartsWith('#')) {
            $eqIdx = $line.IndexOf('=')
            if ($eqIdx -gt 0) {
                $lhsRaw = $line.Substring(0, $eqIdx)
                $keyName = $lhsRaw.Trim()
                $secMap = $pendingBySec[$currentSecKey]
                $matchedKey = $null
                foreach ($pk in @($secMap.Keys)) {
                    if ($pk -ieq $keyName) {
                        $matchedKey = $pk
                        break
                    }
                }
                if ($null -ne $matchedKey) {
                    $leadingWs = ''
                    if ($lhsRaw -match '^(\s*)') { $leadingWs = $Matches[1] }
                    $outLines.Add($leadingWs + $keyName + '=' + $secMap[$matchedKey])
                    $secMap.Remove($matchedKey)
                    continue
                }
            }
        }
        $outLines.Add($line)
    }

    if ($null -ne $currentSecKey) {
        & $flushPendingForSection $currentSecKey
    }

    # Append any new sections not previously present
    foreach ($secKey in @($pendingBySec.Keys)) {
        $rem = $pendingBySec[$secKey]
        if ($rem.Count -gt 0) {
            if ($outLines.Count -gt 0 -and -not [string]::IsNullOrWhiteSpace($outLines[$outLines.Count - 1])) {
                $outLines.Add('')
            }
            $outLines.Add('[' + $secKey + ']')
            foreach ($rk in @($rem.Keys)) {
                $outLines.Add($rk + '=' + $rem[$rk])
            }
            $rem.Clear()
        }
    }

    $finalText = ($outLines.ToArray() -join $nl) + $nl
    Write-Nioh3Utf8Atomic -Path $Path -Content $finalText
}

function Get-Nioh3DefaultYmrIniContent {
    param([string]$Language = 'auto')
    return @"
; =============================================================================
; YokaiMorphRevival.dll v4.1.1-v2 Configuration (Nioh 3 Steam v3.0.2.0 DLC2)
; Your Shrine dual-style 6-core loadout is persisted separately in:
;   plugins\YokaiMorphRevival_loadout.json (NEVER overwritten by Mod Manager)
; =============================================================================

[General]
Enabled=1
Language=$Language

; Combat & Soul Core Balance
YokaiMatchNativeCost=1
EnableSoulCoreStatScaling=1
SoulCoreStatScaleMin=0.75
SoulCoreStatScaleMax=3.50
MorphDamageMultiplier=0.50
ReiryokuCostScale=1.0
ReiryokuGainBonusScale=1.0
EnableSuperArmor=1
EnableGrabImmunity=1
EnableMorphVfx=1
EnableMorphSteering=1
SteerRateDegPerSec=180.0
MorphTimeoutSec=10.0
KashaLifeDrainPct=0.08
BurstCostInt=15
BurstCounterBruteDR=0.50
UltGsCostInt=100
ClassicGsCostScale=1.0
TalismanKiPulseCancelEnabled=1

; DX12 Overlay & Combat HUD
EnableOverlayUI=1
EnableCombatHud=1
EnableShrineMenu=1
EnableShrineR3Fallback=1
DefaultFilterRefinedOnly=1
HudOrbAnchorX=0.3935
HudOrbAnchorY=0.8954
HudOrbScale=1.0
HudShowOrbLabels=0
HudOffsetX=0.0
HudOffsetY=0.0

; Gamepad Aim & KBM Conflict-Free Controls
AimMode=DoubleTapLT_Or_LTL3
AimDoubleTapWindowMs=280
UseLegacyV2Keybinds=0
EnableKbmLAltRemap=1
KbmYokaiModKey=LAlt
KbmSlot1Key=Q
KbmSlot2Key=E
KbmSlot3Key=M4
KbmBurstKey=F
KbmUltGsKey=M5
KbmShrineMenuKey=L

; Diagnostics
EnableDebugLog=0
LogFirstNMorphs=200
EnableVanillaSealWatchdog=0

[Features]
; Runtime Feature Toggles (v2.0.0-beta2; takes precedence over legacy [General] keys)
EnableYokaiMorph=1
EnableBurstCounter=1
EnableGuardianSpirit=1
EnableStyleMeter=1
EnableLiving99Observe=0
"@
}

function Get-Nioh3DefaultUssIniContent {
    return @"
; =============================================================================
; UnrestrictedSkillSlots.dll v2.0.0-beta2 Configuration (Nioh 3 Steam v3.0.2.0)
; =============================================================================

[General]
Enabled=1
EnableSkillScroll=1
EnableDebugLog=0
LogFirstN=0
"@
}

function Reset-Nioh3PluginInis {
    param(
        [Parameter(Mandatory = $true)][string]$GameDir,
        [Parameter(Mandatory = $false)][string]$Language = 'auto'
    )
    $pluginsDir = Join-Path $GameDir 'plugins'
    if (-not [System.IO.Directory]::Exists($pluginsDir)) {
        [System.IO.Directory]::CreateDirectory($pluginsDir) | Out-Null
    }
    $stamp = Get-Date -Format 'yyyyMMdd_HHmmss'
    $backups = New-Object System.Collections.Generic.List[string]

    $ymrPath = Join-Path $pluginsDir 'YokaiMorphRevival.ini'
    if ([System.IO.File]::Exists($ymrPath)) {
        $bak = $ymrPath + '.bak.' + $stamp
        Copy-Item -LiteralPath $ymrPath -Destination $bak -Force
        $backups.Add($bak)
    }
    Write-Nioh3Utf8Atomic -Path $ymrPath -Content (Get-Nioh3DefaultYmrIniContent -Language $Language)

    $ussPath = Join-Path $pluginsDir 'UnrestrictedSkillSlots.ini'
    if ([System.IO.File]::Exists($ussPath)) {
        $bak = $ussPath + '.bak.' + $stamp
        Copy-Item -LiteralPath $ussPath -Destination $bak -Force
        $backups.Add($bak)
    }
    Write-Nioh3Utf8Atomic -Path $ussPath -Content (Get-Nioh3DefaultUssIniContent)

    return [pscustomobject]@{
        BackupFiles = @($backups.ToArray())
        Written     = @($ymrPath, $ussPath)
    }
}

# -----------------------------------------------------------------------------
# Prerequisite Validation & Safe LooseFileLoader Archive Importer
# -----------------------------------------------------------------------------

function Find-Nioh3DropFolderLooseSource {
    param(
        [Parameter(Mandatory = $true)][string]$PackageRoot,
        [Parameter(Mandatory = $false)][string]$ExplicitPath = ''
    )
    if (-not [string]::IsNullOrWhiteSpace($ExplicitPath)) {
        $clean = ConvertTo-Nioh3CleanPath -Path $ExplicitPath
        $item = Get-Item -LiteralPath $clean -Force -ErrorAction Stop
        if (-not $item.PSIsContainer) { return $item.FullName }
        $dirs = @($item.FullName)
    }
    else {
        $dirs = @(
            (Join-Path $PackageRoot $script:ZhDropFolderName),
            (Join-Path $PackageRoot $script:EnDropFolderName)
        )
    }

    $candidates = New-Object System.Collections.Generic.List[string]
    foreach ($dir in $dirs) {
        if (-not [System.IO.Directory]::Exists($dir)) { continue }
        foreach ($f in [System.IO.Directory]::GetFiles($dir)) {
            $fn = [System.IO.Path]::GetFileName($f)
            $ext = [System.IO.Path]::GetExtension($f).ToLowerInvariant()
            if ($fn -ieq 'LooseFileLoader.dll' -or $ext -in @('.zip', '.7z', '.rar')) {
                if (-not $candidates.Contains($f)) { $candidates.Add($f) }
            }
        }
        $nested = [System.IO.Path]::Combine($dir, 'plugins\LooseFileLoader.dll')
        if ([System.IO.File]::Exists($nested) -and -not $candidates.Contains($nested)) {
            $candidates.Add($nested)
        }
    }

    if ($candidates.Count -gt 1) {
        throw "Multiple LooseFileLoader candidates found; keep only one trusted archive or DLL."
    }
    if ($candidates.Count -eq 1) { return $candidates[0] }
    if (-not [string]::IsNullOrWhiteSpace($ExplicitPath)) {
        throw "No LooseFileLoader.dll or archive found in specified path: $ExplicitPath"
    }
    return ''
}

function Read-Nioh3LimitedStream {
    param([System.IO.Stream]$Stream, [int]$Limit)
    $mem = New-Object System.IO.MemoryStream
    try {
        $buf = New-Object byte[] 65536
        while (($n = $Stream.Read($buf, 0, $buf.Length)) -gt 0) {
            if (($mem.Length + $n) -gt $Limit) {
                throw "Archive entry exceeds safety size limit ($Limit bytes)."
            }
            $mem.Write($buf, 0, $n)
        }
        return ,$mem.ToArray()
    }
    finally {
        $mem.Dispose()
    }
}

function Read-Nioh3TarMember {
    param([string]$ArchivePath, [string]$Member = '')
    $tar = Join-Path ([Environment]::SystemDirectory) 'tar.exe'
    if (-not [System.IO.File]::Exists($tar)) {
        throw 'Windows system tar.exe not found; extract LooseFileLoader.dll manually and import the DLL.'
    }
    $p = New-Object System.Diagnostics.Process
    $p.StartInfo.FileName = $tar
    if ([string]::IsNullOrEmpty($Member)) {
        $p.StartInfo.Arguments = '-tf "' + $ArchivePath + '"'
    }
    else {
        if ($Member -notmatch '^[\p{L}\d _./+\-]+$') {
            throw 'Archive member path contains unsupported characters; extract LooseFileLoader.dll manually.'
        }
        $p.StartInfo.Arguments = '-xOf "' + $ArchivePath + '" -- "' + $Member + '"'
    }
    $p.StartInfo.UseShellExecute = $false
    $p.StartInfo.CreateNoWindow = $true
    $p.StartInfo.RedirectStandardInput = $true
    $p.StartInfo.RedirectStandardOutput = $true
    $p.StartInfo.RedirectStandardError = $true
    $started = $false
    try {
        $started = $p.Start()
        $p.StandardInput.Close()
        $stderrTask = $p.StandardError.ReadToEndAsync()
        $limit = if ([string]::IsNullOrEmpty($Member)) { 131072 } else { 16777216 }
        $bytes = Read-Nioh3LimitedStream -Stream $p.StandardOutput.BaseStream -Limit $limit
        if (-not $p.WaitForExit(10000) -or $p.ExitCode -ne 0 -or $stderrTask.IsFaulted) {
            throw 'Unable to read archive via system tar.exe; extract LooseFileLoader.dll manually.'
        }
        return ,$bytes
    }
    finally {
        if ($started -and -not $p.HasExited) { $p.Kill() }
        $p.Dispose()
    }
}

function Read-Nioh3LooseLoaderBytes {
    param([Parameter(Mandatory = $true)][string]$SourcePath)
    $clean = ConvertTo-Nioh3CleanPath -Path $SourcePath
    if ([System.IO.Directory]::Exists($clean)) {
        $found = Find-Nioh3DropFolderLooseSource -PackageRoot $clean -ExplicitPath $clean
        $clean = $found
    }
    if (-not [System.IO.File]::Exists($clean)) {
        throw "Source file does not exist: $clean"
    }
    $fi = Get-Item -LiteralPath $clean -Force
    if ($fi.Length -gt 33554432) {
        throw "File is larger than 32 MB; verify you selected the official Loose File Loader package."
    }

    $ext = [System.IO.Path]::GetExtension($clean).ToLowerInvariant()
    $bytes = $null
    if ($ext -eq '.zip') {
        Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
        $zip = [System.IO.Compression.ZipFile]::OpenRead($clean)
        try {
            $entries = @($zip.Entries | Where-Object { $_.FullName -imatch '(^|[\\/])LooseFileLoader\.dll$' })
            if ($entries.Count -ne 1 -or $entries[0].Length -gt 16777216) {
                throw 'Archive must contain exactly one LooseFileLoader.dll (<= 16 MB).'
            }
            $s = $entries[0].Open()
            try { $bytes = Read-Nioh3LimitedStream -Stream $s -Limit 16777216 }
            finally { $s.Dispose() }
        }
        finally {
            $zip.Dispose()
        }
    }
    elseif ($ext -in @('.7z', '.rar')) {
        $listBytes = Read-Nioh3TarMember -ArchivePath $clean
        $listText = [System.Text.Encoding]::UTF8.GetString($listBytes)
        $names = @($listText -split '\r?\n' | Where-Object { $_ -imatch '(^|/)LooseFileLoader\.dll$' })
        if ($names.Count -ne 1) {
            throw 'Archive must contain exactly one LooseFileLoader.dll.'
        }
        $bytes = Read-Nioh3TarMember -ArchivePath $clean -Member $names[0]
    }
    elseif ([System.IO.Path]::GetFileName($clean) -ieq 'LooseFileLoader.dll') {
        if ($fi.Length -gt 16777216) { throw 'LooseFileLoader.dll exceeds 16 MB limit.' }
        $bytes = [System.IO.File]::ReadAllBytes($clean)
    }
    else {
        throw 'Please select LooseFileLoader.dll or a ZIP / 7z / RAR archive.'
    }

    $ascii = [System.Text.Encoding]::ASCII.GetString($bytes)
    if (-not (Test-Nioh3Pe64Bytes -Bytes $bytes) -or
        -not $ascii.Contains('nioh3_plugin_initialize') -or
        -not $ascii.Contains('LooseFileLoader') -or
        -not $ascii.Contains('EnableAssetLoadingLog')) {
        throw 'Selected file is not a valid 64-bit LooseFileLoader.dll (failed PE64 or signature check).'
    }

    return [pscustomobject]@{
        Bytes  = $bytes
        Sha256 = (Get-Nioh3BytesSha256 -Bytes $bytes)
        Source = $clean
    }
}

function Import-Nioh3LooseFileLoader {
    param(
        [Parameter(Mandatory = $true)][string]$GameDir,
        [Parameter(Mandatory = $true)][string]$SourcePath,
        [switch]$SkipProcessCheck
    )
    if (-not (Test-Nioh3GameDirectory -GameDir $GameDir)) {
        throw "Invalid Nioh 3 game directory: $GameDir"
    }
    if (-not $SkipProcessCheck -and (Test-Nioh3ProcessRunning)) {
        throw 'Nioh3.exe is currently running. Close the game first.'
    }

    $parsed = Read-Nioh3LooseLoaderBytes -SourcePath $SourcePath
    $pluginsDir = Join-Path $GameDir 'plugins'
    if (-not [System.IO.Directory]::Exists($pluginsDir)) {
        [System.IO.Directory]::CreateDirectory($pluginsDir) | Out-Null
    }
    $dllDest = Join-Path $pluginsDir 'LooseFileLoader.dll'
    Write-Nioh3BytesAtomic -Path $dllDest -Bytes $parsed.Bytes

    $iniDest = Join-Path $pluginsDir 'LooseFileLoader.ini'
    $iniCreated = $false
    if (-not [System.IO.File]::Exists($iniDest)) {
        $defaultLflIni = "[General]`r`nEnableAssetLoadingLog=0`r`n"
        Write-Nioh3Utf8Atomic -Path $iniDest -Content $defaultLflIni
        $iniCreated = $true
    }

    return [pscustomobject]@{
        DllPath    = $dllDest
        IniPath    = $iniDest
        IniCreated = $iniCreated
        Sha256     = $parsed.Sha256
        Source     = $parsed.Source
    }
}

# -----------------------------------------------------------------------------
# Composer CLI Discovery, Inspection, Apply, Restore & Save Backup/Verify
# -----------------------------------------------------------------------------

function Resolve-Nioh3ComposerPaths {
    param(
        [Parameter(Mandatory = $true)][string]$PackageRoot,
        [Parameter(Mandatory = $false)][string]$ComposerPath = '',
        [Parameter(Mandatory = $false)][string]$BankDir = '',
        [Parameter(Mandatory = $false)][string]$PrereqDir = ''
    )

    $resolvedComposer = ''
    if (-not [string]::IsNullOrWhiteSpace($ComposerPath) -and [System.IO.File]::Exists($ComposerPath)) {
        $resolvedComposer = ConvertTo-Nioh3CleanPath -Path $ComposerPath
    }
    else {
        $parent = Split-Path -Parent $PackageRoot
        $candidates = @(
            (Join-Path $PackageRoot 'bin\Nioh3ModComposer.exe'),
            (Join-Path $PackageRoot 'scripts\Nioh3ModComposer.exe'),
            (Join-Path $PackageRoot 'Nioh3ModComposer.exe'),
            (Join-Path $parent 'composer\build\Nioh3ModComposer.exe'),
            (Join-Path $parent 'composer\out\Nioh3ModComposer.exe'),
            (Join-Path $parent 'composer\Nioh3ModComposer.exe')
        )
        foreach ($c in $candidates) {
            if ([System.IO.File]::Exists($c)) {
                $resolvedComposer = ConvertTo-Nioh3CleanPath -Path $c
                break
            }
        }
    }

    $resolvedBank = ''
    if (-not [string]::IsNullOrWhiteSpace($BankDir) -and [System.IO.Directory]::Exists($BankDir)) {
        $resolvedBank = ConvertTo-Nioh3CleanPath -Path $BankDir
    }
    else {
        foreach ($b in @(
            (Join-Path $PackageRoot 'bank'),
            (Join-Path $PackageRoot 'payload\bank')
        )) {
            if ([System.IO.Directory]::Exists($b)) {
                $resolvedBank = ConvertTo-Nioh3CleanPath -Path $b
                break
            }
        }
    }

    $resolvedPrereq = ''
    if (-not [string]::IsNullOrWhiteSpace($PrereqDir) -and [System.IO.Directory]::Exists($PrereqDir)) {
        $resolvedPrereq = ConvertTo-Nioh3CleanPath -Path $PrereqDir
    }
    else {
        foreach ($p in @(
            (Join-Path $PackageRoot 'payload\prerequisites'),
            (Join-Path $PackageRoot 'prerequisites'),
            (Join-Path $PackageRoot 'bin\prerequisites')
        )) {
            if ([System.IO.Directory]::Exists($p)) {
                $resolvedPrereq = ConvertTo-Nioh3CleanPath -Path $p
                break
            }
        }
    }

    return [pscustomobject]@{
        ComposerPath = $resolvedComposer
        BankDir      = $resolvedBank
        PrereqDir    = $resolvedPrereq
    }
}

function Format-Nioh3ProcessArg {
    param([string]$Value)
    if ($Value -match '[\s"]') {
        $escaped = $Value -replace '(\\*)"', '$1$1\"'
        $escaped = $escaped -replace '(\\+)$', '$1$1'
        return ('"' + $escaped + '"')
    }
    return $Value
}

function Invoke-Nioh3Composer {
    param(
        [Parameter(Mandatory = $true)][string]$ComposerPath,
        [Parameter(Mandatory = $true)][string[]]$Arguments
    )
    if (-not [System.IO.File]::Exists($ComposerPath)) {
        throw "Nioh3ModComposer.exe not found: $ComposerPath"
    }
    $argLine = (@($Arguments) | ForEach-Object { Format-Nioh3ProcessArg -Value $_ }) -join ' '
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $ComposerPath
    $psi.Arguments = $argLine
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.StandardOutputEncoding = [System.Text.Encoding]::UTF8
    $psi.StandardErrorEncoding = [System.Text.Encoding]::UTF8

    $proc = New-Object System.Diagnostics.Process
    $proc.StartInfo = $psi
    try {
        [void]$proc.Start()
        $stdoutTask = $proc.StandardOutput.ReadToEndAsync()
        $stderrTask = $proc.StandardError.ReadToEndAsync()
        $proc.WaitForExit()
        $stdout = $stdoutTask.Result
        $stderr = $stderrTask.Result
        $parsedJson = $null
        if (-not [string]::IsNullOrWhiteSpace($stdout)) {
            try { $parsedJson = $stdout | ConvertFrom-Json } catch {}
        }
        return [pscustomobject]@{
            ExitCode = $proc.ExitCode
            Stdout   = $stdout
            Stderr   = $stderr
            Json     = $parsedJson
        }
    }
    finally {
        $proc.Dispose()
    }
}

function Get-Nioh3LogTailSummary {
    param([string]$LogPath)
    if (-not [System.IO.File]::Exists($LogPath)) {
        return ''
    }
    try {
        $lines = @([System.IO.File]::ReadAllLines($LogPath, [System.Text.Encoding]::UTF8))
        $nonEmpty = @($lines | Where-Object { -not [string]::IsNullOrWhiteSpace($_) })
        if ($nonEmpty.Count -eq 0) { return 'Log empty' }
        $last = $nonEmpty[$nonEmpty.Count - 1].Trim()
        if ($last.Length -gt 120) { $last = $last.Substring(0, 117) + '...' }
        return $last
    }
    catch {
        return 'Log unreadable'
    }
}

function Get-Nioh3InspectionReport {
    param(
        [Parameter(Mandatory = $false)][string]$GameDir = '',
        [Parameter(Mandatory = $true)][string]$PackageRoot,
        [Parameter(Mandatory = $false)][string]$ComposerPath = '',
        [Parameter(Mandatory = $false)][string]$BankDir = ''
    )

    $paths = Resolve-Nioh3ComposerPaths -PackageRoot $PackageRoot -ComposerPath $ComposerPath -BankDir $BankDir
    $cleanDir = ConvertTo-Nioh3CleanPath -Path $GameDir
    $validDir = Test-Nioh3GameDirectory -GameDir $cleanDir

    $report = [ordered]@{
        source             = 'local_fallback'
        game_dir           = $cleanDir
        game_dir_valid     = $validDir
        game_running       = (Test-Nioh3ProcessRunning)
        exe_match          = $false
        exe_sha256         = ''
        backup_state       = 'missing'
        backup_dir         = ''
        legacy_rc2_detected = $false
        dinput8_present    = $false
        dinput8_x64        = $false
        lfl_present        = $false
        lfl_x64            = $false
        lfl_ini_present    = $false
        installed_features = $null
        installed_language = ''
        plugins            = [ordered]@{
            dinput8                = [ordered]@{ status = 'missing'; detail = '' }
            LooseFileLoader        = [ordered]@{ status = 'missing'; detail = '' }
            YokaiMorphRevival      = [ordered]@{ status = 'missing'; detail = '' }
            UnrestrictedSkillSlots = [ordered]@{ status = 'missing'; detail = '' }
            SenshinGP              = [ordered]@{ status = 'inactive'; detail = '' }
            Nioh3PerfOpt           = [ordered]@{ status = 'inactive'; detail = '' }
        }
        raw_composer_json  = $null
        composer_available = (-not [string]::IsNullOrEmpty($paths.ComposerPath))
        composer_path      = $paths.ComposerPath
        bank_dir           = $paths.BankDir
        prereq_dir         = $paths.PrereqDir
    }

    if (-not $validDir) {
        return [pscustomobject]$report
    }

    # Try native Nioh3ModComposer.exe inspect first when present
    if (-not [string]::IsNullOrEmpty($paths.ComposerPath)) {
        $cliArgs = New-Object System.Collections.Generic.List[string]
        $cliArgs.Add('inspect')
        $cliArgs.Add('--game-dir')
        $cliArgs.Add($cleanDir)
        if (-not [string]::IsNullOrEmpty($paths.BankDir)) {
            $cliArgs.Add('--bank')
            $cliArgs.Add($paths.BankDir)
        }
        try {
            $res = Invoke-Nioh3Composer -ComposerPath $paths.ComposerPath -Arguments $cliArgs.ToArray()
            if ($null -ne $res.Json) {
                $j = $res.Json
                $report['source'] = 'composer'
                $report['raw_composer_json'] = $j

                $runningVal = Get-Nioh3PropValue -Object $j -Name 'game_running' -Default $null
                if ($null -ne $runningVal) { $report['game_running'] = [bool]$runningVal }

                $exeObj = Get-Nioh3PropValue -Object $j -Name 'nioh3_exe' -Default (Get-Nioh3PropValue -Object $j -Name 'exe' -Default $null)
                $exeMatchVal = Get-Nioh3PropValue -Object $exeObj -Name 'version_match' -Default (Get-Nioh3PropValue -Object $j -Name 'exe_match' -Default $null)
                if ($null -ne $exeMatchVal) { $report['exe_match'] = [bool]$exeMatchVal }
                $exeShaVal = Get-Nioh3PropValue -Object $exeObj -Name 'sha256' -Default (Get-Nioh3PropValue -Object $j -Name 'exe_sha256' -Default '')
                if (-not [string]::IsNullOrEmpty([string]$exeShaVal)) { $report['exe_sha256'] = [string]$exeShaVal }

                $bakObj = Get-Nioh3PropValue -Object $j -Name 'backup' -Default $null
                if ($null -ne $bakObj) {
                    $bakExists = [bool](Get-Nioh3PropValue -Object $bakObj -Name 'exists' -Default $false)
                    $bakValid  = [bool](Get-Nioh3PropValue -Object $bakObj -Name 'valid_vanilla' -Default $false)
                    if (-not $bakExists) { $report['backup_state'] = 'missing' }
                    elseif ($bakValid) { $report['backup_state'] = 'ready' }
                    else { $report['backup_state'] = 'corrupt' }
                    $bakPath = [string](Get-Nioh3PropValue -Object $bakObj -Name 'dir' -Default (Get-Nioh3PropValue -Object $bakObj -Name 'path' -Default ''))
                    if (-not [string]::IsNullOrEmpty($bakPath)) { $report['backup_dir'] = $bakPath }
                }

                $prObj = Get-Nioh3PropValue -Object $j -Name 'prerequisites' -Default $null
                if ($null -ne $prObj) {
                    $report['dinput8_present'] = [bool](Get-Nioh3PropValue -Object $prObj -Name 'dinput8_exists' -Default $false)
                    $report['dinput8_x64']     = [bool](Get-Nioh3PropValue -Object $prObj -Name 'dinput8_x64' -Default $false)
                    $report['lfl_present']     = [bool](Get-Nioh3PropValue -Object $prObj -Name 'loose_loader_exists' -Default $false)
                    $report['lfl_x64']         = [bool](Get-Nioh3PropValue -Object $prObj -Name 'loose_loader_x64' -Default $false)
                    $report['lfl_ini_present'] = [bool](Get-Nioh3PropValue -Object $prObj -Name 'loose_ini_exists' -Default $false)
                }

                $stateObj = Get-Nioh3PropValue -Object $j -Name 'installed_state' -Default $null
                if ($null -ne $stateObj) {
                    $selObj = Get-Nioh3PropValue -Object $stateObj -Name 'selection' -Default $stateObj
                    $featObj = Get-Nioh3PropValue -Object $selObj -Name 'features' -Default (Get-Nioh3PropValue -Object $stateObj -Name 'features' -Default $null)
                    if ($null -ne $featObj) { $report['installed_features'] = $featObj }
                    $langObj = Get-Nioh3PropValue -Object $selObj -Name 'language' -Default (Get-Nioh3PropValue -Object $stateObj -Name 'language' -Default '')
                    if (-not [string]::IsNullOrEmpty([string]$langObj)) { $report['installed_language'] = [string]$langObj }
                }

                $plugLogs = Get-Nioh3PropValue -Object $j -Name 'plugin_logs' -Default $null
                if ($null -ne $plugLogs) {
                    $mapLogs = [ordered]@{
                        dinput8                = 'NIOH3PluginLoader'
                        LooseFileLoader        = 'LooseFileLoader'
                        YokaiMorphRevival      = 'YokaiMorphRevival'
                        UnrestrictedSkillSlots = 'UnrestrictedSkillSlots'
                        SenshinGP              = 'SenshinGP'
                        Nioh3PerfOpt           = 'Nioh3PerfOpt'
                    }
                    foreach ($uiKey in @($mapLogs.Keys)) {
                        $logKey = $mapLogs[$uiKey]
                        $pInfo = Get-Nioh3PropValue -Object $plugLogs -Name $logKey -Default $null
                        if ($null -ne $pInfo) {
                            $st = ([string](Get-Nioh3PropValue -Object $pInfo -Name 'status' -Default 'missing')).ToLowerInvariant()
                            $lines = @(Get-Nioh3PropValue -Object $pInfo -Name 'summary_lines' -Default @())
                            $ver = [string](Get-Nioh3PropValue -Object $pInfo -Name 'game_version' -Default '')
                            $dt = ''
                            if ($lines.Count -gt 0) {
                                $cleanLines = @($lines | ForEach-Object { (([string]$_) -replace "`0", '').Trim() } | Where-Object { -not [string]::IsNullOrWhiteSpace($_) })
                                $tailCount = [Math]::Min($cleanLines.Count, 2)
                                if ($tailCount -gt 0) {
                                    $tailSlice = $cleanLines[($cleanLines.Count - $tailCount)..($cleanLines.Count - 1)]
                                    $dt = ($tailSlice -join ' | ')
                                    if ($dt.Length -gt 220) { $dt = $dt.Substring(0, 217) + '...' }
                                }
                            }
                            elseif (-not [string]::IsNullOrEmpty($ver)) {
                                $dt = 'GameVer=' + $ver
                            }
                            else {
                                $pPath = [string](Get-Nioh3PropValue -Object $pInfo -Name 'path' -Default '')
                                $dt = if ([bool](Get-Nioh3PropValue -Object $pInfo -Name 'exists' -Default $false)) { $pPath } else { 'No log yet' }
                            }
                            # Refine missing status when DLL itself is installed cleanly
                            if ($st -eq 'missing') {
                                $dllCheckPath = switch ($uiKey) {
                                    'dinput8'                { Join-Path $cleanDir 'dinput8.dll' }
                                    'LooseFileLoader'        { [System.IO.Path]::Combine($cleanDir, 'plugins\LooseFileLoader.dll') }
                                    'YokaiMorphRevival'      { [System.IO.Path]::Combine($cleanDir, 'plugins\YokaiMorphRevival.dll') }
                                    'UnrestrictedSkillSlots' { [System.IO.Path]::Combine($cleanDir, 'plugins\UnrestrictedSkillSlots.dll') }
                                    'SenshinGP'              { [System.IO.Path]::Combine($cleanDir, 'plugins\SenshinGP.dll') }
                                    'Nioh3PerfOpt'           { [System.IO.Path]::Combine($cleanDir, 'plugins\Nioh3PerfOpt.dll') }
                                }
                                if ([System.IO.File]::Exists($dllCheckPath)) {
                                    if (Test-Nioh3Pe64File -Path $dllCheckPath) {
                                        $st = 'ok'
                                        $dt = 'x64 PE installed (run game once for runtime log)'
                                    }
                                    else {
                                        $st = 'error'
                                        $dt = 'Invalid non-x64 PE binary'
                                    }
                                }
                                elseif ($uiKey -eq 'SenshinGP') {
                                    $st = 'inactive'
                                    $dt = 'Optional (enabled with Katana Dual Arts)'
                                }
                                elseif ($uiKey -eq 'Nioh3PerfOpt') {
                                    $st = 'inactive'
                                    $dt = 'Optional (CPU+DX12 Performance Optimizer)'
                                }
                            }
                            $report['plugins'][$uiKey] = [ordered]@{ status = $st; detail = $dt }
                        }
                    }
                }
            }
        }
        catch {
            # Fall through to local inspection enrichment
        }
    }

    # Local verification / enrichment (always fills missing fields accurately)
    $exePath = Join-Path $cleanDir 'Nioh3.exe'
    if ([string]::IsNullOrEmpty($report['exe_sha256']) -and [System.IO.File]::Exists($exePath)) {
        $fi = Get-Item -LiteralPath $exePath -Force
        $sha = Get-Nioh3FileSha256 -Path $exePath
        $report['exe_sha256'] = $sha
        $report['exe_match'] = (($fi.Length -eq $script:V301ExeSize) -and ($sha -eq $script:V301ExeSha256))
    }

    $bakDir = Join-Path $cleanDir $script:BackupDirName
    $report['backup_dir'] = $bakDir
    if ($report['source'] -ne 'composer') {
        if ([System.IO.Directory]::Exists($bakDir)) {
            $stateJson = Join-Path $bakDir 'nioh3_mod_manager_state.json'
            $bakArch01 = Join-Path $bakDir 'archive\archive_01.bin'
            if ([System.IO.File]::Exists($bakArch01)) {
                $report['backup_state'] = 'ready'
            }
            else {
                $report['backup_state'] = 'corrupt'
            }
            if ([System.IO.File]::Exists($stateJson)) {
                try {
                    $stObj = [System.IO.File]::ReadAllText($stateJson, [System.Text.Encoding]::UTF8) | ConvertFrom-Json
                    $report['installed_features'] = Get-Nioh3PropValue -Object $stObj -Name 'features' -Default $null
                    $report['installed_language'] = [string](Get-Nioh3PropValue -Object $stObj -Name 'language' -Default '')
                }
                catch {}
            }
        }
        else {
            $report['backup_state'] = 'missing'
        }

        $dinputPath = Join-Path $cleanDir 'dinput8.dll'
        $lflPath = [System.IO.Path]::Combine($cleanDir, 'plugins\LooseFileLoader.dll')
        $lflIniPath = [System.IO.Path]::Combine($cleanDir, 'plugins\LooseFileLoader.ini')
        $report['dinput8_present'] = [System.IO.File]::Exists($dinputPath)
        $report['dinput8_x64'] = if ($report['dinput8_present']) { Test-Nioh3Pe64File -Path $dinputPath } else { $false }
        $report['lfl_present'] = [System.IO.File]::Exists($lflPath)
        $report['lfl_x64'] = if ($report['lfl_present']) { Test-Nioh3Pe64File -Path $lflPath } else { $false }
        $report['lfl_ini_present'] = [System.IO.File]::Exists($lflIniPath)

        # Plugin rows
        $checkDll = {
            param([string]$DllPath, [string]$LogPath, [bool]$Optional = $false)
            if (-not [System.IO.File]::Exists($DllPath)) {
                return [ordered]@{ status = $(if ($Optional) { 'inactive' } else { 'missing' }); detail = 'DLL not present' }
            }
            if (-not (Test-Nioh3Pe64File -Path $DllPath)) {
                return [ordered]@{ status = 'error'; detail = 'Invalid non-x64 PE binary' }
            }
            $tail = Get-Nioh3LogTailSummary -LogPath $LogPath
            $detail = if ([string]::IsNullOrEmpty($tail)) { 'x64 PE OK (no log yet)' } else { 'x64 PE OK | ' + $tail }
            return [ordered]@{ status = 'ok'; detail = $detail }
        }

        $report['plugins']['dinput8'] = & $checkDll $dinputPath ([System.IO.Path]::Combine($cleanDir, 'logs\NIOH3PluginLoader.log')) $false
        $report['plugins']['LooseFileLoader'] = & $checkDll $lflPath ([System.IO.Path]::Combine($cleanDir, 'logs\LooseFileLoader.log')) $false
        $report['plugins']['YokaiMorphRevival'] = & $checkDll ([System.IO.Path]::Combine($cleanDir, 'plugins\YokaiMorphRevival.dll')) ([System.IO.Path]::Combine($cleanDir, 'plugins\YokaiMorphRevival.log')) $false
        $report['plugins']['UnrestrictedSkillSlots'] = & $checkDll ([System.IO.Path]::Combine($cleanDir, 'plugins\UnrestrictedSkillSlots.dll')) ([System.IO.Path]::Combine($cleanDir, 'plugins\UnrestrictedSkillSlots.log')) $false
        $report['plugins']['SenshinGP'] = & $checkDll ([System.IO.Path]::Combine($cleanDir, 'plugins\SenshinGP.dll')) ([System.IO.Path]::Combine($cleanDir, 'plugins\SenshinGP.log')) $true
        $report['plugins']['Nioh3PerfOpt'] = & $checkDll ([System.IO.Path]::Combine($cleanDir, 'plugins\Nioh3PerfOpt.dll')) ([System.IO.Path]::Combine($cleanDir, 'plugins\Nioh3PerfOpt.log')) $true
    }

    $legacyBakDir = Join-Path $cleanDir $script:LegacyBackupDirName
    $report['legacy_rc2_detected'] = ([System.IO.Directory]::Exists($legacyBakDir) -and ($report['backup_state'] -eq 'missing'))

    return [pscustomobject]$report
}

function Format-Nioh3ComposerError {
    param(
        [Parameter(Mandatory = $false)][string]$ErrorMessage = '',
        [Parameter(Mandatory = $false)][object]$ComposerJson = $null,
        [Parameter(Mandatory = $false)][int]$ExitCode = 0,
        [Parameter(Mandatory = $true)][object]$I18n
    )

    $jsonObj = $ComposerJson
    if ($null -eq $jsonObj -and -not [string]::IsNullOrWhiteSpace($ErrorMessage)) {
        $braceStart = $ErrorMessage.IndexOf('{')
        $braceEnd = $ErrorMessage.LastIndexOf('}')
        if ($braceStart -ge 0 -and $braceEnd -gt $braceStart) {
            $jsonCandidate = $ErrorMessage.Substring($braceStart, ($braceEnd - $braceStart + 1))
            try { $jsonObj = $jsonCandidate | ConvertFrom-Json } catch {}
        }
    }

    $code = [string](Get-Nioh3PropValue -Object $jsonObj -Name 'error_code' -Default '')
    $rawDetail = [string](Get-Nioh3PropValue -Object $jsonObj -Name 'error' -Default '')
    if ([string]::IsNullOrWhiteSpace($code) -and $ExitCode -ne 0) {
        $code = switch ($ExitCode) {
            10 { 'ERR_GAME_RUNNING' }
            11 { 'ERR_VERSION_MISMATCH' }
            12 { 'ERR_DEPENDENCY_VIOLATION' }
            13 { 'ERR_UNRECOGNIZED_BASELINE' }
            14 { 'ERR_BACKUP_INVALID' }
            15 { 'ERR_BANK_INTEGRITY' }
            16 { 'ERR_PREREQ_MISSING' }
            20 { 'ERR_ACTION01_VALIDATION_FAILED' }
            21 { 'ERR_COMPOSE_FAILED' }
            22 { 'ERR_IO_ATOMIC' }
            30 { 'ERR_SAVE_BACKUP' }
            default { '' }
        }
    }
    if ([string]::IsNullOrWhiteSpace($code) -and -not [string]::IsNullOrWhiteSpace($ErrorMessage)) {
        foreach ($known in @(
            'ERR_UNRECOGNIZED_BASELINE', 'ERR_VERSION_MISMATCH', 'ERR_GAME_RUNNING',
            'ERR_DEPENDENCY_VIOLATION', 'ERR_BACKUP_INVALID', 'ERR_BANK_INTEGRITY',
            'ERR_PREREQ_MISSING', 'ERR_ACTION01_VALIDATION_FAILED', 'ERR_COMPOSE_FAILED',
            'ERR_IO_ATOMIC', 'ERR_SAVE_BACKUP'
        )) {
            if ($ErrorMessage.IndexOf($known, [StringComparison]::OrdinalIgnoreCase) -ge 0) {
                $code = $known
                break
            }
        }
    }

    if ([string]::IsNullOrWhiteSpace($rawDetail)) {
        $cleanFallback = $ErrorMessage
        $bs = $cleanFallback.IndexOf('{')
        if ($bs -ge 0) { $cleanFallback = $cleanFallback.Substring(0, $bs).Trim().TrimEnd(':') }
        $rawDetail = if (-not [string]::IsNullOrWhiteSpace($cleanFallback)) { $cleanFallback } else { 'Unknown error' }
    }

    $fileList = New-Object System.Collections.Generic.List[string]
    foreach ($listField in @('mismatched_files', 'missing_files')) {
        $rawArr = Get-Nioh3PropValue -Object $jsonObj -Name $listField -Default $null
        if ($null -ne $rawArr) {
            foreach ($entry in @($rawArr)) {
                if ($null -eq $entry) { continue }
                if ($entry -is [string]) {
                    if (-not [string]::IsNullOrWhiteSpace($entry)) { $fileList.Add($entry) }
                }
                else {
                    $fp = [string](Get-Nioh3PropValue -Object $entry -Name 'rel_path' -Default (Get-Nioh3PropValue -Object $entry -Name 'file' -Default (Get-Nioh3PropValue -Object $entry -Name 'path' -Default '')))
                    if (-not [string]::IsNullOrWhiteSpace($fp)) { $fileList.Add($fp) }
                }
            }
        }
    }

    $title = Get-Nioh3Text -I18n $I18n -Key 'modals.composer_errors.title'
    $body = ''
    if ($code -in @(
        'ERR_UNRECOGNIZED_BASELINE', 'ERR_VERSION_MISMATCH', 'ERR_GAME_RUNNING',
        'ERR_DEPENDENCY_VIOLATION', 'ERR_BACKUP_INVALID', 'ERR_BANK_INTEGRITY',
        'ERR_PREREQ_MISSING', 'ERR_ACTION01_VALIDATION_FAILED'
    )) {
        $body = Get-Nioh3Text -I18n $I18n -Key ('modals.composer_errors.' + $code)
    }
    elseif ($code -in @('ERR_COMPOSE_FAILED', 'ERR_IO_ATOMIC', 'ERR_SAVE_BACKUP')) {
        $body = Get-Nioh3Text -I18n $I18n -Key ('modals.composer_errors.' + $code) -FormatArgs @($rawDetail)
    }
    else {
        $body = Get-Nioh3Text -I18n $I18n -Key 'modals.composer_errors.GENERIC' -FormatArgs @($rawDetail)
    }

    $displayFiles = New-Object System.Collections.Generic.List[string]
    $maxShown = 10
    for ($fi = 0; $fi -lt [Math]::Min($fileList.Count, $maxShown); $fi++) {
        $displayFiles.Add($fileList[$fi])
    }
    if ($fileList.Count -gt $maxShown) {
        $moreText = Get-Nioh3Text -I18n $I18n -Key 'modals.composer_errors.more_files_fmt' -FormatArgs @(($fileList.Count - $maxShown))
        $displayFiles.Add($moreText)
    }

    $offerSteam = ($code -in @('ERR_UNRECOGNIZED_BASELINE', 'ERR_BACKUP_INVALID'))
    return [pscustomobject]@{
        ErrorCode        = $code
        Title            = $title
        Body             = $body
        MismatchedFiles  = @($displayFiles.ToArray())
        TotalFileCount   = $fileList.Count
        OfferSteamVerify = $offerSteam
        SteamValidateUrl = $script:SteamValidateUrl
        RawDetail        = $rawDetail
    }
}

function Invoke-Nioh3ApplySelection {
    param(
        [Parameter(Mandatory = $true)][string]$GameDir,
        [Parameter(Mandatory = $true)][object]$SelectionDoc,
        [Parameter(Mandatory = $true)][string]$PackageRoot,
        [Parameter(Mandatory = $false)][string]$ComposerPath = '',
        [Parameter(Mandatory = $false)][string]$BankDir = '',
        [Parameter(Mandatory = $false)][string]$PrereqDir = '',
        [Parameter(Mandatory = $false)][string]$VanillaFdataDir = '',
        [switch]$AllowMissingLoose,
        [switch]$SkipProcessCheck
    )
    $cleanDir = ConvertTo-Nioh3CleanPath -Path $GameDir
    if (-not (Test-Nioh3GameDirectory -GameDir $cleanDir)) {
        throw "Invalid Nioh 3 game directory: $cleanDir"
    }
    if (-not $SkipProcessCheck -and (Test-Nioh3ProcessRunning)) {
        throw 'Nioh3.exe is running. Close the game before applying changes.'
    }
    $paths = Resolve-Nioh3ComposerPaths -PackageRoot $PackageRoot -ComposerPath $ComposerPath -BankDir $BankDir -PrereqDir $PrereqDir
    if ([string]::IsNullOrEmpty($paths.ComposerPath)) {
        throw 'Nioh3ModComposer.exe not found in package.'
    }
    if ([string]::IsNullOrEmpty($paths.BankDir)) {
        throw 'Modular patch bank directory (bank\) not found in package.'
    }

    $tmpSel = Join-Path ([System.IO.Path]::GetTempPath()) ('nioh3_selection_' + [Guid]::NewGuid().ToString('N').Substring(0, 8) + '.json')
    try {
        $jsonText = ($SelectionDoc | ConvertTo-Json -Depth 6) + "`r`n"
        Write-Nioh3Utf8Atomic -Path $tmpSel -Content $jsonText

        $cliArgs = New-Object System.Collections.Generic.List[string]
        $cliArgs.Add('apply')
        $cliArgs.Add('--game-dir')
        $cliArgs.Add($cleanDir)
        $cliArgs.Add('--selection')
        $cliArgs.Add($tmpSel)
        $cliArgs.Add('--bank')
        $cliArgs.Add($paths.BankDir)
        if (-not [string]::IsNullOrEmpty($paths.PrereqDir)) {
            $cliArgs.Add('--prereq-dir')
            $cliArgs.Add($paths.PrereqDir)
        }
        if (-not [string]::IsNullOrWhiteSpace($VanillaFdataDir)) {
            $cliArgs.Add('--vanilla-fdata-dir')
            $cliArgs.Add((ConvertTo-Nioh3CleanPath -Path $VanillaFdataDir))
        }
        if ($AllowMissingLoose) {
            $cliArgs.Add('--allow-missing-loose')
        }

        $res = Invoke-Nioh3Composer -ComposerPath $paths.ComposerPath -Arguments $cliArgs.ToArray()
        if ($res.ExitCode -ne 0) {
            $errMsg = if (-not [string]::IsNullOrWhiteSpace($res.Stderr)) { $res.Stderr.Trim() } elseif (-not [string]::IsNullOrWhiteSpace($res.Stdout)) { $res.Stdout.Trim() } else { "ExitCode $($res.ExitCode)" }
            $ex = New-Object System.Exception ("Composer apply failed (exit $($res.ExitCode)): $errMsg")
            $ex.Data['ComposerExitCode'] = $res.ExitCode
            if ($null -ne $res.Json) { $ex.Data['ComposerJson'] = $res.Json }
            throw $ex
        }

        # Sync Language=zh|en|auto into YokaiMorphRevival.ini cleanly if present (preserving all comments/unknown keys & NEVER touching loadout.json)
        $ymrIni = [System.IO.Path]::Combine($cleanDir, 'plugins\YokaiMorphRevival.ini')
        $langVal = [string](Get-Nioh3PropValue -Object $SelectionDoc -Name 'language' -Default 'auto')
        if ([System.IO.File]::Exists($ymrIni) -and $langVal -in @('zh', 'en', 'auto')) {
            Update-Nioh3IniFile -Path $ymrIni -Updates @{ 'General' = @{ 'Language' = $langVal } }
        }

        return $res
    }
    finally {
        if ([System.IO.File]::Exists($tmpSel)) {
            Remove-Item -LiteralPath $tmpSel -Force -ErrorAction SilentlyContinue
        }
    }
}

function Invoke-Nioh3RestoreVanilla {
    param(
        [Parameter(Mandatory = $true)][string]$GameDir,
        [Parameter(Mandatory = $true)][string]$PackageRoot,
        [Parameter(Mandatory = $false)][string]$ComposerPath = '',
        [Parameter(Mandatory = $false)][string]$BankDir = '',
        [switch]$SkipProcessCheck
    )
    $cleanDir = ConvertTo-Nioh3CleanPath -Path $GameDir
    if (-not (Test-Nioh3GameDirectory -GameDir $cleanDir)) {
        throw "Invalid Nioh 3 game directory: $cleanDir"
    }
    if (-not $SkipProcessCheck -and (Test-Nioh3ProcessRunning)) {
        throw 'Nioh3.exe is running. Close the game before restoring vanilla.'
    }
    $paths = Resolve-Nioh3ComposerPaths -PackageRoot $PackageRoot -ComposerPath $ComposerPath -BankDir $BankDir
    if ([string]::IsNullOrEmpty($paths.ComposerPath)) {
        throw 'Nioh3ModComposer.exe not found in package.'
    }
    $cliArgs = New-Object System.Collections.Generic.List[string]
    $cliArgs.Add('restore')
    $cliArgs.Add('--game-dir')
    $cliArgs.Add($cleanDir)
    if (-not [string]::IsNullOrEmpty($paths.BankDir)) {
        $cliArgs.Add('--bank')
        $cliArgs.Add($paths.BankDir)
    }
    $res = Invoke-Nioh3Composer -ComposerPath $paths.ComposerPath -Arguments $cliArgs.ToArray()
    if ($res.ExitCode -ne 0) {
        $errMsg = if (-not [string]::IsNullOrWhiteSpace($res.Stderr)) { $res.Stderr.Trim() } elseif (-not [string]::IsNullOrWhiteSpace($res.Stdout)) { $res.Stdout.Trim() } else { "ExitCode $($res.ExitCode)" }
        $ex = New-Object System.Exception ("Composer restore failed (exit $($res.ExitCode)): $errMsg")
        $ex.Data['ComposerExitCode'] = $res.ExitCode
        if ($null -ne $res.Json) { $ex.Data['ComposerJson'] = $res.Json }
        throw $ex
    }
    return $res
}

function Get-Nioh3DefaultSaveRoot {
    if ([string]::IsNullOrWhiteSpace($env:LOCALAPPDATA)) { return '' }
    return [System.IO.Path]::GetFullPath([System.IO.Path]::Combine($env:LOCALAPPDATA, 'KoeiTecmo\NIOH3'))
}

function Get-Nioh3RecursiveNonReparseFiles {
    param([System.IO.DirectoryInfo]$Dir)
    if ($Dir.Attributes -band [System.IO.FileAttributes]::ReparsePoint) {
        throw "Refusing to follow reparse point directory: $($Dir.FullName)"
    }
    foreach ($child in $Dir.EnumerateFileSystemInfos()) {
        if ($child.Attributes -band [System.IO.FileAttributes]::ReparsePoint) {
            throw "Refusing to follow reparse point entry: $($child.FullName)"
        }
        if ($child -is [System.IO.DirectoryInfo]) {
            Get-Nioh3RecursiveNonReparseFiles -Dir $child
        }
        else {
            $child
        }
    }
}

function Invoke-Nioh3SaveBackup {
    param(
        [Parameter(Mandatory = $true)][string]$DestinationDir,
        [Parameter(Mandatory = $true)][string]$PackageRoot,
        [Parameter(Mandatory = $false)][string]$ComposerPath = '',
        [Parameter(Mandatory = $false)][string]$SaveRootOverride = '',
        [switch]$SkipProcessCheck
    )
    if (-not $SkipProcessCheck -and (Test-Nioh3ProcessRunning)) {
        throw 'Nioh3.exe is running. Close the game and wait for Steam Cloud sync before backing up saves.'
    }
    $destClean = ConvertTo-Nioh3CleanPath -Path $DestinationDir
    if (-not [System.IO.Directory]::Exists($destClean)) {
        throw "Backup destination directory does not exist: $destClean"
    }

    $paths = Resolve-Nioh3ComposerPaths -PackageRoot $PackageRoot -ComposerPath $ComposerPath
    if (-not [string]::IsNullOrEmpty($paths.ComposerPath)) {
        $cliArgs = New-Object System.Collections.Generic.List[string]
        $cliArgs.Add('backup-save')
        $cliArgs.Add('--dest')
        $cliArgs.Add($destClean)
        if (-not [string]::IsNullOrWhiteSpace($SaveRootOverride)) {
            $cliArgs.Add('--save-source')
            $cliArgs.Add((ConvertTo-Nioh3CleanPath -Path $SaveRootOverride))
        }
        $res = Invoke-Nioh3Composer -ComposerPath $paths.ComposerPath -Arguments $cliArgs.ToArray()
        if ($res.ExitCode -ne 0) {
            $errMsg = if (-not [string]::IsNullOrWhiteSpace($res.Stderr)) { $res.Stderr.Trim() } elseif (-not [string]::IsNullOrWhiteSpace($res.Stdout)) { $res.Stdout.Trim() } else { "ExitCode $($res.ExitCode)" }
            throw "Composer backup-save failed (exit $($res.ExitCode)): $errMsg"
        }
        $outDir = [string](Get-Nioh3PropValue -Object $res.Json -Name 'backup_dir' -Default $destClean)
        $cnt = [int](Get-Nioh3PropValue -Object $res.Json -Name 'file_count' -Default 0)
        return [pscustomobject]@{
            BackupDir = $outDir
            FileCount = $cnt
            Source    = 'composer'
            Json      = $res.Json
        }
    }

    # Built-in read-only fallback mirroring Snapshot.ps1 safety rules
    $saveRoot = if (-not [string]::IsNullOrWhiteSpace($SaveRootOverride)) { ConvertTo-Nioh3CleanPath -Path $SaveRootOverride } else { Get-Nioh3DefaultSaveRoot }
    if ($destClean -ieq $saveRoot -or $destClean.StartsWith($saveRoot + '\', [StringComparison]::OrdinalIgnoreCase) -or
        $destClean -match '(?i)\\(steam|steamapps|userdata|Savedata|Savedata_backup)(\\|$)') {
        throw 'Please pick a local folder outside game, save, and Steam directories.'
    }
    $pCheck = New-Object System.IO.DirectoryInfo ($destClean + '\')
    while ($null -ne $pCheck) {
        if ($pCheck.Attributes -band [System.IO.FileAttributes]::ReparsePoint) {
            throw 'Backup destination contains a symlink/reparse point; choose a normal local folder.'
        }
        $pCheck = $pCheck.Parent
    }

    $savedataPath = Join-Path $saveRoot 'Savedata'
    if (-not [System.IO.Directory]::Exists($savedataPath)) {
        throw "Nioh 3 Savedata folder not found: $savedataPath"
    }

    $before = [ordered]@{}
    foreach ($sub in @('Savedata', 'Savedata_backup')) {
        $subPath = Join-Path $saveRoot $sub
        if (-not [System.IO.Directory]::Exists($subPath)) { continue }
        foreach ($f in (Get-Nioh3RecursiveNonReparseFiles -Dir (New-Object System.IO.DirectoryInfo $subPath))) {
            $rel = $f.FullName.Substring($saveRoot.Length + 1)
            $before[$rel] = Get-Nioh3FileSha256 -Path $f.FullName
        }
    }
    if ($before.Count -eq 0) {
        throw 'No files found in Savedata folder.'
    }

    $tag = 'Nioh3-save-backup-' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '-' + [Guid]::NewGuid().ToString('N').Substring(0, 6)
    $outDir = Join-Path $destClean $tag
    [System.IO.Directory]::CreateDirectory($outDir) | Out-Null

    foreach ($rel in @($before.Keys)) {
        $src = Join-Path $saveRoot $rel
        $dst = Join-Path $outDir $rel
        $dstParent = [System.IO.Path]::GetDirectoryName($dst)
        if (-not [System.IO.Directory]::Exists($dstParent)) {
            [System.IO.Directory]::CreateDirectory($dstParent) | Out-Null
        }
        [System.IO.File]::Copy($src, $dst, $false)
        $dstHash = Get-Nioh3FileSha256 -Path $dst
        if ($dstHash -ne $before[$rel]) {
            throw "Hash mismatch while copying save file: $rel"
        }
    }

    $manifest = [ordered]@{
        schema_version = '1'
        type           = 'Nioh3-SaveBackup-v2'
        created_utc    = (Get-Date).ToUniversalTime().ToString('o')
        file_count     = $before.Count
        files          = $before
    }
    $manifestPath = Join-Path $outDir 'save_backup_manifest.json'
    Write-Nioh3Utf8Atomic -Path $manifestPath -Content (($manifest | ConvertTo-Json -Depth 4) + "`r`n")

    return [pscustomobject]@{
        BackupDir = $outDir
        FileCount = $before.Count
        Source    = 'local_fallback'
        Json      = $manifest
    }
}

function Invoke-Nioh3SaveVerify {
    param(
        [Parameter(Mandatory = $true)][string]$BackupDir,
        [Parameter(Mandatory = $true)][string]$PackageRoot,
        [Parameter(Mandatory = $false)][string]$ComposerPath = ''
    )
    $cleanDir = ConvertTo-Nioh3CleanPath -Path $BackupDir
    if (-not [System.IO.Directory]::Exists($cleanDir)) {
        throw "Backup directory does not exist: $cleanDir"
    }

    $paths = Resolve-Nioh3ComposerPaths -PackageRoot $PackageRoot -ComposerPath $ComposerPath
    $v2Manifest = Join-Path $cleanDir 'save_backup_manifest.json'
    $v1Manifest = Join-Path $cleanDir 'SHA256.json'

    if (-not [string]::IsNullOrEmpty($paths.ComposerPath) -and [System.IO.File]::Exists($v2Manifest)) {
        $res = Invoke-Nioh3Composer -ComposerPath $paths.ComposerPath -Arguments @('verify-save', '--backup-dir', $cleanDir)
        if ($res.ExitCode -ne 0) {
            $errMsg = if (-not [string]::IsNullOrWhiteSpace($res.Stderr)) { $res.Stderr.Trim() } elseif (-not [string]::IsNullOrWhiteSpace($res.Stdout)) { $res.Stdout.Trim() } else { "ExitCode $($res.ExitCode)" }
            throw "Save verification failed: $errMsg"
        }
        $cnt = [int](Get-Nioh3PropValue -Object $res.Json -Name 'expected_count' -Default (Get-Nioh3PropValue -Object $res.Json -Name 'actual_count' -Default (Get-Nioh3PropValue -Object $res.Json -Name 'file_count' -Default (Get-Nioh3PropValue -Object $res.Json -Name 'verified_count' -Default 0))))
        return [pscustomobject]@{
            Verified  = $true
            FileCount = $cnt
            Source    = 'composer'
            Json      = $res.Json
        }
    }

    $manifestFile = if ([System.IO.File]::Exists($v2Manifest)) { $v2Manifest } elseif ([System.IO.File]::Exists($v1Manifest)) { $v1Manifest } else { '' }
    if ([string]::IsNullOrEmpty($manifestFile)) {
        throw 'Missing save_backup_manifest.json (or SHA256.json) in selected folder.'
    }
    $doc = [System.IO.File]::ReadAllText($manifestFile, [System.Text.Encoding]::UTF8) | ConvertFrom-Json
    $filesObj = Get-Nioh3PropValue -Object $doc -Name 'files' -Default $null
    if ($null -eq $filesObj) {
        throw 'Invalid manifest format: missing files table.'
    }

    $expected = [ordered]@{}
    if ($filesObj -is [System.Array]) {
        foreach ($entry in $filesObj) {
            $rp = [string](Get-Nioh3PropValue -Object $entry -Name 'rel_path' -Default (Get-Nioh3PropValue -Object $entry -Name 'path' -Default ''))
            $sh = ([string](Get-Nioh3PropValue -Object $entry -Name 'sha256' -Default '')).ToUpperInvariant()
            if (-not [string]::IsNullOrEmpty($rp)) { $expected[$rp] = $sh }
        }
    }
    else {
        foreach ($prop in $filesObj.PSObject.Properties) {
            $expected[$prop.Name] = ([string]$prop.Value).ToUpperInvariant()
        }
    }
    if ($expected.Count -eq 0) {
        throw 'Manifest contains zero files.'
    }

    foreach ($rel in @($expected.Keys)) {
        $normRel = ($rel -replace '/', '\').TrimStart('\')
        $fp = Join-Path $cleanDir $normRel
        if (-not [System.IO.File]::Exists($fp)) {
            throw "Missing backed-up file: $rel"
        }
        $actual = Get-Nioh3FileSha256 -Path $fp
        if ($actual -ne $expected[$rel]) {
            throw "SHA-256 mismatch for file: $rel"
        }
    }

    return [pscustomobject]@{
        Verified  = $true
        FileCount = $expected.Count
        Source    = 'local_fallback'
        Json      = $doc
    }
}

Export-ModuleMember -Function @(
    'Get-Nioh3PropValue',
    'ConvertTo-Nioh3CleanPath',
    'Write-Nioh3Utf8Atomic',
    'Write-Nioh3BytesAtomic',
    'Get-Nioh3DefaultLocale',
    'Resolve-Nioh3Locale',
    'Get-Nioh3LangCode',
    'Import-Nioh3I18n',
    'Get-Nioh3Text',
    'Get-Nioh3ManagerSettings',
    'Save-Nioh3ManagerSettings',
    'Test-Nioh3GameDirectory',
    'Find-Nioh3GameDirectory',
    'Test-Nioh3ProcessRunning',
    'Get-Nioh3BytesSha256',
    'Get-Nioh3FileSha256',
    'Test-Nioh3Pe64Bytes',
    'Test-Nioh3Pe64File',
    'Get-Nioh3PresetFeatures',
    'Resolve-Nioh3FeatureDependencies',
    'New-Nioh3SelectionDocument',
    'Get-Nioh3MatchingPresetId',
    'Test-Nioh3ExperimentalTransition',
    'Read-Nioh3IniFile',
    'Get-Nioh3IniValue',
    'Update-Nioh3IniFile',
    'Get-Nioh3DefaultYmrIniContent',
    'Get-Nioh3DefaultUssIniContent',
    'Reset-Nioh3PluginInis',
    'Find-Nioh3DropFolderLooseSource',
    'Read-Nioh3LooseLoaderBytes',
    'Import-Nioh3LooseFileLoader',
    'Resolve-Nioh3ComposerPaths',
    'Invoke-Nioh3Composer',
    'Get-Nioh3InspectionReport',
    'Format-Nioh3ComposerError',
    'Invoke-Nioh3ApplySelection',
    'Invoke-Nioh3RestoreVanilla',
    'Get-Nioh3DefaultSaveRoot',
    'Invoke-Nioh3SaveBackup',
    'Invoke-Nioh3SaveVerify'
)
