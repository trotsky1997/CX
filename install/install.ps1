# SPDX-License-Identifier: Apache-2.0
# Pinned local complete-host installation; PowerShell 5.1 and .NET.
[CmdletBinding()]
param(
    [string]$From, [string]$RecordSha256, [string]$Version,
    [string]$Index, [string]$IndexSha256, [string]$Archive,
    [ValidateSet('stable','preview')][string]$Channel,
    [string]$Prefix = $env:CX_INSTALL,
    [switch]$Offline, [switch]$NoModifyPath, [switch]$Json,
    [switch]$Rollback, [switch]$Uninstall, [switch]$Purge
)
$ErrorActionPreference = 'Stop'
$CxStage = $null; $CxLock = $null; $CxResult = $null
$CxAction = 'install'; $CxPathChanged = $false; $CxSmoke = $false; $CxCpp2Smoke = $false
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
function Fetch-Cx([string]$Url, [string]$Destination, [long]$Limit) {
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    $uri = New-Object Uri($Url)
    for ($redirect=0; $redirect -le 5; $redirect++) {
        if ($uri.Scheme -cne 'https' -or $uri.UserInfo -or $uri.Fragment) { Fail-Cx download 'download URL must use HTTPS without credentials or fragments' }
        $request = [Net.HttpWebRequest]::Create($uri)
        $request.AllowAutoRedirect=$false; $request.Timeout=30000; $request.ReadWriteTimeout=30000
        $response=$request.GetResponse()
        try {
            $status=[int]$response.StatusCode
            if ($status -ge 300 -and $status -lt 400) {
                if ($redirect -eq 5 -or !$response.Headers['Location']) { Fail-Cx download 'too many or invalid HTTPS redirects' }
                $uri=New-Object Uri($uri,$response.Headers['Location']); continue
            }
            if ($status -ne 200 -or $response.ContentLength -gt $Limit) { Fail-Cx integrity 'download status or declared size is invalid' }
            $input=$response.GetResponseStream()
            $output=New-Object IO.FileStream(($Destination+'.part'),[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
            try {
                $buffer=New-Object byte[] 65536; [long]$total=0; $watch=[Diagnostics.Stopwatch]::StartNew()
                while (($count=$input.Read($buffer,0,$buffer.Length)) -gt 0) {
                    $total+=$count
                    if ($total -gt $Limit -or $watch.Elapsed.TotalSeconds -gt 1800) { Fail-Cx download 'download exceeded its size or time limit' }
                    $output.Write($buffer,0,$count)
                }
            } finally { $input.Dispose(); $output.Dispose() }
            [IO.File]::Move(($Destination+'.part'),$Destination); return
        } finally { $response.Dispose() }
    }
    Fail-Cx download 'HTTPS download did not complete'
}
function Read-CxRelease([string]$File) {
    if ((Get-Item -LiteralPath $File).Length -gt 4096) { Fail-Cx integrity 'release record is too large' }
    $allowed=@('format','host','version','channel','archive_format','archive_url','archive_sha256','archive_size','expanded_size','members','record_sha256')
    $release=@{}
    foreach($line in [IO.File]::ReadAllText($File,$CxUtf8).Split([char]10)) {
        if($line -eq ''){continue}
        if($line -cnotmatch '^([a-z_0-9]+) ([A-Za-z0-9_+./:?&=%!~-]+)$'){Fail-Cx integrity 'invalid release record field'}
        $key=$Matches[1];$value=$Matches[2]
        if($allowed -cnotcontains $key -or $release.ContainsKey($key)){Fail-Cx integrity 'unknown or duplicate release record field'}
        $release[$key]=$value
    }
    if($release.Count -ne $allowed.Count -or $release['format'] -cne 'cx-install-release/1' -or $release['host'] -cne 'windows-x64-gnu' -or $release['archive_format'] -cne 'zip-regular/1'){Fail-Cx unsupported-platform 'release must provide a Windows x64 regular ZIP asset'}
    if($release['version'] -cnotmatch '^[A-Za-z0-9][A-Za-z0-9.+_-]{0,100}$' -or @('stable','preview') -cnotcontains $release['channel']){Fail-Cx integrity 'invalid release version or channel'}
    foreach($key in @('archive_sha256','record_sha256')){if(!(Is-CxDigest $release[$key])){Fail-Cx integrity 'invalid release digest'}}
    foreach($key in @('archive_size','expanded_size','members')){if($release[$key] -cnotmatch '^[1-9][0-9]{0,9}$'){Fail-Cx integrity 'invalid release size or member count'}}
    if([long]$release['archive_size'] -gt 2147483648 -or [long]$release['expanded_size'] -gt 8589934592 -or [long]$release['members'] -gt 100000){Fail-Cx integrity 'release exceeds bootstrap limits'}
    $uri=New-Object Uri($release['archive_url'])
    if($uri.Scheme -cne 'https' -or $uri.UserInfo -or $uri.Fragment){Fail-Cx integrity 'release download URL must use HTTPS without credentials or fragments'}
    if($Version -and $release['version'] -cne $Version){Fail-Cx version 'release does not match requested version'}
    if($release['channel'] -cne $Channel){Fail-Cx channel 'release does not match requested channel'}
    return $release
}
function Unpack-CxRelease([string]$File,[hashtable]$Release) {
    Add-Type -AssemblyName System.IO.Compression
    $stream=New-Object IO.FileStream($File,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
    $zip=New-Object IO.Compression.ZipArchive($stream,[IO.Compression.ZipArchiveMode]::Read)
    $destination=Join-Path $CxStage 'asset'
    try {
        if($zip.Entries.Count -ne [int]$Release['members']){Fail-Cx integrity 'ZIP member count disagrees with release'}
        $names=New-Object 'System.Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
        [long]$total=0
        foreach($entry in $zip.Entries){
            $name=$entry.FullName; Safe-CxRelative $name
            if($name -cnotmatch '^(?:install\.cx|files\.tsv|links\.tsv|paths\.bin|installer|sdk/.+)$' -or !$names.Add($name)){Fail-Cx integrity 'unexpected or case-colliding ZIP member'}
            $mode=($entry.ExternalAttributes -shr 16) -band 0xffff
            if(($mode -band 0xf000) -ne 0x8000 -or @([int]0x1a4,[int]0x1ed) -notcontains ($mode -band 0xfff) -or ($entry.ExternalAttributes -band 0x410)){Fail-Cx integrity 'ZIP must contain regular files with supported modes only'}
            if($entry.Length -gt 1073741824){Fail-Cx integrity 'ZIP member exceeds size limit'}
            $total+=$entry.Length
            if($total -gt [long]$Release['expanded_size']){Fail-Cx integrity 'ZIP exceeds release expansion budget'}
        }
        if($total -ne [long]$Release['expanded_size']){Fail-Cx integrity 'ZIP expansion disagrees with release'}
        $null=[IO.Directory]::CreateDirectory($destination)
        foreach($entry in $zip.Entries){
            $target=Join-Path $destination $entry.FullName.Replace('/','\')
            $null=[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target))
            $input=$entry.Open();$output=New-Object IO.FileStream($target,[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None)
            try{
                $buffer=New-Object byte[] 65536;[long]$written=0
                while(($count=$input.Read($buffer,0,$buffer.Length)) -gt 0){$written+=$count;if($written -gt $entry.Length){Fail-Cx integrity 'ZIP member exceeded declared size'};$output.Write($buffer,0,$count)}
                if($written -ne $entry.Length){Fail-Cx integrity 'ZIP member is truncated'}
            }finally{$input.Dispose();$output.Dispose()}
        }
    }finally{$zip.Dispose();$stream.Dispose()}
    return $destination
}
function Resolve-CxRelease {
    if(!$script:Channel){
        $script:Channel='stable'
        if($CxCurrent){$meta=Join-Path $Prefix ('state\versions\'+$CxCurrent);$old=Read-CxRecord $meta ([IO.File]::ReadAllText((Join-Path $meta 'record.sha256')).Trim());$script:Channel=$old['channel']}
    }
    if(!$Index){
        $ref=$Channel;if($Version){if($Version -cnotmatch '^[A-Za-z0-9][A-Za-z0-9.+_-]{0,100}$'){Fail-Cx arguments 'invalid version selector'};$ref=$Version}
        $script:Index='https://trotsky1997.github.io/CX/releases/'+$ref+'/windows-x64-gnu.cx'
    }
    $file=Join-Path $CxStage 'release.cx'
    if($Index.StartsWith('https://',[StringComparison]::Ordinal)){
        if($Offline){Fail-Cx offline 'offline release installation needs a local pinned index and archive'}
        Fetch-Cx $Index $file 4096
    }else{
        Reject-CxLink $Index
        if(!$IndexSha256){Fail-Cx arguments 'a local index requires -IndexSha256'}
        if(!(Test-Path -LiteralPath $Index -PathType Leaf) -or (Get-Item -LiteralPath $Index).Length -gt 4096){Fail-Cx integrity 'local release index is missing or too large'}
        Copy-Item -LiteralPath $Index -Destination $file
    }
    if($IndexSha256 -and (!(Is-CxDigest $IndexSha256) -or (Hash-Cx $file) -cne $IndexSha256)){Fail-Cx integrity 'release index digest mismatch'}
    $release=Read-CxRelease $file
    $archiveFile=$Archive
    if(!$archiveFile){if($Offline){Fail-Cx offline 'offline release installation requires -Archive'};$archiveFile=Join-Path $CxStage 'archive.zip';Fetch-Cx $release['archive_url'] $archiveFile ([long]$release['archive_size'])}
    Reject-CxLink $archiveFile
    if(!(Test-Path -LiteralPath $archiveFile -PathType Leaf) -or (Get-Item -LiteralPath $archiveFile).Length -ne [long]$release['archive_size'] -or (Hash-Cx $archiveFile) -cne $release['archive_sha256']){Fail-Cx integrity 'archive size or digest mismatch'}
    $directory=Unpack-CxRelease $archiveFile $release
    $asset=Read-CxRecord $directory $release['record_sha256']
    if($asset['version'] -cne $release['version'] -or $asset['channel'] -cne $release['channel']){Fail-Cx integrity 'asset identity disagrees with release'}
    return @{directory=$directory;pin=$release['record_sha256'];releaseSha256=(Hash-Cx $file);archiveSha256=$release['archive_sha256'];archiveBytes=[long]$release['archive_size']}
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
function Verify-CxTree([string]$Sdk, [string]$Meta, [hashtable]$Record, [switch]$AllowMissing) {
    Reject-CxLink $Sdk
    $present = Test-Path -LiteralPath $Sdk -PathType Container
    if (!$present -and (!$AllowMissing -or (Test-Path -LiteralPath $Sdk))) { Fail-Cx integrity 'SDK tree is missing or has the wrong type' }
    $manifest = Join-Path $Sdk 'toolchain.json'
    if (Test-Path -LiteralPath $manifest) {
        if ((Hash-Cx $manifest) -cne $Record['sdk_sha256']) { Fail-Cx integrity 'SDK manifest digest mismatch' }
    } elseif (!$AllowMissing) { Fail-Cx integrity 'SDK manifest is missing' }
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
        # Purge is allowed to resume after Windows removed only part of an
        # immutable SDK. Every remaining member still needs its pinned digest;
        # unknown members and changed contents remain hard errors.
        if ($AllowMissing -and !(Test-Path -LiteralPath $file)) { continue }
        if (!(Test-Path -LiteralPath $file -PathType Leaf) -or (Hash-Cx $file) -cne $fields[0]) { Fail-Cx integrity 'SDK file checksum verification failed' }
    }
    $queue = New-Object 'System.Collections.Generic.Queue[string]'
    if ($present) { $queue.Enqueue($Sdk) }; $count = 0
    while ($queue.Count) {
        $folder = $queue.Dequeue(); Reject-CxLink $folder
        foreach ($entry in [IO.Directory]::EnumerateFileSystemEntries($folder)) {
            Reject-CxLink $entry
            if ([IO.File]::GetAttributes($entry) -band [IO.FileAttributes]::Directory) { $queue.Enqueue($entry); continue }
            $name = $entry.Substring($Sdk.TrimEnd('\').Length + 1).Replace('\', '/')
            if (!$expected.Contains($name)) { Fail-Cx integrity 'untracked SDK member' }; $count++
        }
    }
    if (!$AllowMissing -and $count -ne $expected.Count) { Fail-Cx integrity 'SDK member inventory mismatch' }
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
    foreach ($key in @('CX_CXC','CX_CXX','CX_SCANNER','CX_CPPFRONT_ROOT','CX_CPPFRONT','CX_CPPFRONT_INCLUDE','CX_CPPFRONT_SHA256','CPATH','CPLUS_INCLUDE_PATH','C_INCLUDE_PATH','GCC_EXEC_PREFIX','COMPILER_PATH','LIBRARY_PATH')) { $start.EnvironmentVariables.Remove($key) }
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
                Verify-CxTree $sdk $meta $saved -AllowMissing
                if (Test-Path -LiteralPath $sdk) { Remove-CxOwnedTree $sdk }
                # A running Windows process can hold payloads open. Keep their
                # ownership receipt so a later cleanup can still verify them.
                if (!(Test-Path -LiteralPath $sdk)) { Remove-CxOwnedTree $meta }
            }
        }
        $CxCurrent = ''; $CxPrevious = ''
    } else {
        if ($From -and ($Index -or $IndexSha256 -or $Archive)) { Fail-Cx arguments 'choose a local asset directory or a release index' }
        if (!$From) { $resolved=Resolve-CxRelease; $From=$resolved.directory; $RecordSha256=$resolved.pin }
        if (!$RecordSha256) { Fail-Cx arguments 'local installation requires -From and -RecordSha256' }
        $From = [IO.Path]::GetFullPath($From)
        $record = Read-CxRecord $From $RecordSha256
        if ($Version -and $Version -cne $record['version']) { Fail-Cx version 'asset does not match requested version' }
        if ($Channel -and $Channel -cne $record['channel']) { Fail-Cx channel 'asset does not match requested channel' }
        if ((Hash-Cx (Join-Path $From 'installer')) -cne $record['script_sha256']) { Fail-Cx integrity 'installer payload digest mismatch' }
        $source = Join-Path $From 'sdk'
        Verify-CxTree $source $From $record
        $builtin = Join-Path $source 'lib\cxc'
        foreach ($component in @('libexec/cxc/cppfront.exe','share/cxc/sdk.json','share/cxc/cpp2.json','share/cxc/licenses/cppfront-LICENSE','include/cxc/cpp2/cpp2ad_stack.h','include/cxc/cpp2/cpp2regex.h','include/cxc/cpp2/cpp2regex.h2','include/cxc/cpp2/cpp2taylor.h','include/cxc/cpp2/cpp2taylor.h2','include/cxc/cpp2/cpp2util.h')) {
            if (!(Test-Path -LiteralPath (Join-Path $builtin $component) -PathType Leaf)) { Fail-Cx capability 'complete host SDK must include CXC built-in Cpp2 and all support files; use a current complete host asset' }
        }
        [Console]::Error.WriteLine('Verifying and installing complete CX ' + $record['version'] + ' SDK...')
        $null = Invoke-Cx (Join-Path $source 'bin\cx.exe') @('toolchain','verify',$source,'--sha256',$record['sdk_sha256'],'--json') $CxStage 'source-verify'
        $null = Invoke-Cx (Join-Path $source 'bin\cx.exe') @('toolchain','install',$source,'--sha256',$record['sdk_sha256'],'--json') $CxStage 'install'
        $sdk = Join-Path $Prefix ('toolchains\' + $record['sdk_sha256'])
        Verify-CxTree $sdk $From $record
        $null = Invoke-Cx (Join-Path $sdk 'bin\cx.exe') @('toolchain','verify',$sdk,'--sha256',$record['sdk_sha256'],'--json') $CxStage 'installed-verify'
        $null = Invoke-Cx (Join-Path $sdk 'bin\cx.exe') @('new','smoke') $CxStage 'new'
        $null = Invoke-Cx (Join-Path $sdk 'bin\cx.exe') @('run','--offline','-j1') (Join-Path $CxStage 'smoke') 'smoke'
        $frontend = (Invoke-Cx (Join-Path $sdk 'bin\cx.exe') @('tool','cppfront','--json') $CxStage 'cpp2') | ConvertFrom-Json
        if ($frontend.provider -cne 'cxc' -or $frontend.builtin -ne $true) { Fail-Cx capability 'Cpp2 frontend must be built into the selected CXC SDK' }
        $null = Invoke-Cx (Join-Path $sdk 'bin\cx.exe') @('new','smoke-cpp2','--cpp2','--cpp','29') $CxStage 'cpp2-new'
        $null = Invoke-Cx (Join-Path $sdk 'bin\cx.exe') @('run','--offline','-j1') (Join-Path $CxStage 'smoke-cpp2') 'cpp2-smoke'
        $CxSmoke = $true; $CxCpp2Smoke = $true
        $meta = Join-Path $Prefix ('state\versions\' + $record['sdk_sha256'])
        $null = [IO.Directory]::CreateDirectory($meta)
        foreach ($name in @('install.cx','files.tsv','links.tsv','paths.bin')) { Copy-Item -LiteralPath (Join-Path $From $name) -Destination (Join-Path $meta $name) -Force }
        if ($resolved) { Copy-Item -LiteralPath (Join-Path $CxStage 'release.cx') -Destination (Join-Path $meta 'release.cx') -Force }
        Write-CxText (Join-Path $meta 'record.sha256') ($RecordSha256 + [char]10)
        Copy-Item -LiteralPath (Join-Path $CxStage 'smoke.stdout') -Destination (Join-Path $meta 'smoke.log') -Force
        foreach ($name in @('cpp2.stdout','cpp2-smoke.stdout')) { Copy-Item -LiteralPath (Join-Path $CxStage $name) -Destination (Join-Path $meta $name) -Force }
        Copy-Item -LiteralPath (Join-Path $From 'installer') -Destination (Join-Path $Prefix 'libexec\install.ps1') -Force
        $selector = Join-Path $sdk 'bin\cx-select.exe'
        if (!(Test-Path -LiteralPath $selector)) { Fail-Cx bootstrap 'asset must contain precompiled native cx-select.exe' }
        foreach ($name in @('cx.exe','cxc.exe')) {
            $destination = Join-Path $Prefix ('bin\' + $name)
            Reject-CxLink $destination
            if ((Test-Path -LiteralPath $destination) -and (Hash-Cx $destination) -cne (Hash-Cx $selector)) {
                $receipt = Join-Path $Prefix 'state\selector.sha256'
                Reject-CxLink $receipt
                if (!(Test-Path -LiteralPath $receipt)) { Fail-Cx managed 'existing selector has no ownership receipt' }
                $owned = [IO.File]::ReadAllText($receipt).Trim()
                if (!(Is-CxDigest $owned) -or (Hash-Cx $destination) -cne $owned) { Fail-Cx managed 'existing selector was modified; refusing to overwrite it' }
                $next = Join-Path $CxStage ('selector-' + $name)
                Copy-Item -LiteralPath $selector -Destination $next
                try { [IO.File]::Replace($next, $destination, (Join-Path $CxStage ('selector-before-' + $name))) }
                catch { Fail-Cx busy 'selector update is blocked; close running CX/CXC commands and rerun the external installer' }
            }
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
    $CxResult = [ordered]@{format='cx-install/2';ok=($CxPending.Count -eq 0);status=$(if ($CxPending.Count) {'pending-cleanup'} else {'complete'});exitCode=$(if ($CxPending.Count) {1} else {0});action=$CxAction;host='windows-x64-gnu';version=[string]$record['version'];channel=[string]$record['channel'];sdkSha256=[string]$record['sdk_sha256'];prefix=$Prefix;current=$CxCurrent;previous=$CxPrevious;pathChanged=$CxPathChanged;smokeTested=$CxSmoke;cpp2SmokeTested=$CxCpp2Smoke;pendingCleanup=@($CxPending.ToArray())}
    if ($resolved) { $CxResult.releaseRecordSha256=$resolved.releaseSha256; $CxResult.archiveSha256=$resolved.archiveSha256; $CxResult.archiveBytes=$resolved.archiveBytes }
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


