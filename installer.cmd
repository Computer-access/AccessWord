@echo off
rem Builds Accessible Office and its installer. "installer.cmd --no-build" uses the programs in build\ that are there
rem (GitHub uses it for the signed programs). With SIGN_CERT_SHA1 or CODESIGN_SHA1 set, sign.cmd signs all of them.
setlocal EnableExtensions
cd /d "%~dp0"
set "SIGN="
if not "%SIGN_CERT_SHA1%%CODESIGN_SHA1%"=="" set "SIGN=1"

if /i "%~1"=="--no-build" goto :nsis
echo [1/2] Building the application...
call "%~dp0build.cmd"
if errorlevel 1 (
    echo [ERROR] Application build failed, so the installer was not created.
    exit /b 1
)
if defined SIGN call "%~dp0sign.cmd" || exit /b 1

:nsis
echo [2/2] Building the installer with NSIS...
set "MAKENSIS="
where makensis >nul 2>&1 && set "MAKENSIS=makensis"
if not defined MAKENSIS if exist "%ProgramFiles(x86)%\NSIS\makensis.exe" set "MAKENSIS=%ProgramFiles(x86)%\NSIS\makensis.exe"
if not defined MAKENSIS (
    echo [ERROR] NSIS was not found. Install NSIS from https://nsis.sourceforge.io and run this again.
    exit /b 1
)
"%MAKENSIS%" /V2 installer.nsi
if errorlevel 1 (
    echo [ERROR] Installer build failed.
    exit /b 1
)
if defined SIGN call "%~dp0sign.cmd" || exit /b 1
echo [OK] Installer created: %~dp0build\AccessibleOffice-Setup-3.1.0.exe
endlocal
