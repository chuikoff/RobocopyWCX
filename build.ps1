$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $root

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw "MSVC Build Tools with C++ x86/x64 were not found." }
$vcvars = Join-Path $vs "VC\Auxiliary\Build\vcvarsall.bat"

function Invoke-Vc([string]$arch, [string]$command) {
    $bat = Join-Path $env:TEMP ("rbc-build-" + [guid]::NewGuid().ToString() + ".bat")
    @(
        "@echo off",
        "call `"$vcvars`" $arch",
        "if errorlevel 1 exit /b 1",
        "cd /d `"$root`"",
        $command,
        "exit /b %errorlevel%"
    ) | Set-Content -Path $bat -Encoding ascii
    cmd /c "`"$bat`""
    $code = $LASTEXITCODE
    Remove-Item $bat -Force
    if ($code -ne 0) { throw "Build failed ($code): $command" }
}

$dllSources = "src\exports.cpp src\config.cpp src\dialog.cpp src\select.cpp src\paths.cpp src\argv.cpp src\engine.cpp src\oplog.cpp"
$dllObjects = @("exports.obj", "config.obj", "dialog.obj", "select.obj", "paths.obj", "argv.obj", "engine.obj", "oplog.obj")
$compile = "/nologo /std:c++17 /utf-8 /MT /EHsc /W4 /O2 /DNDEBUG /DUNICODE /D_UNICODE /Isrc"

function Build-Dll([string]$arch, [string]$def, [string]$outfile) {
    $out = "out\$arch"
    New-Item -ItemType Directory -Force -Path $out | Out-Null
    $objects = ($dllObjects | ForEach-Object { "`"$out\$_`"" }) -join " "
    Invoke-Vc $arch "rc /nologo /fo `"$out\app.res`" /I src src\dialog.rc && cl $compile /Fo`"$out\\`" /c $dllSources && link /nologo /DLL /MANIFEST:NO /DEF:src\$def /OUT:`"$out\$outfile`" $objects `"$out\app.res`" user32.lib"
}

Build-Dll "x64" "exports64.def" "robocopy.wcx64"
Build-Dll "x86" "exports32.def" "robocopy.wcx"

New-Item -ItemType Directory -Force -Path "out\x64\testobj" | Out-Null
Invoke-Vc "x64" "cl $compile /Fo`"out\x64\testobj\\`" /Fe`"out\x64\test_main.exe`" tests\test_main.cpp src\config.cpp src\select.cpp src\paths.cpp src\argv.cpp src\engine.cpp src\oplog.cpp user32.lib shell32.lib"
& ".\out\x64\test_main.exe"
if ($LASTEXITCODE -ne 0) { throw "unit tests failed" }

foreach ($arch in @("x64", "x86")) {
    $dll = if ($arch -eq "x64") { "out\x64\robocopy.wcx64" } else { "out\x86\robocopy.wcx" }
    New-Item -ItemType Directory -Force -Path "out\$arch\hostobj" | Out-Null
    Invoke-Vc $arch "cl $compile /Fo`"out\$arch\hostobj\\`" /Fe`"out\$arch\wcxhost.exe`" tools\wcxhost.cpp user32.lib shell32.lib"
    & ".\out\$arch\wcxhost.exe" (Join-Path $root $dll)
    if ($LASTEXITCODE -ne 0) { throw "$arch host tests failed" }
}

$header = Get-Content -Raw -Encoding utf8 (Join-Path $root "src\resource.h")
if ($header -notmatch '#define RBC_VERSION_MAJOR\s+(\d+)') { throw "RBC_VERSION_MAJOR missing" }
$major = $Matches[1]
if ($header -notmatch '#define RBC_VERSION_MINOR\s+(\d+)') { throw "RBC_VERSION_MINOR missing" }
$minor = $Matches[1]
$version = "$major.$minor"
if ($header -notmatch '#define RBC_VERSION_STR "([^"]+)"') { throw "RBC_VERSION_STR missing" }
if ($Matches[1] -ne $version) { throw "RBC_VERSION_STR is $($Matches[1]), expected $version" }
Get-ChildItem $root -Filter "RobocopyWCX-*.zip" | Remove-Item -Force
$stage = Join-Path $env:TEMP ("rbc-pkg-" + [guid]::NewGuid().ToString())
New-Item -ItemType Directory -Path $stage | Out-Null
$infText = Get-Content -Raw -Encoding utf8 (Join-Path $root "pluginst.inf")
[System.IO.File]::WriteAllText((Join-Path $stage "pluginst.inf"), $infText, [System.Text.Encoding]::GetEncoding(1251))
Copy-Item "out\x86\robocopy.wcx" (Join-Path $stage "robocopy.wcx")
Copy-Item "out\x64\robocopy.wcx64" (Join-Path $stage "robocopy.wcx64")
$package = Join-Path $root "RobocopyWCX-$version.zip"
if (Test-Path $package) { Remove-Item $package -Force }
Compress-Archive -Path (Join-Path $stage "pluginst.inf"), (Join-Path $stage "robocopy.wcx"), (Join-Path $stage "robocopy.wcx64") -DestinationPath $package
Remove-Item $stage -Recurse -Force
Write-Host "built out\x64\robocopy.wcx64, out\x86\robocopy.wcx and RobocopyWCX-$version.zip"
