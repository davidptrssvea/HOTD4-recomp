[CmdletBinding()]
param([string]$DumpPath,[int]$Jobs=0,[switch]$ValidateOnly,[switch]$NoDownload)
$InstallDir=Join-Path $PSScriptRoot 'Beta'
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
    if(!$DumpPath){
        Add-Type -AssemblyName System.Windows.Forms
        $picker=New-Object Windows.Forms.FolderBrowserDialog
        $picker.Description='Select your existing HOTD4-PC folder or Rev. A disk0. Online Beta creates a separate copy.'
        $picker.ShowNewFolderButton=$false
        if($picker.ShowDialog() -ne 'OK'){exit 2}
        $DumpPath=$picker.SelectedPath
    }
    $DumpPath=(Resolve-Path -LiteralPath $DumpPath).Path
    if(Test-Path -LiteralPath (Join-Path $DumpPath 'game\disk0')){$DumpPath=Join-Path $DumpPath 'game\disk0'}
    $dir=[IO.DirectoryInfo]::new($PSScriptRoot)
    while($dir){
        if((Test-Path -LiteralPath (Join-Path $dir.FullName 'Play HOTD4.exe')) -or (Test-Path -LiteralPath (Join-Path $dir.FullName 'elf\hod4M.elf'))){
            throw 'Extract Online Beta outside the normal game installation and dump.'
        }
        $dir=$dir.Parent
    }
    if(Test-Path -LiteralPath $InstallDir){
        if(((Get-Item -LiteralPath $InstallDir).Attributes -band [IO.FileAttributes]::ReparsePoint) -or !(Test-Path -LiteralPath (Join-Path $InstallDir '.online-beta'))){throw 'Use a fresh Online Beta folder.'}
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
    if(!$ValidateOnly){
        [void][IO.Directory]::CreateDirectory($InstallDir)
        [IO.File]::WriteAllText((Join-Path $InstallDir '.online-beta'),'144')
    }
    $storage=Get-BuilderStorage $InstallDir $false $true 'Portable'
    $ToolchainPath=$storage.Toolchain
    Set-BuilderPhase '2/6 Host, paths and writable folders'
    Test-BuilderPreflight $PSScriptRoot $dump $InstallDir $ToolchainPath -PortableCache
    try {
        $logDir=Join-Path $storage.Base 'Logs'
        [void][IO.Directory]::CreateDirectory($logDir)
        $setupLog=Join-Path $logDir ('Setup-'+[DateTime]::Now.ToString('yyyyMMdd-HHmmss')+'-'+[Guid]::NewGuid().ToString('N').Substring(0,8)+'.log')
        Start-Transcript -LiteralPath $setupLog -Force | Out-Null;$transcribing=$true
        Write-Host "Setup log: $setupLog"
    } catch { Write-Host "Setup logging could not start: $($_.Exception.Message)" }
    Write-Host "Build tools ($($storage.Mode)): $ToolchainPath"
    $parent=Split-Path $ToolchainPath -Parent
    $setupLocks+=Enter-BuilderLock (Join-Path $PSScriptRoot '.hotd4-setup.lock')
    $setupLocks+=Enter-BuilderLock (Join-Path $parent ('.hotd4-'+(Split-Path $ToolchainPath -Leaf)+'.lock'))
    $setupLocks+=Enter-BuilderLock (Join-Path $InstallDir '.hotd4-setup.lock')
    foreach($key in @('PYTHONHOME','PYTHONPATH','CC','CXX','CFLAGS','CXXFLAGS','LDFLAGS','LIBRARY_PATH','CPATH','C_INCLUDE_PATH','CPLUS_INCLUDE_PATH','CMAKE_TOOLCHAIN_FILE','CMAKE_PREFIX_PATH')){
        [Environment]::SetEnvironmentVariable($key,$null,'Process')
    }
    $env:PYTHONUTF8='1';$env:PYTHONUNBUFFERED='1'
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
        if($problems.Count){throw ('The tool cache is still incomplete: '+($problems -join ', ')+'. Extract a fresh beta folder to rebuild the cache. The old cache will be preserved.')}
    }else{Write-Host 'Existing compiler, headers and Python import verified.'}
    Set-Content -LiteralPath $ready -Value '1'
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
    Repair-OnlineSourceTimes -Root $PSScriptRoot -Files $manifest.files
    Write-Host 'Generating and compiling HOTD4 locally. This can take several minutes...'
    $buildArgs = @((Join-Path $PSScriptRoot 'tools\build.py'),'--dump',$dump,'--output',$InstallDir,'--toolchain',$ToolchainPath,'--jobs',[string]$Jobs)
    $buildArgs += '--portable'
    Invoke-Checked $python $buildArgs
    Set-BuilderPhase '6/6 Online Beta ready'
    Write-Host 'Open HOTD4 Online.exe to play.'
} catch {
    [Console]::Error.WriteLine("Setup failed during: $setupPhase")
    [Console]::Error.WriteLine($_.Exception.Message)
    if($setupLog){[Console]::Error.WriteLine("Full setup log: $setupLog")}
    exit 1
} finally {
    foreach($handle in $setupLocks){$handle.Dispose()}
    if($transcribing){Stop-Transcript | Out-Null}
}
