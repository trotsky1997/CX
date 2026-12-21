# SPDX-License-Identifier: Apache-2.0
# Opt-in native Windows test of occupied SDK purge and safe retry.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Prefix,
    [Parameter(Mandatory=$true)][string]$SdkSha256,
    [Parameter(Mandatory=$true)][string]$Out,
    [switch]$ResumePartial,
    [string]$BeforeReport
)
$ErrorActionPreference='Stop';$Utf8=New-Object Text.UTF8Encoding($false)
$Installer=Join-Path (Split-Path $PSScriptRoot) 'install\install.ps1'
$Ps=Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'
$Sdk=Join-Path $Prefix ('toolchains\'+$SdkSha256);$Meta=Join-Path $Prefix ('state\versions\'+$SdkSha256)
$Manifest=Join-Path $Sdk 'toolchain.json'
$Rows=New-Object 'System.Collections.Generic.List[object]';$Checks=New-Object 'System.Collections.Generic.List[string]'
$Report=[ordered]@{format='cx.install-windows-cleanup/1';ok=$false;prefix=$Prefix;sdkSha256=$SdkSha256;resumeRecordedPartial=[bool]$ResumePartial;beforeReport=$BeforeReport;sourceSha256=(Get-FileHash -LiteralPath $Installer -Algorithm SHA256).Hash.ToLowerInvariant();responses=$Rows;checks=$Checks}
function Check([bool]$Value,[string]$Label){if(!$Value){throw ('failed: '+$Label)};$Checks.Add($Label)}
function Quote([string]$Value){$text='"';$slashes=0;foreach($ch in $Value.ToCharArray()){if($ch -eq '\'){$slashes++;continue};if($ch -eq '"'){$text+=('\'*(2*$slashes+1))}else{$text+=('\'*$slashes)};$text+=$ch;$slashes=0};return $text+('\'*(2*$slashes))+'"'}
function Purge([string]$Label){
    $argsList=@('-NoProfile','-ExecutionPolicy','Bypass','-File',$Installer,'-Prefix',$Prefix,'-Uninstall','-Purge','-Json')
    $s=New-Object Diagnostics.ProcessStartInfo;$s.FileName=$Ps;$s.Arguments=(($argsList|ForEach-Object{Quote $_})-join ' ')
    $s.UseShellExecute=$false;$s.CreateNoWindow=$true;$s.RedirectStandardOutput=$true;$s.RedirectStandardError=$true;$s.StandardOutputEncoding=$Utf8;$s.StandardErrorEncoding=$Utf8
    $s.EnvironmentVariables['PATH']=Join-Path $env:SystemRoot 'System32'
    $p=New-Object Diagnostics.Process;$p.StartInfo=$s;$null=$p.Start();$stdout=$p.StandardOutput.ReadToEndAsync();$stderr=$p.StandardError.ReadToEndAsync()
    if(!$p.WaitForExit(900000)){throw 'purge timed out'}
    $row=[ordered]@{label=$Label;exitCode=$p.ExitCode;stdout=$stdout.Result;stderr=$stderr.Result;response=($stdout.Result|ConvertFrom-Json)}
    $Rows.Add($row);$p.Dispose();return $row
}
try{
    Check ($SdkSha256 -cmatch '^[0-9a-f]{64}$') 'bounded SDK identity'
    Check ((Test-Path -LiteralPath $Manifest) -and (Test-Path -LiteralPath $Meta)) 'owned SDK and pinned receipt exist'
    $notes=Join-Path $Prefix 'user-notes.txt';if(!(Test-Path -LiteralPath $notes)){[IO.File]::WriteAllText($notes,'retain user notes',$Utf8)}
    $noteSha=(Get-FileHash -LiteralPath $notes -Algorithm SHA256).Hash
    if(!$ResumePartial){
        $lock=[IO.File]::Open($Manifest,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
        try{$row=Purge 'occupied-purge';Check ($row.exitCode -ne 0 -and $row.response.status -ceq 'pending-cleanup') 'occupied SDK reports pending cleanup'}finally{$lock.Dispose()}
    }
    Check ((Test-Path -LiteralPath $Sdk) -and (Test-Path -LiteralPath $Meta)) 'remaining payload keeps its pinned receipt'
    $original=[IO.File]::ReadAllBytes($Manifest)
    try{
        $modified=New-Object byte[] ($original.Length+1);[Array]::Copy($original,$modified,$original.Length);$modified[$original.Length]=32;[IO.File]::WriteAllBytes($Manifest,$modified)
        $row=Purge 'changed-remainder';Check ($row.exitCode -ne 0 -and $row.response.error.code -ceq 'integrity') 'changed remaining SDK data refuses purge'
        Check ((Test-Path -LiteralPath $Manifest) -and (Test-Path -LiteralPath $Meta)) 'failed integrity check preserves remainder and receipt'
    }finally{[IO.File]::WriteAllBytes($Manifest,$original)}
    $extra=Join-Path $Sdk 'untracked-user-file.txt'
    try{
        [IO.File]::WriteAllText($extra,'never remove untracked data',$Utf8)
        $row=Purge 'untracked-remainder';Check ($row.exitCode -ne 0 -and $row.response.error.code -ceq 'integrity') 'untracked remaining SDK data refuses purge'
        Check ((Test-Path -LiteralPath $extra) -and (Test-Path -LiteralPath $Meta)) 'unknown file and receipt remain after refusal'
    }finally{if(Test-Path -LiteralPath $extra){Remove-Item -LiteralPath $extra}}
    $row=Purge 'retry-released-payload';Check ($row.exitCode -eq 0 -and $row.response.status -ceq 'complete' -and !$row.response.pendingCleanup.Count) 'released partial SDK safely finishes purge'
    Check (!(Test-Path -LiteralPath $Sdk) -and !(Test-Path -LiteralPath $Meta)) 'completed purge removes only its owned SDK and receipt'
    Check ((Get-FileHash -LiteralPath $notes -Algorithm SHA256).Hash -ceq $noteSha) 'user notes retain exact bytes'
    $row=Purge 'idempotent-final-purge';Check ($row.exitCode -eq 0 -and $row.response.status -ceq 'complete') 'completed purge can be repeated'
    $Report.ok=$true
}catch{$Report.failure=$_.Exception.Message;throw}
finally{$Report.responseCount=$Rows.Count;$Report.checkCount=$Checks.Count;[IO.File]::WriteAllText([IO.Path]::GetFullPath($Out),($Report|ConvertTo-Json -Depth 18),$Utf8)}
