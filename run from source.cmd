@echo off
setlocal EnableExtensions
cd /d "%~dp0"

echo ===== Accessible Office: run from source =====
echo Status: checking the project files...
if not exist src\main.cpp (
    echo Status: src\main.cpp is missing. Extract the whole project folder and try again.
    pause
    exit /b 1
)
if not exist build mkdir build

echo Status: building from source. The full log goes to build\build.log
call "%~dp0build.cmd" > build\build.log 2>&1
if errorlevel 1 (
    echo Status: BUILD FAILED. Log follows:
    type build\build.log
    pause
    exit /b 1
)

echo Status: build OK. Starting Accessible Office...
start "" "%~dp0build\AccessibleDoc.exe"
echo Status: Accessible Office launched.
endlocal
