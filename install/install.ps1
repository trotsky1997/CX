# SPDX-License-Identifier: Apache-2.0
# Pinned local complete-host installation; PowerShell 5.1 and .NET.
[CmdletBinding()]
param(
    [string]$From, [string]$RecordSha256, [string]$Version,
    [ValidateSet('stable','preview')][string]$Channel,
    [string]$Prefix = $env:CX_INSTALL,
    [switch]$Offline, [switch]$NoModifyPath, [switch]$Json,
    [switch]$Rollback, [switch]$Uninstall, [switch]$Purge
)
$ErrorActionPreference = 'Stop'
$CxStage = $null; $CxLock = $null; $CxResult = $null
$CxAction = 'install'; $CxPathChanged = $false; $CxSmoke = $false
$CxCurrent = ''; $CxPrevious = ''
$CxPending = New-Object 'System.Collections.Generic.List[string]'
$CxUtf8 = New-Object System.Text.UTF8Encoding($false, $true)
function Fail-Cx([string]$Code, [string]$Message) {
    $failure = New-Object System.InvalidOperationException($Message)
    $failure.Data['cxCode'] = $Code; throw $failure
}
function Hash-Cx([string]$File) {
    # Use the system SHA implementation with buffered sequential file I/O.
    $stream = New-Object IO.FileStream($File, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read, 65536, [IO.FileOptions]::SequentialScan)
    $algorithm = [Security.Cryptography.SHA256]::Create()
    try { return [BitConverter]::ToString($algorithm.ComputeHash($stream)).Replace('-', '').ToLowerInvariant() }
    finally { $algorithm.Dispose(); $stream.Dispose() }
}
function Is-CxDigest([string]$Value) { return $Value -cmatch '^[0-9a-f]{64}$' }
function Write-CxText([string]$File, [string]$Value) { [IO.File]::WriteAllText($File, $Value, $CxUtf8) }
function Read-CxUserPath {
    $key = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey('Environment')
    try {
        $value = $key.GetValue('Path', $null, [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
        $kind = [Microsoft.Win32.RegistryValueKind]::ExpandString
        if ($null -ne $value) { $kind = $key.GetValueKind('Path') }
        return @{ value=[string]$value; kind=$kind }
    } finally { $key.Dispose() }
}
function Write-CxUserPath([string]$Value, [Microsoft.Win32.RegistryValueKind]$Kind) {
    # Preserve expandable variables and the original registry type, without setx.
    $key = [Microsoft.Win32.Registry]::CurrentUser.CreateSubKey('Environment')
    try { $key.SetValue('Path', $Value, $Kind) } finally { $key.Dispose() }
}
function Reject-CxLink([string]$File) {
    if ((Test-Path -LiteralPath $File) -and ([IO.File]::GetAttributes($File) -band [IO.FileAttributes]::ReparsePoint)) {
        Fail-Cx integrity 'unexpected installation reparse point'
    }
}
function Safe-CxRelative([string]$Name) {
    if ($Name -cnotmatch '^[A-Za-z0-9_+.,@%=/~-]+$' -or $Name.StartsWith('/') -or
        ($Name.Split('/') | Where-Object { $_ -eq '' -or $_ -eq '.' -or $_ -eq '..' }).Count) {
        Fail-Cx integrity 'invalid SDK relative path'
    }
}
function Read-CxRecord([string]$Meta, [string]$Pin) {
    Reject-CxLink $Meta
    if (!(Is-CxDigest $Pin) -or (Hash-Cx (Join-Path $Meta 'install.cx')) -cne $Pin) { Fail-Cx integrity 'asset record digest mismatch' }
    $raw = [IO.File]::ReadAllBytes((Join-Path $Meta 'install.cx'))
    if ($raw.Length -gt 4096) { Fail-Cx integrity 'asset record is too large' }
    $record = @{}
    $allowed = @('format','host','version','channel','sdk_sha256','files_sha256','links_sha256','paths_sha256','script_sha256')
    foreach ($line in $CxUtf8.GetString($raw).Split([char]10)) {
        if ($line -eq '') { continue }
        if ($line -cnotmatch '^([a-z_0-9]+) ([A-Za-z0-9_+./:-]+)$') { Fail-Cx integrity 'invalid asset record field' }
        $key = $Matches[1]; $value = $Matches[2]
        if ($allowed -cnotcontains $key -or $record.ContainsKey($key)) { Fail-Cx integrity 'unknown or duplicate asset record field' }
        $record[$key] = $value
    }
    if ($record.Count -ne $allowed.Count -or $record['format'] -cne 'cx-install-asset/1' -or $record['host'] -cne 'windows-x64-gnu') {
        Fail-Cx unsupported-platform 'a windows-x64-gnu installer asset is required'
    }
    if ($record['version'] -cnotmatch '^[A-Za-z0-9][A-Za-z0-9.+_-]{0,100}$' -or @('stable','preview') -cnotcontains $record['channel']) { Fail-Cx integrity 'invalid release version or channel' }
    foreach ($key in @('sdk_sha256','files_sha256','links_sha256','paths_sha256','script_sha256')) {
        if (!(Is-CxDigest $record[$key])) { Fail-Cx integrity 'invalid asset digest' }
    }
    foreach ($pair in @(@('files.tsv','files_sha256'),@('links.tsv','links_sha256'),@('paths.bin','paths_sha256'))) {
        if ((Hash-Cx (Join-Path $Meta $pair[0])) -cne $record[$pair[1]]) { Fail-Cx integrity 'asset inventory digest mismatch' }
    }
    return $record
}
function Verify-CxTree([string]$Sdk, [string]$Meta, [hashtable]$Record) {
    Reject-CxLink $Sdk
    if (!(Test-Path -LiteralPath $Sdk -PathType Container)) { Fail-Cx integrity 'SDK tree is missing' }
    if ((Hash-Cx (Join-Path $Sdk 'toolchain.json')) -cne $Record['sdk_sha256']) { Fail-Cx integrity 'SDK manifest digest mismatch' }
    if ([IO.File]::ReadAllBytes((Join-Path $Meta 'links.tsv')).Length) { Fail-Cx integrity 'Windows SDK reparse points are not supported' }
    $expected = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::Ordinal)
    $folded = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
    foreach ($line in [IO.File]::ReadAllLines((Join-Path $Meta 'files.tsv'), $CxUtf8)) {
        $fields = $line.Split([char]9)
        if ($fields.Length -ne 3 -or !(Is-CxDigest $fields[0]) -or @('0','1') -cnotcontains $fields[1]) { Fail-Cx integrity 'invalid SDK file inventory' }
        $name = $fields[2]; Safe-CxRelative $name
        if (!$expected.Add($name) -or !$folded.Add($name)) { Fail-Cx integrity 'duplicate or case-colliding SDK file' }
        $file = Join-Path $Sdk ($name.Replace('/', '\'))
        Reject-CxLink $file
        if (!(Test-Path -LiteralPath $file -PathType Leaf) -or (Hash-Cx $file) -cne $fields[0]) { Fail-Cx integrity 'SDK file checksum verification failed' }
    }
    $queue = New-Object 'System.Collections.Generic.Queue[string]'
    $queue.Enqueue($Sdk); $count = 0
    while ($queue.Count) {
        $folder = $queue.Dequeue(); Reject-CxLink $folder
        foreach ($entry in [IO.Directory]::EnumerateFileSystemEntries($folder)) {
            Reject-CxLink $entry
            if ([IO.File]::GetAttributes($entry) -band [IO.FileAttributes]::Directory) { $queue.Enqueue($entry); continue }
            $name = $entry.Substring($Sdk.TrimEnd('\').Length + 1).Replace('\', '/')
            if (!$expected.Contains($name)) { Fail-Cx integrity 'untracked SDK member' }; $count++
        }
    }
    if ($count -ne $expected.Count) { Fail-Cx integrity 'SDK member inventory mismatch' }
    $paths = @($CxUtf8.GetString([IO.File]::ReadAllBytes((Join-Path $Meta 'paths.bin'))).Split([char]0) | Where-Object { $_ -ne '' })
    $unique = New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::Ordinal)
    foreach ($name in $paths) { if (!$expected.Contains($name) -or !$unique.Add($name)) { Fail-Cx integrity 'SDK path inventory mismatch' } }
    if ($unique.Count -ne $expected.Count) { Fail-Cx integrity 'SDK path inventory mismatch' }
}
function Quote-CxNative([string]$Value) {
    $text = '"'; $slashes = 0
    foreach ($ch in $Value.ToCharArray()) {
        if ($ch -eq '\') { $slashes++; continue }
        if ($ch -eq '"') { $text += ('\' * (2 * $slashes + 1)) } else { $text += ('\' * $slashes) }
        $text += $ch; $slashes = 0
    }
    return $text + ('\' * (2 * $slashes)) + '"'
}
function Invoke-Cx([string]$Exe, [string[]]$Arguments, [string]$Directory, [string]$Label) {
    $start = New-Object Diagnostics.ProcessStartInfo
    $start.FileName = $Exe; $start.Arguments = (($Arguments | ForEach-Object { Quote-CxNative $_ }) -join ' ')
    $start.WorkingDirectory = $Directory; $start.UseShellExecute = $false; $start.CreateNoWindow = $true
    $start.RedirectStandardOutput = $true; $start.RedirectStandardError = $true
    $start.StandardOutputEncoding = $CxUtf8; $start.StandardErrorEncoding = $CxUtf8
    $start.EnvironmentVariables['CX_SDK_STORE'] = Join-Path $Prefix 'toolchains'
    $process = New-Object Diagnostics.Process; $process.StartInfo = $start
    $null = $process.Start()
    $output = $process.StandardOutput.ReadToEndAsync(); $errors = $process.StandardError.ReadToEndAsync()
    if (!$process.WaitForExit(900000)) { Fail-Cx probe 'SDK probe timed out; activation was not changed' }
    Write-CxText (Join-Path $CxStage ($Label + '.stdout')) $output.Result
    Write-CxText (Join-Path $CxStage ($Label + '.stderr')) $errors.Result
    if ($process.ExitCode) {
        $saved = Join-Path $Prefix ('state\failures\' + [Guid]::NewGuid().ToString('N'))
        $null = [IO.Directory]::CreateDirectory($saved)
        Copy-Item -LiteralPath (Join-Path $CxStage ($Label + '.stdout')) -Destination (Join-Path $saved 'stdout')
        Copy-Item -LiteralPath (Join-Path $CxStage ($Label + '.stderr')) -Destination (Join-Path $saved 'stderr')
        $detail = $errors.Result
        try { $event = $output.Result | ConvertFrom-Json; if ($event.error.message) { $detail = $event.error.message } } catch {}
        if ($detail.Length -gt 4096) { $detail = $detail.Substring(0,4096) }
        Fail-Cx probe ('SDK command failed before activation: ' + $Label + '. ' + $detail)
    }
    $text = $output.Result; $process.Dispose(); return $text
}
function Read-CxActive {
    $script:CxCurrent = ''; $script:CxPrevious = ''
    foreach ($name in @('active','previous')) {
        $file = Join-Path $Prefix ('state\' + $name); Reject-CxLink $file
        if (Test-Path -LiteralPath $file) {
            $id = [IO.File]::ReadAllText($file, $CxUtf8).TrimEnd([char]13,[char]10)
            if (!(Is-CxDigest $id)) { Fail-Cx integrity 'invalid active SDK record' }
            if ($name -eq 'active') { $script:CxCurrent = $id } else { $script:CxPrevious = $id }
        }
    }
}
function Replace-CxText([string]$Name, [string]$Value) {
    $stage = Join-Path $CxStage $Name; $target = Join-Path $Prefix ('state\' + $Name); Reject-CxLink $target
    Write-CxText $stage ($Value + [char]10)
    # Windows PowerShell 5.1 binds a null string argument as an empty path.
    # A real same-volume backup also retains the old bytes until completion.
    if (Test-Path -LiteralPath $target) { [IO.File]::Replace($stage, $target, (Join-Path $CxStage ('backup-' + $Name))) } else { [IO.File]::Move($stage, $target) }
}
function Activate-Cx([string]$Id) {
    if ($CxCurrent -cne $Id) {
        if ($CxCurrent) { Replace-CxText 'previous' $CxCurrent }; Replace-CxText 'active' $Id
    }
    Read-CxActive
}
function Remove-CxOwnedTree([string]$Target) {
    $absolute = [IO.Path]::GetFullPath($Target)
    $boundary = $Prefix.TrimEnd('\') + '\'
    if (!$absolute.StartsWith($boundary, [StringComparison]::OrdinalIgnoreCase)) { Fail-Cx integrity 'cleanup target escapes owned installation' }
    $part = $absolute
    while ($part.Length -ge $Prefix.Length) { Reject-CxLink $part; $parent = [IO.Path]::GetDirectoryName($part); if ($parent -eq $part -or !$parent) { break }; $part = $parent }
    try { Remove-Item -LiteralPath $absolute -Recurse -Force -ErrorAction Stop } catch { $CxPending.Add($absolute) }
}
try {
    if ([Environment]::OSVersion.Platform -ne [PlatformID]::Win32NT -or ![Environment]::Is64BitOperatingSystem) { Fail-Cx unsupported-platform 'a Windows x64 host is required' }
    $architecture = $env:PROCESSOR_ARCHITEW6432
    if (!$architecture) { $architecture = $env:PROCESSOR_ARCHITECTURE }
    if ($architecture -ne 'AMD64') { Fail-Cx unsupported-platform 'only the tested native Windows x64 host is supported' }
    if ($Rollback -and $Uninstall) { Fail-Cx arguments 'choose rollback or uninstall' }
    if (!$Prefix) { $Prefix = Join-Path $env:LOCALAPPDATA 'CX' }
    if ($Prefix -notmatch '^(?:[A-Za-z]:[\\/]|\\\\[^\\]+\\[^\\]+[\\/])' -or $Prefix.IndexOfAny([char[]]@(0,9,10,13)) -ge 0) { Fail-Cx arguments 'installation prefix must be an absolute Windows directory' }
    $Prefix = [IO.Path]::GetFullPath($Prefix).TrimEnd('\','/')
    if ($Prefix -eq [IO.Path]::GetPathRoot($Prefix).TrimEnd('\')) { Fail-Cx arguments 'cannot install into a drive root' }
    $owner = Join-Path $Prefix 'state\owner'
    Reject-CxLink $owner
    if ((Test-Path -LiteralPath $Prefix) -and !(Test-Path -LiteralPath $owner) -and [IO.Directory]::EnumerateFileSystemEntries($Prefix).GetEnumerator().MoveNext()) { Fail-Cx managed 'the existing prefix is not owned by this installer' }
    foreach ($name in @('','state','state\versions','toolchains','targets','bin','libexec','.stage')) {
        $folder = if ($name) { Join-Path $Prefix $name } else { $Prefix }
        $null = [IO.Directory]::CreateDirectory($folder); Reject-CxLink $folder
    }
    if ((Test-Path -LiteralPath $owner) -and [IO.File]::ReadAllText($owner).Trim() -cne 'cx-user-install/1') { Fail-Cx managed 'another installer owns this prefix' }
    $lockFile = Join-Path $Prefix '.install.lock'; Reject-CxLink $lockFile
    try { $CxLock = New-Object IO.FileStream($lockFile, [IO.FileMode]::OpenOrCreate, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None, 4096, [IO.FileOptions]::DeleteOnClose) } catch { Fail-Cx busy 'another installation is running; activation was not changed' }
    $CxStage = Join-Path $Prefix ('.stage\install.' + [Guid]::NewGuid().ToString('N'))
    $null = [IO.Directory]::CreateDirectory($CxStage)
    Write-CxText $owner ('cx-user-install/1' + [char]10)
    Read-CxActive
    if ($Rollback) {
        $CxAction = 'rollback'
        if (!$CxPrevious) { Fail-Cx rollback 'no previous SDK is installed' }
        $meta = Join-Path $Prefix ('state\versions\' + $CxPrevious)
        $record = Read-CxRecord $meta ([IO.File]::ReadAllText((Join-Path $meta 'record.sha256')).Trim())
        $sdk = Join-Path $Prefix ('toolchains\' + $CxPrevious)
        Verify-CxTree $sdk $meta $record
        $null = Invoke-Cx (Join-Path $sdk 'bin\cx.exe') @('toolchain','verify',$sdk,'--sha256',$CxPrevious,'--json') $CxStage 'rollback-verify'
        Activate-Cx $CxPrevious
    } elseif ($Uninstall) {
        $CxAction = 'uninstall'; $record = @{}
        foreach ($name in @('active','previous')) { Remove-Item -LiteralPath (Join-Path $Prefix ('state\' + $name)) -Force -ErrorAction SilentlyContinue }
        if (Test-Path -LiteralPath (Join-Path $Prefix 'state\selector.sha256')) {
            $digest = [IO.File]::ReadAllText((Join-Path $Prefix 'state\selector.sha256')).Trim()
            foreach ($name in @('cx.exe','cxc.exe')) {
                $file = Join-Path $Prefix ('bin\' + $name)
                if ((Test-Path -LiteralPath $file) -and (Hash-Cx $file) -ceq $digest) {
                    try { Remove-Item -LiteralPath $file -Force } catch { $CxPending.Add($file) }
                }
            }
        }
        if (Test-Path -LiteralPath (Join-Path $Prefix 'state\user-path-entry')) {
            $entry = [IO.File]::ReadAllText((Join-Path $Prefix 'state\user-path-entry')).TrimEnd([char]13,[char]10)
            $userPath = Read-CxUserPath; $path = $userPath.value
            $parts = @($path.Split(';') | Where-Object { ![string]::Equals($_.Replace('/','\').TrimEnd('\'), $entry.TrimEnd('\'), [StringComparison]::OrdinalIgnoreCase) })
            $next = $parts -join ';'
            if ($next -cne $path) { Write-CxUserPath $next $userPath.kind; $CxPathChanged = $true }
        }
        if ($Purge) {
            foreach ($meta in [IO.Directory]::EnumerateDirectories((Join-Path $Prefix 'state\versions'))) {
                $id = [IO.Path]::GetFileName($meta)
                if (!(Is-CxDigest $id)) { Fail-Cx integrity 'invalid owned SDK directory' }
                $saved = Read-CxRecord $meta ([IO.File]::ReadAllText((Join-Path $meta 'record.sha256')).Trim())
                $sdk = Join-Path $Prefix ('toolchains\' + $id)
                Verify-CxTree $sdk $meta $saved
                Remove-CxOwnedTree $sdk
                # A running Windows process can hold payloads open. Keep their
                # ownership receipt so a later cleanup can still verify them.
                if (!(Test-Path -LiteralPath $sdk)) { Remove-CxOwnedTree $meta }
            }
        }
        $CxCurrent = ''; $CxPrevious = ''
    } else {
        if (!$From -or !$RecordSha256) { Fail-Cx arguments 'local installation requires -From and -RecordSha256' }
        $From = [IO.Path]::GetFullPath($From)
        $record = Read-CxRecord $From $RecordSha256
        if ($Version -and $Version -cne $record['version']) { Fail-Cx version 'asset does not match requested version' }
        if ($Channel -and $Channel -cne $record['channel']) { Fail-Cx channel 'asset does not match requested channel' }
        if ((Hash-Cx (Join-Path $From 'installer')) -cne $record['script_sha256']) { Fail-Cx integrity 'installer payload digest mismatch' }
        $source = Join-Path $From 'sdk'
        Verify-CxTree $source $From $record
        [Console]::Error.WriteLine('Verifying and installing complete CX ' + $record['version'] + ' SDK...')
        $null = Invoke-Cx (Join-Path $source 'bin\cx.exe') @('toolchain','verify',$source,'--sha256',$record['sdk_sha256'],'--json') $CxStage 'source-verify'
        $null = Invoke-Cx (Join-Path $source 'bin\cx.exe') @('toolchain','install',$source,'--sha256',$record['sdk_sha256'],'--json') $CxStage 'install'
        $sdk = Join-Path $Prefix ('toolchains\' + $record['sdk_sha256'])
        Verify-CxTree $sdk $From $record
        $null = Invoke-Cx (Join-Path $sdk 'bin\cx.exe') @('toolchain','verify',$sdk,'--sha256',$record['sdk_sha256'],'--json') $CxStage 'installed-verify'
        $null = Invoke-Cx (Join-Path $sdk 'bin\cx.exe') @('new','smoke') $CxStage 'new'
        $null = Invoke-Cx (Join-Path $sdk 'bin\cx.exe') @('run','--offline','-j1') (Join-Path $CxStage 'smoke') 'smoke'
        $CxSmoke = $true
        $meta = Join-Path $Prefix ('state\versions\' + $record['sdk_sha256'])
        $null = [IO.Directory]::CreateDirectory($meta)
        foreach ($name in @('install.cx','files.tsv','links.tsv','paths.bin')) { Copy-Item -LiteralPath (Join-Path $From $name) -Destination (Join-Path $meta $name) -Force }
        Write-CxText (Join-Path $meta 'record.sha256') ($RecordSha256 + [char]10)
        Copy-Item -LiteralPath (Join-Path $CxStage 'smoke.stdout') -Destination (Join-Path $meta 'smoke.log') -Force
        Copy-Item -LiteralPath (Join-Path $From 'installer') -Destination (Join-Path $Prefix 'libexec\install.ps1') -Force
        $selector = Join-Path $sdk 'bin\cx-select.exe'
        if (!(Test-Path -LiteralPath $selector)) { Fail-Cx bootstrap 'asset must contain precompiled native cx-select.exe' }
        foreach ($name in @('cx.exe','cxc.exe')) {
            $destination = Join-Path $Prefix ('bin\' + $name)
            if ((Test-Path -LiteralPath $destination) -and (Hash-Cx $destination) -cne (Hash-Cx $selector)) { Fail-Cx managed 'selector ABI update needs an external installer after closing running CX commands' }
            if (!(Test-Path -LiteralPath $destination)) { Copy-Item -LiteralPath $selector -Destination $destination }
        }
        Write-CxText (Join-Path $Prefix 'state\selector.sha256') ((Hash-Cx $selector) + [char]10)
        if (!$NoModifyPath) {
            $entry = Join-Path $Prefix 'bin'
            $userPath = Read-CxUserPath; $path = $userPath.value
            $found = $false
            foreach ($part in ($path -split ';')) { if ([string]::Equals($part.Replace('/','\').TrimEnd('\'),$entry.TrimEnd('\'),[StringComparison]::OrdinalIgnoreCase)) { $found = $true } }
            if (!$found) {
                $next = $entry; if ($path) { $next += ';' + $path }
                Write-CxUserPath $next $userPath.kind
                Write-CxText (Join-Path $Prefix 'state\user-path-entry') ($entry + [char]10); $CxPathChanged = $true
            }
            if (!(($env:Path -split ';') | Where-Object { [string]::Equals($_.Replace('/','\').TrimEnd('\'),$entry.TrimEnd('\'),[StringComparison]::OrdinalIgnoreCase) })) { $env:Path = $entry + ';' + $env:Path }
        }
        Activate-Cx $record['sdk_sha256']
    }
    $CxResult = [ordered]@{format='cx-install/1';ok=($CxPending.Count -eq 0);status=$(if ($CxPending.Count) {'pending-cleanup'} else {'complete'});exitCode=$(if ($CxPending.Count) {1} else {0});action=$CxAction;host='windows-x64-gnu';version=[string]$record['version'];channel=[string]$record['channel'];sdkSha256=[string]$record['sdk_sha256'];prefix=$Prefix;current=$CxCurrent;previous=$CxPrevious;pathChanged=$CxPathChanged;smokeTested=$CxSmoke;pendingCleanup=@($CxPending.ToArray())}
    if ($Json) { $CxResult | ConvertTo-Json -Depth 8 -Compress } else { Write-Output ('CX ' + $CxAction + ': ' + $Prefix + '\bin') }
    if ($CxPending.Count) { throw 'Some installed files remain in use; pending cleanup was recorded.' }
} catch {
    if (!$CxResult) {
        $code = 'io'; if ($_.Exception.Data.Contains('cxCode')) { $code = $_.Exception.Data['cxCode'] }
        $failure = [ordered]@{format='cx-error/1';schema=1;ok=$false;status='failed';command='install';exitCode=1;error=@{code=$code;message=$_.Exception.Message};diagnostics=@()}
        if ($Json) { $failure | ConvertTo-Json -Depth 6 -Compress } else { [Console]::Error.WriteLine('cx-install[' + $code + '] ' + $_.Exception.Message) }
    }
    throw
} finally {
    if ($CxLock) { $CxLock.Dispose() }
    if ($CxStage -and (Test-Path -LiteralPath $CxStage)) { try { Remove-CxOwnedTree $CxStage } catch {} }
}


