# SPDX-License-Identifier: Apache-2.0
# Opt-in real Windows lifecycle test. Inputs are already verified complete SDK assets.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Asset,
    [Parameter(Mandatory=$true)][string]$RecordSha256,
    [Parameter(Mandatory=$true)][string]$Prefix,
    [Parameter(Mandatory=$true)][string]$Project,
    [Parameter(Mandatory=$true)][string]$PreviousSdk,
    [Parameter(Mandatory=$true)][string]$Out
)
$ErrorActionPreference='Stop'
$Utf8=New-Object Text.UTF8Encoding($false)
$Script=Join-Path (Split-Path $PSScriptRoot) 'install\install.ps1'
$Ps=Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'
$Entry=Join-Path $Prefix 'bin\cx.exe'
$Cxc=Join-Path $Prefix 'bin\cxc.exe'
$Results=New-Object 'System.Collections.Generic.List[object]'
$Checks=New-Object 'System.Collections.Generic.List[string]'
$Report=[ordered]@{format='cx.install-windows-lifecycle/2';ok=$false;scope='Supplied complete current SDK assets with mandatory CXC-owned Cpp2; native PowerShell 5.1 and System32-only external PATH. Asset identities identify whether the second SDK is a metadata-only lifecycle fixture.';started=[DateTime]::UtcNow.ToString('o');prefix=$Prefix;asset=$Asset;recordSha256=$RecordSha256;scriptSha256=(Get-FileHash -LiteralPath $Script -Algorithm SHA256).Hash.ToLowerInvariant();responses=$Results;checks=$Checks;smokeReceipts=@()}
function Check([bool]$Condition,[string]$Label) { if(!$Condition){throw ('failed: '+$Label)}; $Checks.Add($Label) }
function Quote([string]$Value) {
    $text='"';$slashes=0
    foreach($ch in $Value.ToCharArray()) {if($ch -eq '\'){$slashes++;continue};if($ch -eq '"'){$text+=('\'*(2*$slashes+1))}else{$text+=('\'*$slashes)};$text+=$ch;$slashes=0}
    return $text+('\'*(2*$slashes))+'"'
}
function Call([string]$Label,[string]$Exe,[string[]]$Arguments,[string]$Directory) {
    $s=New-Object Diagnostics.ProcessStartInfo
    $s.FileName=$Exe;$s.Arguments=(($Arguments|ForEach-Object {Quote $_}) -join ' ')
    $s.WorkingDirectory=$Directory;$s.UseShellExecute=$false;$s.CreateNoWindow=$true
    $s.RedirectStandardOutput=$true;$s.RedirectStandardError=$true;$s.StandardOutputEncoding=$Utf8;$s.StandardErrorEncoding=$Utf8
    $s.EnvironmentVariables['PATH']=Join-Path $env:SystemRoot 'System32'
    foreach($key in @('CX_CXC','CX_CXX','CX_SCANNER','CX_CPPFRONT_ROOT','CX_CPPFRONT','CX_CPPFRONT_INCLUDE','CPATH','CPLUS_INCLUDE_PATH','C_INCLUDE_PATH','GCC_EXEC_PREFIX','COMPILER_PATH','LIBRARY_PATH')){$s.EnvironmentVariables.Remove($key)}
    $p=New-Object Diagnostics.Process;$p.StartInfo=$s;$watch=[Diagnostics.Stopwatch]::StartNew();$null=$p.Start()
    $stdout=$p.StandardOutput.ReadToEndAsync();$stderr=$p.StandardError.ReadToEndAsync()
    if(!$p.WaitForExit(900000)){throw 'child timed out'}
    $row=[ordered]@{label=$Label;executable=$Exe;arguments=$Arguments;exitCode=$p.ExitCode;seconds=$watch.Elapsed.TotalSeconds;stdout=$stdout.Result;stderr=$stderr.Result;externalPath=$s.EnvironmentVariables['PATH'];externalPSModulePath=$s.EnvironmentVariables['PSModulePath']}
    try{$row.response=$stdout.Result|ConvertFrom-Json}catch{}
    $Results.Add($row);$p.Dispose();return $row
}
function Install([string]$Label,[string[]]$Extra) { return Call $Label $Ps (@('-NoProfile','-ExecutionPolicy','Bypass','-File',$Script,'-Prefix',$Prefix,'-From',$Asset,'-RecordSha256',$RecordSha256,'-Offline','-Json')+$Extra) $Prefix }
function UserPath {
    $key=[Microsoft.Win32.Registry]::CurrentUser.OpenSubKey('Environment')
    try{return @{raw=[string]$key.GetValue('Path',$null,[Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames);kind=$key.GetValueKind('Path').ToString()}}finally{$key.Dispose()}
}
function Active {return [IO.File]::ReadAllText((Join-Path $Prefix 'state\active')).Trim()}
function SmokeReceipt([string]$Label,[string]$Sdk) {
    $files=[ordered]@{}
    foreach($name in @('smoke.log','cpp2.stdout','cpp2-smoke.stdout')) {
        $path=Join-Path $Prefix ('state\versions\'+$Sdk+'\'+$name)
        $files[$name]=@{sha256=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant();text=[IO.File]::ReadAllText($path)}
    }
    $Report.smokeReceipts+=@{label=$Label;sdkSha256=$Sdk;files=$files}
    Check ($files['smoke.log'].text.Contains('Hello, smoke!') -and $files['cpp2-smoke.stdout'].text.Contains('Hello, smoke-cpp2!')) ($Label+' retains real ordinary and Cpp2 offline program output')
}
try {
    $before=UserPath;$Report.userPathBefore=$before
    $projectFiles=@{};foreach($file in @('cx.toml','src\main.cpp')){$path=Join-Path $Project $file;if(Test-Path -LiteralPath $path){$projectFiles[$file]=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash}}
    $Report.projectFilesBefore=$projectFiles
    SmokeReceipt 'initial SDK' $PreviousSdk
    $row=Install 'install-current-controller-and-path' @();Check ($row.exitCode -eq 0 -and $row.response.format -ceq 'cx-install/2' -and $row.response.smokeTested -and $row.response.cpp2SmokeTested) 'complete SDK verification and both ordinary and CXC-owned Cpp2 offline smokes before activation'
    $current=Active;$Report.currentSdk=$current;Check ($row.response.previous -ceq $PreviousSdk) 'second SDK preserves previous identity'
    SmokeReceipt 'upgraded SDK' $current
    $after=UserPath;$Report.userPathAfter=$after
    Check ($after.kind -ceq $before.kind) 'User PATH registry value type preserved'
    Check ($after.raw -ceq ((Join-Path $Prefix 'bin')+';'+$before.raw)) 'User PATH raw expandable variables preserved'
    $row=Call 'native-cx-selector' $Entry @('toolchain','--json') $Prefix;Check ($row.exitCode -eq 0 -and $row.response.family -eq 'cxc') 'native CX selector uses bundled CXC'
    $row=Call 'native-cxc-selector' $Cxc @('--version') $Prefix;Check ($row.exitCode -eq 0) 'native CXC selector runs without developer tools on PATH'
    $row=Install 'version-mismatch' @('-Version','missing-version');Check ($row.exitCode -ne 0 -and $row.response.error.code -eq 'version' -and (Active) -ceq $current) 'version mismatch refuses activation'
    $row=Install 'channel-mismatch' @('-Channel','stable');Check ($row.exitCode -ne 0 -and $row.response.error.code -eq 'channel' -and (Active) -ceq $current) 'channel mismatch refuses activation'
    $row=Call 'digest-mismatch' $Ps @('-NoProfile','-ExecutionPolicy','Bypass','-File',$Script,'-Prefix',$Prefix,'-From',$Asset,'-RecordSha256',('0'*64),'-Offline','-Json') $Prefix
    Check ($row.exitCode -ne 0 -and $row.response.error.code -eq 'integrity' -and (Active) -ceq $current) 'record mismatch refuses activation'
    $lock=New-Object IO.FileStream((Join-Path $Prefix '.install.lock'),[IO.FileMode]::OpenOrCreate,[IO.FileAccess]::ReadWrite,[IO.FileShare]::None)
    try{$row=Install 'concurrent-lock' @();Check ($row.exitCode -ne 0 -and $row.response.error.code -eq 'busy' -and (Active) -ceq $current) 'concurrent installer fails before activation'}finally{$lock.Dispose()}
    $row=Call 'installed-upgrade-idempotent' $Entry @('upgrade','--offline','--from',$Asset,'--record-sha256',$RecordSha256,'--json') $Prefix
    Check ($row.exitCode -eq 0 -and !$row.response.pathChanged -and $row.response.current -ceq $current -and $row.response.previous -ceq $PreviousSdk) 'installed upgrade is idempotent'
    Check ((UserPath).raw -ceq $after.raw) 'repeated upgrade does not duplicate PATH entry'
    $row=Call 'rollback-to-A' $Entry @('upgrade','--rollback','--json') $Prefix
    Check ($row.exitCode -eq 0 -and $row.response.current -ceq $PreviousSdk -and $row.response.previous -ceq $current) 'installed selector rolls back to verified SDK A'
    $row=Call 'user-project-after-rollback' $Entry @('run','--offline','-j1') $Project
    Check ($row.exitCode -eq 0 -and $row.stdout.Contains('Hello, first-windows!')) 'existing user project builds and runs after rollback'
    $row=Call 'rollback-to-B' $Entry @('upgrade','--rollback','--json') $Prefix;Check ($row.exitCode -eq 0 -and $row.response.current -ceq $current) 'rollback toggles back to verified SDK B'
    $marker=Join-Path $Prefix 'targets\user-marker.txt';$notes=Join-Path $Prefix 'user-notes.txt'
    [IO.File]::WriteAllText($marker,'retain target user marker',$Utf8);[IO.File]::WriteAllText($notes,'retain user notes',$Utf8)
    $row=Call 'external-uninstall-purge' $Ps @('-NoProfile','-ExecutionPolicy','Bypass','-File',$Script,'-Prefix',$Prefix,'-Uninstall','-Purge','-Json') $Prefix
    Check ($row.exitCode -eq 0 -and $row.response.pendingCleanup.Count -eq 0) 'external uninstall removes unlocked owned payloads'
    Check (!(Test-Path -LiteralPath $Entry) -and !(Test-Path -LiteralPath $Cxc) -and !(Test-Path -LiteralPath (Join-Path $Prefix 'state\active'))) 'uninstall withdraws activation and matching native selectors'
    Check (!(Test-Path -LiteralPath (Join-Path $Prefix ('toolchains\'+$current))) -and !(Test-Path -LiteralPath (Join-Path $Prefix ('toolchains\'+$PreviousSdk)))) 'purge removes both verified owned SDKs'
    Check ((Test-Path -LiteralPath $marker) -and (Test-Path -LiteralPath $notes)) 'uninstall preserves target and user files'
    foreach($name in $projectFiles.Keys){Check ((Get-FileHash -LiteralPath (Join-Path $Project $name) -Algorithm SHA256).Hash -ceq $projectFiles[$name]) ('uninstall preserves user project bytes: '+$name)}
    $final=UserPath;$Report.userPathAfterUninstall=$final;Check ($final.raw -ceq $before.raw -and $final.kind -ceq $before.kind) 'uninstall exactly restores previous raw User PATH and type'
    $Report.ok=$true
} catch {$Report.failure=$_.Exception.Message;throw}
finally {$Report.finished=[DateTime]::UtcNow.ToString('o');$Report.responseCount=$Results.Count;$Report.checkCount=$Checks.Count;[IO.File]::WriteAllText([IO.Path]::GetFullPath($Out),($Report|ConvertTo-Json -Depth 25),$Utf8)}
