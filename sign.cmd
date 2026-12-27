@echo off
rem Optional: sign the local build with your own Authenticode certificate.
rem   set SIGN_CERT_SHA1=<thumbprint of a code-signing certificate in your store>
rem   sign.cmd
rem Free signing for open source runs on GitHub instead: see docs\SIGNING.md.
rem The shared variable of all programs, CODESIGN_SHA1, is used when SIGN_CERT_SHA1 is not set.
setlocal
cd /d "%~dp0"
if "%SIGN_CERT_SHA1%"=="" set "SIGN_CERT_SHA1=%CODESIGN_SHA1%"
if "%SIGN_CERT_SHA1%"=="" goto no_cert
set "SIGNTOOL="
for /f "delims=" %%S in ('dir /b /s "%ProgramFiles(x86)%\Windows Kits\10\bin\*x64\signtool.exe" 2^>nul') do set "SIGNTOOL=%%S"
if "%SIGNTOOL%"=="" goto no_signtool
set "TS=%CODESIGN_TIMESTAMP%"
if "%TS%"=="" set "TS=http://timestamp.digicert.com"
for %%F in (build\AccessibleDoc.exe build\AccessibleSheet.exe build\AccessibleSlide.exe build\AccessiblePDF.exe build\AccessibleOffice-Setup-*.exe) do (
    if exist "%%F" (
        echo signing %%F
        "%SIGNTOOL%" sign /sha1 %SIGN_CERT_SHA1% /fd SHA256 /tr %TS% /td SHA256 "%%F" || exit /b 1
    )
)
echo == Done
exit /b 0

:no_cert
echo Set SIGN_CERT_SHA1 to the thumbprint of your code-signing certificate first.
echo Free signing for open-source projects: see docs\SIGNING.md.
exit /b 1

:no_signtool
echo signtool.exe not found. Install the Windows SDK (signing tools).
exit /b 1
