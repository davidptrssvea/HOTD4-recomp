[CmdletBinding()]
param([string]$DumpPath,[string]$InstallDir,[string]$ToolchainPath,[int]$Jobs=0,[switch]$ValidateOnly,[switch]$NoDownload,[switch]$OpenXR,[switch]$RepairTools,[switch]$Portable,[ValidateSet('Portable','Shared')][string]$BuilderMode,[switch]$StageUpdate,[switch]$RecompPrepare)
$ErrorActionPreference='Stop'
$ProgressPreference='SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol=[Net.SecurityProtocolType]::Tls12
function Get-Sha256([string]$Path) {
    $stream=[IO.File]::OpenRead($Path);$sha=[Security.Cryptography.SHA256]::Create()
    try{return [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-','')}finally{$stream.Dispose();$sha.Dispose()}
}
$setupPhase='Package and dump validation'
$setupLocks=@();$setupLog=$null;$transcribing=$false
try {
    $manifest=Get-Content -LiteralPath "$PSScriptRoot\package-manifest.json" -Raw -Encoding UTF8 | ConvertFrom-Json
    foreach($file in $manifest.files){
        $path=Join-Path $PSScriptRoot $file.path
        if(!(Test-Path -LiteralPath $path -PathType Leaf) -or (Get-Sha256 $path) -ne $file.sha256){throw "Package integrity check failed: $($file.path). Extract a fresh copy."}
    }
    . (Join-Path $PSScriptRoot 'tools\setup_support.ps1')
    Set-BuilderPhase '1/6 Package and dump verification'
    if($RecompPrepare){
        if(!$env:RECOMPLAUNCHER_DATA -or ![IO.Path]::IsPathRooted($env:RECOMPLAUNCHER_DATA)){throw 'Start Easy Setup from RecompLauncher.'}
        $InstallDir=[IO.Path]::GetFullPath((Join-Path $env:RECOMPLAUNCHER_DATA 'HOTD4-PC'))
        $Portable=$true
        $retained=Join-Path $InstallDir 'game\disk0'
        $DumpPath=$env:HOTD4_PREPARE_DUMP
        if(!$DumpPath -or ![IO.Directory]::Exists($DumpPath)){$DumpPath=$retained}
        if(![IO.Directory]::Exists($DumpPath)){throw 'Select your extracted HOTD4 Rev. A dump in Easy Setup.'}
    }
    $interactive = !$DumpPath
    if($interactive){
        . (Join-Path $PSScriptRoot 'tools/setup_paths.ps1')
        Write-Host 'Waiting for your dump and installation folders in the Setup dialog...'
        $paths=Select-BuilderSetupPaths 'Normal' (Join-Path $PSScriptRoot 'HOTD4-PC') $InstallDir
        if(!$paths){Write-Host 'Setup cancelled.';exit 0}
        $DumpPath=$paths.DumpPath;$InstallDir=$paths.InstallDir;$Portable=$Portable -or $paths.Portable
        if(!$BuilderMode -and $paths.Portable){$BuilderMode=$paths.BuilderMode}
    }
    $elfVariants=Get-Content -LiteralPath "$PSScriptRoot\tools\elf-variants.json" -Raw -Encoding UTF8 | ConvertFrom-Json
    $DumpPath=(Resolve-Path -LiteralPath $DumpPath).Path
    $candidates=@($DumpPath,(Join-Path $DumpPath 'disk0'),(Join-Path $DumpPath 'The House of the Dead 4\disk0'))
    if((Split-Path $DumpPath -Leaf) -in 'elf','hod4prog'){$candidates+=Split-Path $DumpPath -Parent}
    $dump=$null
    foreach($candidate in $candidates){
        foreach($layout in $elfVariants.layouts){
            $elf=Join-Path $candidate $layout.elf
            if(Test-Path -LiteralPath $elf -PathType Leaf){$dump=$candidate;break}
        }
        if($dump){break}
    }
    if(!$dump){throw 'Cannot find hod4M.elf in elf or hod4prog. Select an extracted Rev A arcade dump.'}
    $hash=Get-Sha256 $elf
    if($hash -notin $elfVariants.stock_sha256,$elfVariants.prepared_sha256){
        $hdElf=Join-Path $dump $layout.hd_elf
        $unsupported="Unsupported hod4M.elf (SHA-256 $hash)."
        if(!(Test-Path -LiteralPath $hdElf -PathType Leaf)){
            throw "$unsupported Use the original Rev A (DVP-0003A) dump or a matching hod4Ms_HD.elf alongside hod4M.elf."
        }
        $hdHash=Get-Sha256 $hdElf
        if($hdHash -ne $elfVariants.prepared_sha256){
            throw "$unsupported hod4Ms_HD.elf has SHA-256 $hdHash. Expected $($elfVariants.prepared_sha256)."
        }
        $hash=$hdHash
        Write-Host 'Using verified hod4Ms_HD.elf from your dump.'
    }
    foreach($part in 'fs','drv'){
        $dir=Join-Path $dump $layout.$part
        if(!(Test-Path -LiteralPath $dir -PathType Container) -or !(Get-ChildItem -LiteralPath $dir -File -Recurse | Select-Object -First 1)){
            throw "Incomplete dump: missing $($layout.$part) files."
        }
    }
    if($hash -eq $elfVariants.stock_sha256){
        Write-Host 'Verified: The House of the Dead 4 (Rev A, DVP-0003A). Setup will prepare the HD ELF locally.'
    }else{
        Write-Host 'Verified: The House of the Dead 4 (Rev A HD variant).'
    }
    if($ValidateOnly){Write-Host 'Package and dump validation passed. Nothing was installed.';exit 0}
    if($interactive -and !$OpenXR){
        Write-Host "Waiting for the OpenXR choice in the HOTD4 Setup dialog. Use Alt+Tab if it is behind this window."
        $choice = [Windows.Forms.MessageBox]::Show(
            'Build the optional OpenXR version alongside the desktop game? You will need a compatible PC VR headset and an active OpenXR runtime to play it.',
            'HOTD4 Setup', 'YesNo', 'Question', 'Button2')
        $OpenXR = $choice -eq [Windows.Forms.DialogResult]::Yes
    }
    if(!$InstallDir){$InstallDir=Join-Path $PSScriptRoot 'HOTD4-PC'}
    $InstallDir=[IO.Path]::GetFullPath($InstallDir)
    $storage=Get-BuilderStorage $InstallDir ($StageUpdate -and !$RecompPrepare) $Portable $BuilderMode
    $Portable=$storage.Mode -ne 'Standard'
    $usePortableCache=$Portable -and !$ToolchainPath
    if(!$ToolchainPath){$ToolchainPath=$storage.Toolchain}
    $ToolchainPath=[IO.Path]::GetFullPath($ToolchainPath)
    Set-BuilderPhase '2/6 Host, paths and writable folders'
    # A retained copy is already in place. Validate it as usual and skip copying it onto itself.
    $reuseCopy=$RecompPrepare -and ([IO.Path]::GetFullPath($dump).TrimEnd('\','/') -eq $retained)
    if($reuseCopy){$StageUpdate=$true}
    Test-BuilderPreflight $PSScriptRoot $dump $InstallDir $ToolchainPath -ReuseCopy:$reuseCopy -PortableCache:$usePortableCache
    try {
        $logDir=Join-Path $storage.Base 'Logs'
        [void][IO.Directory]::CreateDirectory($logDir)
        $setupLog=Join-Path $logDir ('Setup-'+[DateTime]::Now.ToString('yyyyMMdd-HHmmss')+'-'+[Guid]::NewGuid().ToString('N').Substring(0,8)+'.log')
        Start-Transcript -LiteralPath $setupLog -Force | Out-Null;$transcribing=$true
        Write-Host "Setup log: $setupLog"
    } catch { Write-Host "Setup logging could not start: $($_.Exception.Message)" }
    Write-Host "Build tools ($($storage.Mode)): $ToolchainPath"
    if($RepairTools -and $NoDownload){throw '-RepairTools needs downloads. Run without -NoDownload.'}
    $parent=Split-Path $ToolchainPath -Parent
    $setupLocks+=Enter-BuilderLock (Join-Path $PSScriptRoot '.hotd4-setup.lock')
    $setupLocks+=Enter-BuilderLock (Join-Path $parent ('.hotd4-'+(Split-Path $ToolchainPath -Leaf)+'.lock'))
    $setupLocks+=Enter-BuilderLock (Join-Path $InstallDir '.hotd4-setup.lock')
    foreach($key in @('PYTHONHOME','PYTHONPATH','CC','CXX','CFLAGS','CXXFLAGS','LDFLAGS','LIBRARY_PATH','CPATH','C_INCLUDE_PATH','CPLUS_INCLUDE_PATH','CMAKE_TOOLCHAIN_FILE','CMAKE_PREFIX_PATH')){
        [Environment]::SetEnvironmentVariable($key,$null,'Process')
    }
    $env:PYTHONUTF8='1';$env:PYTHONUNBUFFERED='1'
    if($RepairTools -and [IO.Directory]::Exists($ToolchainPath)){
        if(![IO.File]::Exists((Join-Path $ToolchainPath 'etc/pacman.conf')) -and ![IO.File]::Exists((Join-Path $ToolchainPath 'usr/bin/msys-2.0.dll'))){throw 'The chosen repair folder does not look like an MSYS2 cache. Select the existing MSYS2 folder.'}
        $backup=$ToolchainPath+'.backup-'+[Guid]::NewGuid().ToString('N')
        [IO.Directory]::Move($ToolchainPath,$backup)
        Write-Host "Previous tool cache preserved: $backup"
    }
    Set-BuilderPhase '3/6 Verified build tools'
    $bash=Join-Path $ToolchainPath 'usr\bin\bash.exe'
    if(!(Test-Path -LiteralPath $bash)){
        if($NoDownload){throw 'Build tools are missing. Run without -NoDownload to install them automatically.'}
        $parent=Split-Path $ToolchainPath -Parent
        New-Item -ItemType Directory -Path $parent -Force | Out-Null
        $name='msys2-base-x86_64-20260927.sfx.exe'
        $archive=Join-Path $parent $name
        $expected='AD336CCCFDA47758B5E15CDA993FBBA421115CB0B126697DAEF1EE4DFE37209F'
        Get-VerifiedBuilderArchive -Destination $archive -ExpectedHash $expected -ExpectedSize 43117824 -Urls @(
            "https://repo.msys2.org/distrib/x86_64/$name",
            "https://github.com/msys2/msys2-installer/releases/download/2026-09-27/$name")

        Write-Host 'Extracting the isolated MSYS2 build tools...'
        $stage=Join-Path $parent ('.hotd4-msys2-' + [Guid]::NewGuid().ToString('N'))
        New-Item -ItemType Directory -Path $stage | Out-Null
        $extractor=Start-Process -FilePath $archive -ArgumentList @('-y', ('-o"{0}"' -f $stage)) -WindowStyle Hidden -PassThru -Wait
        $extracted=Join-Path $stage 'msys64'
        if ($extractor.ExitCode -ne 0 -or !(Test-Path -LiteralPath (Join-Path $extracted 'usr\bin\bash.exe') -PathType Leaf)) {
            throw "MSYS2 extraction failed (exit $($extractor.ExitCode)). Extraction folder: $stage"
        }

        # A previous failed extraction may have left this directory without bash.
        # Keep that directory recoverable and install the complete verified tree.
        $backup=$null
        if (Test-Path -LiteralPath $ToolchainPath) {
            if((Get-ChildItem -LiteralPath $ToolchainPath -Force | Select-Object -First 1) -and ![IO.File]::Exists((Join-Path $ToolchainPath 'etc/pacman.conf')) -and ![IO.File]::Exists((Join-Path $ToolchainPath 'usr/bin/msys-2.0.dll'))){throw 'The chosen tool-cache folder is not empty and does not look like MSYS2. Choose an empty folder; existing files were left in place.'}
            $backup=Join-Path $parent ('.hotd4-msys2-incomplete-' + [Guid]::NewGuid().ToString('N'))
            [IO.Directory]::Move((Resolve-Path -LiteralPath $ToolchainPath).Path, $backup)
        }
        try {
            [IO.Directory]::Move((Resolve-Path -LiteralPath $extracted).Path, $ToolchainPath)
        } catch {
            if ($backup) { [IO.Directory]::Move($backup, $ToolchainPath) }
            throw
        }
        [IO.Directory]::Delete($stage)
        if ($backup) { Write-Host "Previous incomplete toolchain preserved at $backup" }
    }
    $env:MSYSTEM='MINGW64';$env:CHERE_INVOKING='1';$env:MSYS2_PATH_TYPE='minimal'
    $ready=Join-Path $ToolchainPath '.hotd4-tools-ready-v1'
    $problems=@(Get-BuilderToolProblems $ToolchainPath)
    if($problems.Count){
        if($NoDownload){throw ('Cached build tools need repair: '+($problems -join ', ')+'. Run Setup without -NoDownload to repair them; use -RepairTools for a fresh tool cache if needed.')}
        Write-Host ('Installing/repairing compiler and runtime packages: '+($problems -join ', '))
        Invoke-Checked $bash @('--login','-c','pacman -Syu --noconfirm') -AllowFailure
        Invoke-Checked $bash @('--login','-c','pacman -Syu --noconfirm && pacman -S --noconfirm mingw-w64-x86_64-gcc mingw-w64-x86_64-gcc-libs mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja mingw-w64-x86_64-python mingw-w64-x86_64-python-capstone mingw-w64-x86_64-SDL2 mingw-w64-x86_64-sdl3 mingw-w64-x86_64-glew mingw-w64-x86_64-openal mingw-w64-x86_64-zlib') -Attempts 3
        $problems=@(Get-BuilderToolProblems $ToolchainPath)
        if($problems.Count){throw ('The tool cache is still incomplete: '+($problems -join ', ')+'. Run Setup -RepairTools to rebuild the cache. The old cache will be preserved.')}
    }else{Write-Host 'Existing compiler, headers and Python import verified.'}
    Set-Content -LiteralPath $ready -Value '1'
    if($OpenXR){
        Install-BuilderOpenXR -Toolchain $ToolchainPath -NoDownload:$NoDownload
    }
    Set-BuilderPhase '4/6 Isolated Python dependencies'
    $python=Join-Path $ToolchainPath 'mingw64\bin\python.exe'
    # The pure-Python ELF reader is no longer published in MINGW64. Keep a
    # hash-verified copy in this isolated toolchain instead of changing pip
    # policy or requiring a separately installed Python.
    $pythonDeps=Join-Path $ToolchainPath 'hotd4-python'
    $pythonModules=Join-Path $pythonDeps 'pyelftools-0.33'
    $env:PYTHONPATH=$pythonModules
    $dependencyArgs=@((Join-Path $PSScriptRoot 'tools\python_deps.py'),'--cache',$pythonDeps)
    if($NoDownload){$dependencyArgs+='--no-download'}
    Invoke-Checked $python $dependencyArgs
    Invoke-Checked $python @('-c','import capstone; from elftools.elf.elffile import ELFFile')
    Write-Host 'Python build dependencies verified.'
    Set-BuilderPhase '5/6 Local generation, compilation and installation'
    Write-Host 'Generating and compiling HOTD4 locally. This can take several minutes...'
    $buildArgs = @((Join-Path $PSScriptRoot 'tools\build.py'),'--dump',$dump,'--output',$InstallDir,'--toolchain',$ToolchainPath,'--jobs',[string]$Jobs)
    if($OpenXR){$buildArgs += '--openxr'}
    if(!$StageUpdate -and ($Portable -or [IO.File]::Exists((Join-Path $InstallDir 'portable.flag')))){
        $Portable=$true
        $buildArgs += '--portable'
    }
    if($StageUpdate){$buildArgs += '--stage-update'}
    Invoke-Checked $python $buildArgs
    if(!$StageUpdate -or $RecompPrepare){Save-BuilderStorage $storage}
    if($reuseCopy){[IO.File]::WriteAllText((Join-Path $InstallDir 'portable.flag'),'1')}
    if($StageUpdate){return}
    Set-BuilderPhase '6/6 Installation complete'
    if($OpenXR){Write-Host "VR launcher: $(Join-Path $InstallDir 'Play HOTD4 (VR OpenXR).cmd')"}
    if(!$StageUpdate -and !$RecompPrepare){
        . (Join-Path $PSScriptRoot 'tools/setup_paths.ps1')
        if(!$Portable){Save-BuilderPathHistory 'Normal' $dump $InstallDir}
    }
    Write-Host "Ready. Open: $(Join-Path $InstallDir 'Play HOTD4.exe')"
} catch {
    [Console]::Error.WriteLine("Setup failed during: $setupPhase")
    [Console]::Error.WriteLine($_.Exception.Message)
    if($setupLog){[Console]::Error.WriteLine("Full setup log: $setupLog")}
    exit 1
} finally {
    foreach($handle in $setupLocks){$handle.Dispose()}
    if($transcribing){Stop-Transcript | Out-Null}
}
