[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Sdk,
    [string]$Build = (Join-Path (Get-Location) 'build-windows'),
    [ValidateRange(1,128)][int]$Jobs = 6,
    [string]$Cxc,
    [switch]$Test
)
$ErrorActionPreference='Stop'
$source = Split-Path -Parent $PSScriptRoot
$toolDir = (Resolve-Path -LiteralPath $Sdk).Path
$root = $toolDir.Replace('\','/')
if (!$Cxc -and (Test-Path -LiteralPath "$toolDir\lib\cxc\share\cxc\sdk.json")) {
    $Cxc = "$toolDir\lib\cxc"
}
if ($Cxc) { $Cxc = (Resolve-Path -LiteralPath $Cxc).Path.Replace('\','/') }
$oldPath = $env:PATH
$oldEncoding = $env:PYTHONUTF8
$oldBytecode = $env:PYTHONDONTWRITEBYTECODE
try {
    $env:PATH = "$toolDir\bin;$toolDir\msys\usr\bin;$oldPath"
    $env:PYTHONUTF8 = '1'
    $env:PYTHONDONTWRITEBYTECODE = '1'
    foreach ($tool in 'g++','gcc','windres','clang++','clang-scan-deps','cmake','ninja','llvm-config','python') {
        if (!(Test-Path -LiteralPath "$toolDir\bin\$tool.exe" -PathType Leaf)) {
            throw "Missing SDK program $tool.exe"
        }
    }
    $options = @(
        '-S', $source, '-B', $Build, '-G', 'Ninja',
        "-DCMAKE_MAKE_PROGRAM=$root/bin/ninja.exe",
        "-DCMAKE_C_COMPILER=$root/bin/gcc.exe",
        "-DCMAKE_CXX_COMPILER=$root/bin/g++.exe",
        "-DCMAKE_RC_COMPILER=$root/bin/windres.exe",
        "-DCMAKE_PREFIX_PATH=$root",
        "-DCX_CXC_SDK=$Cxc",
        "-DCMAKE_SYSROOT=$root",
        "-DOPENSSL_ROOT_DIR=$root",
        "-DPython3_EXECUTABLE=$root/bin/python.exe",
        '-DCMAKE_BUILD_TYPE=Release',
        '-DCMAKE_CXX_FLAGS_RELEASE=-O2 -g0 -DNDEBUG',
        '-DCMAKE_C_FLAGS_RELEASE=-O1 -DNDEBUG'
    )
    & "$toolDir\bin\cmake.exe" @options
    if ($LASTEXITCODE) { throw 'Windows CMake configuration failed' }
    & "$toolDir\bin\ninja.exe" -C $Build -j $Jobs
    if ($LASTEXITCODE) { throw 'Native build failed' }
    & "$Build\bin\cx.exe" doctor --json
    if ($LASTEXITCODE) { throw 'C++23 probe failed' }
    if ($Test) {
        & "$toolDir\bin\ctest.exe" --test-dir $Build --output-on-failure
        if ($LASTEXITCODE) { throw 'Windows test suite failed' }
    }
}
finally {
    $env:PATH = $oldPath
    $env:PYTHONUTF8 = $oldEncoding
    $env:PYTHONDONTWRITEBYTECODE = $oldBytecode
}
