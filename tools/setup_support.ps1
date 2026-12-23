# Shared by the normal and Special local builders. Windows PowerShell 5.1.
# ZIP file times are local wall-clock values. Correct only verified beta
# source inputs, never the selected dump, existing builds or tool cache.
function Repair-OnlineSourceTimes {
    param([string]$Root, $Files)
    $now = [DateTime]::UtcNow
    $fixed = 0
    $checkedDirs = @{}
    foreach ($entry in $Files) {
        $name = $entry.path
        if (!$name.StartsWith('source/', [StringComparison]::Ordinal)) { continue }
        $parts = $name.Split('/')
        if ($name -match '[:\\]' -or $parts -contains '..' -or $parts -contains '.' -or $parts -contains '') {
            throw "Unexpected source path in package manifest: $name"
        }
        $path = $Root
        foreach ($part in $parts[0..($parts.Length-2)]) {
            $path = [IO.Path]::Combine($path, $part)
            if (!$checkedDirs.ContainsKey($path)) {
                if ([IO.File]::GetAttributes($path) -band [IO.FileAttributes]::ReparsePoint) {
                    throw "Linked source folder: $path. Extract the beta to a new folder."
                }
                $checkedDirs[$path] = $true
            }
        }
        $path = [IO.Path]::Combine($path, $parts[-1])
        if ([IO.File]::GetAttributes($path) -band [IO.FileAttributes]::ReparsePoint) {
            throw "Linked source file: $path. Extract the beta to a new folder."
        }
        if ([IO.File]::GetLastWriteTimeUtc($path) -le $now) { continue }
        try {
            [IO.File]::SetLastWriteTimeUtc($path, $now.AddSeconds(-2))
            if ([IO.File]::GetLastWriteTimeUtc($path) -gt $now) { throw 'Timestamp is still in the future.' }
        } catch {
            throw "Cannot correct the future timestamp of $path. Check the Windows clock and extract the beta to a new writable folder. $($_.Exception.Message)"
        }
        $fixed++
    }
    if ($fixed) { Write-Host "Corrected future timestamps on $fixed packaged source files before building." }
}

function Invoke-Checked {
    param([string]$Exe,[string[]]$Arguments,[int]$Attempts=1,[switch]$AllowFailure)
    if(!(Get-Command -Name $Exe -ErrorAction SilentlyContinue)){throw "Build command is missing or cannot be found: $Exe"}
    for($attempt=1;$attempt -le $Attempts;$attempt++){
        Write-Host ('+ '+$Exe+' '+($Arguments -join ' '))
        $tail=[Collections.Generic.Queue[string]]::new()
        $previous=$ErrorActionPreference;$ErrorActionPreference='Continue'
        try{
            & $Exe @Arguments 2>&1 | ForEach-Object {
                $line=$_.ToString();Write-Host $line;$tail.Enqueue($line)
                if($tail.Count -gt 40){[void]$tail.Dequeue()}
            }
            $code=$LASTEXITCODE
        }finally{$ErrorActionPreference=$previous}
        if($code -eq 0){return}
        if($attempt -lt $Attempts){Write-Host "Command failed ($code); retrying $($attempt+1)/$Attempts...";Start-Sleep -Seconds 2}
    }
    if($AllowFailure){Write-Host "Core update returned $code; continuing in a fresh MSYS2 shell.";return}
    throw ("Command failed ($code): $Exe`n"+($tail.ToArray() -join [Environment]::NewLine))
}

function Get-VerifiedBuilderArchive {
    param([string]$Destination,[string[]]$Urls,[string]$ExpectedHash,[long]$ExpectedSize,[int]$DelaySeconds=2)
    if($ExpectedHash -notmatch '^[0-9a-fA-F]{64}$' -or $ExpectedSize -le 0){throw 'Invalid build-tools integrity metadata.'}
    if([IO.File]::Exists($Destination) -and ([IO.FileInfo]$Destination).Length -eq $ExpectedSize -and (Get-Sha256 $Destination) -eq $ExpectedHash){
        Write-Host 'Reusing the verified build-tools archive.';return
    }
    $partial=$Destination+'.partial';$details='No download completed.'
    for($attempt=0;$attempt -lt 3;$attempt++){
        $url=$Urls[$attempt % $Urls.Count]
        if($attempt -eq 2){$url+='?hotd4_retry='+[Guid]::NewGuid().ToString('N')}
        try{
            Write-Host "Downloading build tools (attempt $($attempt+1)/3): $url"
            Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $partial -TimeoutSec 120 -Headers @{'Cache-Control'='no-cache'}
            $size=([IO.FileInfo]$partial).Length;$hash=Get-Sha256 $partial
            $details="Received $size bytes; SHA-256 $hash; URL $url."
            if($size -ne $ExpectedSize -or $hash -ne $ExpectedHash){throw $details}
            if([IO.File]::Exists($Destination)){[IO.File]::Replace($partial,$Destination,[NullString]::Value)}else{[IO.File]::Move($partial,$Destination)}
            Write-Host 'Build-tools size and SHA-256 verified.';return
        }catch{
            $details=$_.Exception.Message;Write-Host "Download attempt failed: $details"
            if($attempt -lt 2 -and $DelaySeconds -gt 0){Start-Sleep -Seconds ($DelaySeconds*($attempt+1))}
        }
    }
    throw "Build-tools download could not be verified after 3 attempts. Expected $ExpectedSize bytes and SHA-256 $ExpectedHash. $details Download file: $partial"
}

function Enter-BuilderLock {
    param([string]$Path)
    try{return [IO.File]::Open($Path,[IO.FileMode]::OpenOrCreate,[IO.FileAccess]::ReadWrite,[IO.FileShare]::None)}
    catch{throw "Another installer may be using this builder or tool cache, or the folder is not writable. Close the other Setup and try again. Lock: $Path. $($_.Exception.Message)"}
}

function Test-BuilderWritable {
    param([string]$Directory)
    $probe=Join-Path $Directory ('.hotd4-write-'+[Guid]::NewGuid().ToString('N')+'.tmp')
    try{[void][IO.Directory]::CreateDirectory($Directory);[IO.File]::WriteAllText($probe,'write test')}
    catch{throw "Setup cannot write to $Directory. Choose a writable folder. $($_.Exception.Message)"}
    finally{if([IO.File]::Exists($probe)){[IO.File]::Delete($probe)}}
}

# Resolve from the permanent installation even when an older updater only
# supplies the temporary .hotd-update-XXXXXXXXXX\install staging path.
function Get-BuilderStorage([string]$Output,[bool]$Staging,[bool]$Portable,[string]$Mode) {
    $location=[IO.DirectoryInfo]::new($Output)
    if($Staging -and $location.Name -eq 'install' -and $location.Parent.Name -match '^\.hotd-update-[0-9a-f]{10}$'){
        $location=$location.Parent.Parent
    }
    $folder=$location.FullName
    $record=Join-Path $folder 'HOTD4-builder-mode.txt'
    $portable=$Portable -or $Mode -eq 'Shared' -or $Mode -eq 'Portable' -or [IO.File]::Exists((Join-Path $folder 'portable.flag'))
    if(!$Mode -and $portable -and [IO.File]::Exists($record)){
        $Mode=[IO.File]::ReadAllText($record).Trim()
        if($Mode -notin 'Portable','Shared'){throw "Invalid builder location in $record. Choose a location in Setup again."}
    }
    if(!$Mode){$Mode=if($portable){'Portable'}else{'Standard'}}
    switch($Mode){
        Standard {$base=Join-Path $env:LOCALAPPDATA 'HOTD4-Builder'}
        Portable {$base=Join-Path $folder 'HOTD4-Builder'}
        Shared {
            if(!$location.Parent){throw 'Shared tools require a game folder below the drive root.'}
            $base=Join-Path $location.Parent.FullName 'HOTD4-Builder'
            if($base -eq $folder.TrimEnd('\')){throw 'Choose a game folder separate from HOTD4-Builder.'}
        }
        default {throw 'Unknown builder location.'}
    }
    return @{Mode=$Mode;Record=$record;Base=$base;Toolchain=(Join-Path $base 'msys64')}
}

function Save-BuilderStorage($Storage) {
    if($Storage.Mode -eq 'Standard'){return}
    $temp=$Storage.Record+'.'+[guid]::NewGuid().ToString('N')+'.tmp'
    try {
        [IO.File]::WriteAllText($temp,$Storage.Mode)
        if([IO.File]::Exists($Storage.Record)){[IO.File]::Replace($temp,$Storage.Record,[NullString]::Value)}
        else{[IO.File]::Move($temp,$Storage.Record)}
    } finally {if([IO.File]::Exists($temp)){[IO.File]::Delete($temp)}}
}

function Test-BuilderPreflight {
    param([string]$Root,[string]$Dump,[string]$Output,[string]$Toolchain,[switch]$ReuseCopy,[switch]$PortableCache)
    if($PSVersionTable.PSVersion -lt [version]'5.1' -or ![Environment]::Is64BitProcess){throw 'Use 64-bit Windows PowerShell 5.1 on Windows 10/11 x64. Start Setup.cmd rather than a 32-bit PowerShell host.'}
    $compiler=Join-Path $env:SystemRoot 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
    if(![IO.File]::Exists($compiler)){throw "The Windows .NET Framework 4.x C# compiler is missing: $compiler. Repair/install .NET Framework before running Setup."}
    $outputFull=[IO.Path]::GetFullPath($Output).TrimEnd('\','/')
    $toolsFull=[IO.Path]::GetFullPath($Toolchain).TrimEnd('\','/')
    $protectedPaths=@($Root,$Dump,$outputFull)
    if($PortableCache){
        # Allow only the fixed cache directories. The dump and builder sources
        # stay protected even for the default output under the extracted ZIP.
        $base=Split-Path $toolsFull -Parent
        foreach($dir in $base,$toolsFull){
            if([IO.Directory]::Exists($dir) -and ([IO.File]::GetAttributes($dir) -band [IO.FileAttributes]::ReparsePoint)){
                throw "Choose a portable cache without linked folders: $dir"
            }
        }
        $protectedPaths=@($Dump,(Join-Path $Root 'source'),(Join-Path $Root 'tools'),(Join-Path $Root 'ui'))
        if($toolsFull -ne (Join-Path $outputFull 'HOTD4-Builder\msys64')){$protectedPaths+=$outputFull}
    }
    foreach($protected in $protectedPaths){
        $p=[IO.Path]::GetFullPath($protected).TrimEnd('\','/')
        if($p.Equals($toolsFull,[StringComparison]::OrdinalIgnoreCase) -or $p.StartsWith($toolsFull+'\',[StringComparison]::OrdinalIgnoreCase) -or $toolsFull.StartsWith($p+'\',[StringComparison]::OrdinalIgnoreCase)){
            throw 'The MSYS2 cache must be separate from your dump, builder and installation root.'
        }
    }
    foreach($protected in @($Dump,(Join-Path $Root 'source'),(Join-Path $Root 'tools'),(Join-Path $Root 'ui'))){
        $p=[IO.Path]::GetFullPath($protected).TrimEnd('\','/')
        if($ReuseCopy -and $protected -eq $Dump -and $p -eq (Join-Path $outputFull 'game\disk0')){continue}
        if($p.Equals($outputFull,[StringComparison]::OrdinalIgnoreCase) -or $p.StartsWith($outputFull+'\',[StringComparison]::OrdinalIgnoreCase) -or $outputFull.StartsWith($p+'\',[StringComparison]::OrdinalIgnoreCase)){
            throw 'Choose an installation folder outside your original dump and the builder source/tools/UI folders.'
        }
    }
    foreach($directory in @($Root,$outputFull,(Split-Path $Toolchain -Parent))){
        if($directory.Contains(';')){throw "Choose a folder without a semicolon (CMake uses it as a list separator): $directory"}
        Test-BuilderWritable $directory
        $drive=[IO.Path]::GetPathRoot([IO.Path]::GetFullPath($directory))
        if($drive -notlike '\\*'){
            $free=[IO.DriveInfo]::new($drive).AvailableFreeSpace
            Write-Host ('Available space on {0}: {1:N1} GB' -f $drive,($free/1GB))
            if($free -lt 256MB){throw "Not enough free space on $drive. Free space or select folders on another drive before building."}
        }
    }
    if(([IO.Path]::GetFullPath($Root).Length+105) -gt 255){throw 'The builder path is too long for the Windows build tools. Extract it into a shorter folder, for example D:\HOTD4-Builder.'}
    if(([IO.Path]::GetFullPath($Toolchain).Length+80) -gt 255){throw 'The MSYS2 tool-cache path is too long. Use -ToolchainPath with a shorter writable local path.'}
}

function Get-BuilderToolProblems {
    param([string]$Toolchain)
    $missing=@()
    foreach($relative in @('mingw64/bin/gcc.exe','mingw64/bin/cmake.exe','mingw64/bin/ninja.exe','mingw64/bin/python.exe','mingw64/bin/objdump.exe','mingw64/bin/strip.exe',
                           'mingw64/include/GL/glew.h','mingw64/include/SDL2/SDL.h','mingw64/include/AL/al.h','mingw64/lib/cmake/SDL2/SDL2Config.cmake', 'mingw64/bin/SDL2.dll')){
        if(![IO.File]::Exists((Join-Path $Toolchain $relative))){$missing+=$relative}
    }
    if($missing.Count){return $missing}
    $bin=Join-Path $Toolchain 'mingw64/bin'
    $sdl2=Join-Path $bin 'SDL2.dll'
    if(![IO.File]::Exists((Join-Path $bin 'SDL3.dll')) -and
       ([Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($sdl2)) -match 'SDL3\.dll|S\x00D\x00L\x003\x00\.\x00d\x00l\x00l\x00')){
        return 'mingw64/bin/SDL3.dll (required by SDL2 compatibility layer)'
    }
    $oldPath=$env:PATH;$env:PATH=$bin+[IO.Path]::PathSeparator+$env:PATH
    $previous=$ErrorActionPreference;$ErrorActionPreference='Continue'
    try{
        foreach($probe in @(@('gcc.exe','--version'),@('cmake.exe','--version'),@('ninja.exe','--version'),@('python.exe','-c','import capstone'))){
            $exe=Join-Path $Toolchain ('mingw64/bin/'+$probe[0]);$probeArgs=@($probe | Select-Object -Skip 1)
            $text=& $exe @probeArgs 2>&1
            if($LASTEXITCODE -ne 0){$missing+=($probe[0]+' cannot run: '+($text -join ' '))}
        }
    }finally{$ErrorActionPreference=$previous;$env:PATH=$oldPath}
    return $missing
}

function Set-BuilderPhase {
    param([string]$Name)
    $script:setupPhase=$Name
    Write-Host "`n=== $Name ==="
}

function Install-BuilderOpenXR {
    param([string]$Toolchain,[switch]$NoDownload)
    $required=@('bin/libopenxr_loader.dll','lib/libopenxr_loader.dll.a','include/openxr/openxr.h',
                'include/openxr/openxr_platform.h','lib/cmake/openxr/OpenXRConfig.cmake',
                'lib/cmake/openxr/OpenXRTargets.cmake','lib/cmake/openxr/OpenXRTargets-release.cmake')
    $prefix=Join-Path $Toolchain 'mingw64'
    $missing=@($required | Where-Object { ![IO.File]::Exists((Join-Path $prefix $_)) })
    if(!$missing.Count){return}

    # MINGW64 dropped OpenXR from its package index. Keep the matching ABI and let
    # pacman track the verified package, including its loader and license files.
    $name='mingw-w64-x86_64-openxr-sdk-1.1.62-1-any.pkg.tar.zst'
    $archive=Join-Path $Toolchain $name
    $hash='B8D663A27DC91AD5FD5918E0F8ACDD3509D63AAB2BD26389328C66FFEAABAD7B'
    $size=2019137
    if($NoDownload){
        if(![IO.File]::Exists($archive) -or ([IO.FileInfo]$archive).Length -ne $size -or (Get-Sha256 $archive) -ne $hash){
            throw 'OpenXR SDK is incomplete and no verified archive is cached. Run without -NoDownload.'
        }
    }else{
        Get-VerifiedBuilderArchive -Destination $archive -ExpectedHash $hash -ExpectedSize $size -Urls @(
            "https://repo.msys2.org/mingw/mingw64/$name",
            "https://mirror.msys2.org/mingw/mingw64/$name")
    }
    Write-Host 'Installing verified OpenXR SDK 1.1.62 for MINGW64...'
    Invoke-Checked (Join-Path $Toolchain 'usr/bin/bash.exe') @('--login','-c',"pacman -U --noconfirm /$name")
    foreach($item in $required){
        if(![IO.File]::Exists((Join-Path $prefix $item))){throw "OpenXR installation incomplete: $item"}
    }
}
