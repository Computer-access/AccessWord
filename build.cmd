@echo off
rem Builds build\AccessWord.exe with GCC (MinGW-w64, for example MSYS2).
setlocal EnableExtensions
cd /d "%~dp0"

echo [1/4] Looking for GCC...
where g++ >nul 2>&1
if not errorlevel 1 goto :have_gcc
for %%D in (C:\msys64\mingw64\bin C:\msys64\ucrt64\bin C:\msys64\clang64\bin C:\mingw64\bin C:\MinGW\bin) do (
    if exist "%%D\g++.exe" (
        set "PATH=%%D;%PATH%"
        goto :have_gcc
    )
)
echo [ERROR] g++ was not found.
echo Install MSYS2 from https://www.msys2.org and run: pacman -S mingw-w64-x86_64-gcc
echo Or add the bin folder of your MinGW-w64 to PATH.
endlocal & exit /b 1

:have_gcc
where windres >nul 2>&1
if errorlevel 1 (
    echo [ERROR] windres was not found next to g++.
    endlocal & exit /b 1
)
if not exist build mkdir build
if not exist build\obj mkdir build\obj

echo [2/4] Compiling resources...
windres -i src\app.rc -o build\obj\app_res.o
if errorlevel 1 goto :fail

echo [3/4] Compiling source files...
set "OBJS=build\obj\app_res.o"
for %%F in (src\*.cpp) do (
    echo     %%~nxF
    g++ -std=c++17 -O2 -Wall -municode -DUNICODE -D_UNICODE -c "%%F" -o "build\obj\%%~nF.o"
    if errorlevel 1 goto :fail
    call set "OBJS=%%OBJS%% build\obj\%%~nF.o"
)

echo [4/4] Linking...
g++ -municode -mwindows -static -o build\AccessWord.exe %OBJS% -lcomctl32 -lcomdlg32 -lshell32 -lgdi32 -luser32 -lkernel32 -lole32 -loleaut32 -loleacc -luuid -lgdiplus -lversion -lwinspool
if errorlevel 1 goto :fail
if exist lib\nvdaControllerClient64.dll copy /y lib\nvdaControllerClient64.dll build\ >nul

echo [OK] Build succeeded: %~dp0build\AccessWord.exe
endlocal & exit /b 0

:fail
echo [ERROR] Build failed. See the messages above.
endlocal & exit /b 1
