@echo off
setlocal
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -ExecutionPolicy Bypass -File "%~dp0Start-Diagnostics.ps1" -NoPause %*
set "rc=%ERRORLEVEL%"
echo.
if not "%rc%"=="0" echo Diagnostics failed. Read the message above.
pause
exit /b %rc%
