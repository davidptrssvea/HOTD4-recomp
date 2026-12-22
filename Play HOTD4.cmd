@echo off
setlocal
if not defined RECOMPLAUNCHER_DATA goto legacy
set "GAME=%RECOMPLAUNCHER_DATA%\HOTD4-PC"
if not exist "%GAME%\local-build.json" goto missing
goto check
:legacy
set "GAME=%~dp0recompdata\HOTD4-PC"
if not exist "%GAME%\local-build.json" set "GAME=%~dp0HOTD4-PC"
:check
if not exist "%GAME%\Play HOTD4.exe" goto missing
if not exist "%GAME%\Play HOTD4.cmd" goto missing
if not exist "%GAME%\HOTD4_Recomp\hotd4-desktop.exe" goto missing
pushd "%GAME%" || exit /b 1
".\Play HOTD4.exe" %*
set "RESULT=%ERRORLEVEL%"
popd
exit /b %RESULT%
:missing
echo HOTD 4 is missing or incomplete. Use Easy Setup, run Setup.cmd manually, or select Play HOTD4.exe in your existing installation. 1>&2
exit /b 1
