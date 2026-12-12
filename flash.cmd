@echo off
setlocal
powershell.exe -NoLogo -NoProfile -ExecutionPolicy RemoteSigned -File "%~dp0flash-guide.ps1" %*
set "result=%errorlevel%"
if not defined FLASH_NO_PAUSE pause
exit /b %result%
