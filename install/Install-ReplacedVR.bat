@echo off
setlocal
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Install-ReplacedVR.ps1" %*
echo.
pause
