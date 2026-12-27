@echo off
rem Builds Accessible Office and runs its self-test. Results go to test_output.txt.
setlocal EnableExtensions
cd /d "%~dp0"
set "OUT=%~dp0test_output.txt"
set "WORK=%~dp0build\test"
if not exist build mkdir build
if not exist "%WORK%" mkdir "%WORK%"

echo Building... > "%OUT%"
call "%~dp0build.cmd" >> "%OUT%" 2>&1
if errorlevel 1 (
    echo BUILD FAILED >> "%OUT%"
    type "%OUT%"
    endlocal & exit /b 1
)

echo Making a sample document written like Word writes it...
python "%~dp0tests\make_word_like.py" "%WORK%" >> "%OUT%" 2>&1
echo Making a sample workbook written like Excel writes it...
python "%~dp0tests\make_excel_like.py" "%WORK%" >> "%OUT%" 2>&1

echo Making a sample presentation written like PowerPoint writes it...
python "%~dp0tests\make_powerpoint_like.py" "%WORK%" >> "%OUT%" 2>&1

echo Making sample PDF files...
python "%~dp0tests\make_pdf_like.py" "%WORK%" >> "%OUT%" 2>&1

echo Copying the sample files of the old kinds (.doc, .xls, .ppt)...
copy /y "%~dp0tests\old\*" "%WORK%" >nul

echo Running the self-test...
start /wait "" "%~dp0build\AccessibleDoc.exe" --selftest "%WORK%\selftest.txt" "%WORK%"
set "RC=%errorlevel%"
type "%WORK%\selftest.txt" >> "%OUT%"

echo Checking the saved files with Word...
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0tests\word_check.ps1" "%WORK%" >> "%OUT%" 2>&1

if "%RC%"=="0" (echo RESULT: all tests passed >> "%OUT%") else (echo RESULT: some tests failed, see above >> "%OUT%")
type "%OUT%"
endlocal & exit /b %RC%
