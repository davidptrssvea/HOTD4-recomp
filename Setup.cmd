@echo off
setlocal
set "PS=%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe"
if defined PROCESSOR_ARCHITEW6432 set "PS=%SystemRoot%\Sysnative\WindowsPowerShell\v1.0\powershell.exe"
"%PS%" -NoProfile -ExecutionPolicy Bypass -STA -File "%~dp0setup.ps1" %*
set "RC=%ERRORLEVEL%"
if "%RC%"=="2" exit /b 2
if not "%RC%"=="0" (
  echo Setup failed. Read the error above.
  pause
  exit /b %RC%
)
if "%~1"=="" start "" "%~dp0HOTD4 Online.exe"
exit /b 0
