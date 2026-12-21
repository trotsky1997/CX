# SPDX-License-Identifier: Apache-2.0
# Opt-in real upgrade between complete SDK assets with different selectors.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Prefix,
    [Parameter(Mandatory=$true)][string]$Index,
    [Parameter(Mandatory=$true)][string]$IndexSha256,
    [Parameter(Mandatory=$true)][string]$Archive,
    [Parameter(Mandatory=$true)][string]$NewSelectorSha256,
    [Parameter(Mandatory=$true)][string]$Out
)
$ErrorActionPreference='Stop';$Utf8=New-Object Text.UTF8Encoding($false)
$Installer=Join-Path (Split-Path $PSScriptRoot) 'install\install.ps1'
$Ps=Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'
$Entry=Join-Path $Prefix 'bin\cx.exe';$Cxc=Join-Path $Prefix 'bin\cxc.exe'
$Rows=New-Object 'System.Collections.Generic.List[object]';$Checks=New-Object 'System.Collections.Generic.List[string]'
$Report=[ordered]@{format='cx.install-windows-selector/1';ok=$false;prefix=$Prefix;sourceSha256=(Get-FileHash -LiteralPath $Installer -Algorithm SHA256).Hash.ToLowerInvariant();responses=$Rows;checks=$Checks}
function Check([bool]$Value,[string]$Label){if(!$Value){throw ('failed: '+$Label)};$Checks.Add($Label)}
function Quote([string]$Value){$text='"';$slashes=0;foreach($ch in $Value.ToCharArray()){if($ch -eq '\'){$slashes++;continue};if($ch -eq '"'){$text+=('\'*(2*$slashes+1))}else{$text+=('\'*$slashes)};$text+=$ch;$slashes=0};return $text+('\'*(2*$slashes))+'"'}
function Call([string]$Label,[string]$Exe,[string[]]$ArgsList){
    $s=New-Object Diagnostics.ProcessStartInfo;$s.FileName=$Exe;$s.Arguments=(($ArgsList|ForEach-Object{Quote $_})-join ' ')
    $s.UseShellExecute=$false;$s.CreateNoWindow=$true;$s.RedirectStandardOutput=$true;$s.RedirectStandardError=$true;$s.StandardOutputEncoding=$Utf8;$s.StandardErrorEncoding=$Utf8
    $s.WorkingDirectory=$Prefix;$s.EnvironmentVariables['PATH']=Join-Path $env:SystemRoot 'System32'
    $p=New-Object Diagnostics.Process;$p.StartInfo=$s;$null=$p.Start();$stdout=$p.StandardOutput.ReadToEndAsync();$stderr=$p.StandardError.ReadToEndAsync()
    if(!$p.WaitForExit(900000)){throw 'selector test timed out'}
    $row=[ordered]@{label=$Label;exitCode=$p.ExitCode;stdout=$stdout.Result;stderr=$stderr.Result}
    try{$row.response=$stdout.Result|ConvertFrom-Json}catch{}
    $Rows.Add($row);$p.Dispose();return $row
}
function Upgrade([string]$Label){
    return Call $Label $Ps @('-NoProfile','-ExecutionPolicy','Bypass','-File',$Installer,'-Offline','-Index',$Index,'-IndexSha256',$IndexSha256,'-Archive',$Archive,'-Channel','preview','-Prefix',$Prefix,'-NoModifyPath','-Json')
}
function Active{return [IO.File]::ReadAllText((Join-Path $Prefix 'state\active')).Trim()}
try{
    $old=Active;$bytes=[IO.File]::ReadAllBytes($Entry);$oldSelector=(Get-FileHash -LiteralPath $Entry -Algorithm SHA256).Hash.ToLowerInvariant()
    $Report.oldSdk=$old;$Report.oldSelectorSha256=$oldSelector;$Report.newSelectorSha256=$NewSelectorSha256
    Check ($oldSelector -cne $NewSelectorSha256) 'fixture really changes native selector bytes'
    $lock=[IO.File]::Open($Entry,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
    try{
        $row=Upgrade 'occupied-selector'
        Check ($row.exitCode -ne 0 -and $row.response.error.code -ceq 'busy') 'occupied selector refuses replacement'
        Check ((Active) -ceq $old) 'busy replacement preserves active SDK'
        Check ((Get-FileHash -LiteralPath $Entry -Algorithm SHA256).Hash.ToLowerInvariant() -ceq $oldSelector) 'busy replacement preserves old selector bytes'
    }finally{$lock.Dispose()}
    try{
        $changed=New-Object byte[] ($bytes.Length+1);[Array]::Copy($bytes,$changed,$bytes.Length);[IO.File]::WriteAllBytes($Entry,$changed)
        $row=Upgrade 'modified-selector'
        Check ($row.exitCode -ne 0 -and $row.response.error.code -ceq 'managed') 'changed selector refuses overwrite'
        Check ((Active) -ceq $old -and (Get-Item -LiteralPath $Entry).Length -eq $changed.Length) 'changed user data and active SDK remain'
    }finally{[IO.File]::WriteAllBytes($Entry,$bytes)}
    $row=Upgrade 'external-selector-upgrade'
    Check ($row.exitCode -eq 0 -and $row.response.smokeTested -and $row.response.previous -ceq $old) 'external upgrade installs and activates complete second SDK'
    $current=Active;$Report.newSdk=$current
    foreach($file in @($Entry,$Cxc)){Check ((Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant() -ceq $NewSelectorSha256) 'both native selectors have new pinned bytes'}
    $row=Call 'new-cx-selector' $Entry @('toolchain','--json');Check ($row.exitCode -eq 0 -and $row.response.family -ceq 'cxc') 'new CX selector runs with System32-only PATH'
    $row=Call 'new-cxc-selector' $Cxc @('--version');Check ($row.exitCode -eq 0) 'new CXC selector runs with System32-only PATH'
    $row=Call 'new-selector-rollback' $Entry @('upgrade','--rollback','--json');Check ($row.exitCode -eq 0 -and $row.response.current -ceq $old) 'new selector retains verified rollback to older SDK'
    $row=Call 'external-final-purge' $Ps @('-NoProfile','-ExecutionPolicy','Bypass','-File',$Installer,'-Prefix',$Prefix,'-Uninstall','-Purge','-Json')
    Check ($row.exitCode -eq 0 -and !$row.response.pendingCleanup.Count) 'both complete SDK generations clean up'
    Check (!(Test-Path -LiteralPath $Entry) -and !(Test-Path -LiteralPath $Cxc) -and !(Test-Path -LiteralPath (Join-Path $Prefix ('toolchains\'+$current))) -and !(Test-Path -LiteralPath (Join-Path $Prefix ('toolchains\'+$old)))) 'upgrade test leaves no owned executable payloads'
    $Report.ok=$true
}catch{$Report.failure=$_.Exception.Message;throw}
finally{$Report.responseCount=$Rows.Count;$Report.checkCount=$Checks.Count;[IO.File]::WriteAllText([IO.Path]::GetFullPath($Out),($Report|ConvertTo-Json -Depth 18),$Utf8)}
