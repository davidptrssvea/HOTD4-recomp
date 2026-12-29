$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$cmd=Get-Content -Raw -LiteralPath (Join-Path $root 'ui/Play HOTD4.cmd')
$start=$cmd.IndexOf('if ($timingPath -or')
$end=$cmd.IndexOf('} finally {',$cmd.IndexOf('$exitCode = $LASTEXITCODE',$start))
$run=[scriptblock]::Create($cmd.Substring($start,$end-$start))
$desktopExe=(Get-Command python.exe).Source
$elfDir=Join-Path $env:TEMP ('hotd4-wave-test-'+[guid]::NewGuid().ToString('N'))
[void][IO.Directory]::CreateDirectory($elfDir)
$tempElf=Join-Path $elfDir 'diagnostic.py'
$old=$env:HOTD4_GUI_LAUNCH
try {
    foreach($mode in '0','1'){
        $env:HOTD4_GUI_LAUNCH=$mode
        foreach($code in 0,74,75,3){
            $timingPath=Join-Path $elfDir "test-$mode-$code.csv"
            $out=[IO.Path]::ChangeExtension($timingPath,'graphics.txt')
            [IO.File]::WriteAllText($tempElf,"import sys
print('unrelated',file=sys.stderr)
print('[wave] GL texture=44',file=sys.stderr)
print('[movie-aspect] test',file=sys.stderr)
sys.exit($code)")
            . $run
            if ($exitCode -ne $code -or ([IO.File]::ReadAllLines($out) -join '|') -ne '[wave] GL texture=44|[movie-aspect] test'){throw "Failed $mode $code"}
            [IO.File]::Delete($out)
        }
    }
    'PASS performance logs, GUI and console, exit codes 0/74/75/3'
} finally {
    $env:HOTD4_GUI_LAUNCH=$old
    [IO.File]::Delete($tempElf)
    [IO.Directory]::Delete($elfDir,$false)
}
