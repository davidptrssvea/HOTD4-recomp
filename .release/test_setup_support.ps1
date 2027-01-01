$ErrorActionPreference='Stop'
. "$PSScriptRoot/../tools/setup_support.ps1"
function Get-Sha256([string]$Path){
    $sha=[Security.Cryptography.SHA256]::Create()
    try{return [BitConverter]::ToString($sha.ComputeHash([IO.File]::ReadAllBytes($Path))).Replace('-','')}finally{$sha.Dispose()}
}
function Assert-Throws([scriptblock]$Action,[string]$Pattern){
    $caught=$false
    try{& $Action}catch{if($_.Exception.Message -notmatch $Pattern){throw};$caught=$true}
    if(!$caught){throw "Expected error: $Pattern"}
}
$test=Join-Path ([IO.Path]::GetTempPath()) ('HOTD4 [2005] [Sega Lindbergh Yellow] setup tests '+[char]0xe5+' '+[Guid]::NewGuid().ToString('N'))
[void][IO.Directory]::CreateDirectory($test)
$source=Join-Path $test 'expected.dat';[IO.File]::WriteAllBytes($source,[byte[]](1,2,3,4,5))
$hash=Get-Sha256 $source;$script:downloads=0;$script:alwaysBad=$false
function Invoke-WebRequest {
    param([switch]$UseBasicParsing,$Uri,$OutFile,$TimeoutSec,$Headers)
    if ([IO.Path]::GetFileName($OutFile) -ne $OutFile) {throw 'Expected filename only for PowerShell 5.1'}
    $OutFile=Join-Path $PWD.Path $OutFile
    $script:downloads++
    if($script:alwaysBad -or $script:downloads -eq 1){[IO.File]::WriteAllText($OutFile,'truncated archive')}
    else{[IO.File]::WriteAllBytes($OutFile,[IO.File]::ReadAllBytes($source))}
}
# Use the real validation and atomic replacement, with deterministic HTTP payloads.
$before=$PWD.Path
$archive=Join-Path $test 'cache.exe';[IO.File]::WriteAllText($archive,'old bad cache')
Get-VerifiedBuilderArchive $archive @('https://primary.test/a','https://fallback.test/a') $hash 5 -DelaySeconds 0
if($script:downloads -ne 2 -or (Get-Sha256 $archive) -ne $hash){throw 'Fallback download failed'}
Get-VerifiedBuilderArchive $archive @('https://offline.test/a') $hash 5 -DelaySeconds 0
if($script:downloads -ne 2){throw 'Valid archive cache was not reused'}
$script:alwaysBad=$true
Assert-Throws {Get-VerifiedBuilderArchive $archive @('https://bad.test/a') ('F'*64) 5 -DelaySeconds 0} 'after 3 attempts'
if((Get-Sha256 $archive) -ne $hash){throw 'Failed download damaged the old cache'}
if($PWD.Path -ne $before){throw 'Download did not restore working directory'}
$lock=Join-Path $test 'lock';$handle=Enter-BuilderLock $lock
try{Assert-Throws {Enter-BuilderLock $lock} 'Another installer'}finally{$handle.Dispose()}
$handle=Enter-BuilderLock $lock;$handle.Dispose()
$native="$env:SystemRoot/System32/WindowsPowerShell/v1.0/powershell.exe"
Invoke-Checked $native @('-NoProfile','-Command',"[Console]::Error.WriteLine('ordinary compiler warning'); exit 0")
Assert-Throws {Invoke-Checked $native @('-NoProfile','-Command',"[Console]::Error.WriteLine('actual compiler error'); exit 7")} 'actual compiler error'
Assert-Throws {Invoke-Checked (Join-Path $test 'nonexistent.exe') @()} 'missing or cannot'
$root=Join-Path $test 'builder';$dump=Join-Path $test 'dump';$out=Join-Path $test 'install';$tools=Join-Path $test 'tools/msys64'
Test-BuilderPreflight $root $dump $out $tools
# Only RecompLauncher's retained game data may overlap the output tree during a rebuild.
$retained=Join-Path $out 'game/disk0'
Assert-Throws {Test-BuilderPreflight $root $retained $out $tools} 'outside'
Assert-Throws {Test-BuilderPreflight $root (Join-Path $out 'other') $out $tools -ReuseCopy} 'outside'
Test-BuilderPreflight $root $retained $out $tools -ReuseCopy
Assert-Throws {Test-BuilderPreflight $root $dump (Join-Path $dump 'bad') $tools} 'outside'
Assert-Throws {Test-BuilderPreflight $root $dump $out (Join-Path $dump 'bad-tools')} 'separate'
Assert-Throws {Test-BuilderPreflight $root $dump (Join-Path $test 'bad;path') $tools} 'semicolon'
$compat=Join-Path $test 'sdl-compat'
foreach($relative in 'bin/gcc.exe','bin/cmake.exe','bin/ninja.exe','bin/python.exe','bin/objdump.exe','bin/strip.exe','include/GL/glew.h','include/SDL2/SDL.h','include/AL/al.h','lib/cmake/SDL2/SDL2Config.cmake'){
    $file=Join-Path $compat "mingw64/$relative"
    [void][IO.Directory]::CreateDirectory((Split-Path $file))
    [IO.File]::WriteAllText($file,'')
}
foreach($encoding in [Text.Encoding]::ASCII,[Text.Encoding]::Unicode){
    [IO.File]::WriteAllBytes((Join-Path $compat 'mingw64/bin/SDL2.dll'),$encoding.GetBytes('sDl3.DLL'))
    if((Get-BuilderToolProblems $compat) -notmatch 'SDL3.dll'){throw 'Compatibility layer accepted without SDL3'}
}
if(!(Get-BuilderToolProblems (Join-Path $test 'empty-cache'))){throw 'Missing toolchain was accepted'}
# An incomplete CMake installation must never count as a usable OpenXR SDK.
$xr=Join-Path $test 'openxr'
$fixture=@('bin/libopenxr_loader.dll','lib/libopenxr_loader.dll.a','include/openxr/openxr.h',
    'include/openxr/openxr_platform.h','lib/cmake/openxr/OpenXRConfig.cmake',
    'lib/cmake/openxr/OpenXRTargets.cmake','lib/cmake/openxr/OpenXRTargets-release.cmake')
foreach($part in $fixture){
    $path=Join-Path $xr "mingw64/$part"
    [void][IO.Directory]::CreateDirectory((Split-Path $path))
    [IO.File]::WriteAllText($path,'fixture')
}
$count=$script:downloads
Install-BuilderOpenXR $xr -NoDownload
[IO.File]::Delete((Join-Path $xr 'mingw64/bin/libopenxr_loader.dll'))
Assert-Throws {Install-BuilderOpenXR $xr -NoDownload} 'no verified archive'
[IO.File]::WriteAllText((Join-Path $xr 'mingw-w64-x86_64-openxr-sdk-1.1.62-1-any.pkg.tar.zst'),'corrupt')
Assert-Throws {Install-BuilderOpenXR $xr -NoDownload} 'no verified archive'
if($count -ne $script:downloads){throw 'Offline OpenXR check tried the network'}
Write-Host 'PASS: pinned fallback/retries, offline reuse, cache preservation, locks, stderr/exit status, writable accented paths, protected folders and missing tools.'
# GitHub's PowerShell wrapper forwards LASTEXITCODE from the deliberately
# failing native-command fixture unless the successful test exits explicitly.
exit 0
