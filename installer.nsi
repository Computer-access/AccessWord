Unicode true

; The name people see. The folder, registry keys and file names stay AccessWord, so that a new version
; takes the place of an old one and keeps its settings.
!define APP_TITLE "Access Office"
!define APP_NAME "AccessWord"
!define APP_VERSION "3.0.0"
!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APP_NAME}"

Name "${APP_TITLE} ${APP_VERSION}"
OutFile "build\AccessWord-Setup-${APP_VERSION}.exe"
InstallDir "$PROGRAMFILES64\${APP_NAME}"
InstallDirRegKey HKLM "Software\${APP_NAME}" "InstallDir"
RequestExecutionLevel admin
ShowInstDetails show

Page directory
Page instfiles
UninstPage uninstConfirm
UninstPage instfiles

; "Open with" and the menu of the Applications key offer Access Office for these files. Which program opens them with
; Enter stays as the user has it; Windows lets them choose that in Settings, Default apps.
!macro ForEachType M
    !insertmacro ${M} "docx" "Word"
    !insertmacro ${M} "doc" "Word"
    !insertmacro ${M} "xlsx" "Excel"
    !insertmacro ${M} "xls" "Excel"
    !insertmacro ${M} "csv" "Excel"
    !insertmacro ${M} "pptx" "PowerPoint"
    !insertmacro ${M} "ppt" "PowerPoint"
    !insertmacro ${M} "pdf" "PDF"
!macroend
!macro OfferType EXT KIND
    WriteRegStr HKLM "Software\Classes\Applications\AccessWord.exe\SupportedTypes" ".${EXT}" ""
    WriteRegStr HKLM "Software\Classes\AccessOffice.${EXT}" "" "${KIND} file (.${EXT})"
    WriteRegStr HKLM "Software\Classes\AccessOffice.${EXT}\DefaultIcon" "" "$INSTDIR\AccessWord.exe,0"
    WriteRegStr HKLM "Software\Classes\AccessOffice.${EXT}\shell\open\command" "" '"$INSTDIR\AccessWord.exe" "%1"'
    WriteRegStr HKLM "Software\Classes\.${EXT}\OpenWithProgids" "AccessOffice.${EXT}" ""
    WriteRegStr HKLM "Software\AccessWord\Capabilities\FileAssociations" ".${EXT}" "AccessOffice.${EXT}"
    WriteRegStr HKLM "Software\Classes\SystemFileAssociations\.${EXT}\shell\AccessOffice" "" "Open in Access &Office"
    WriteRegStr HKLM "Software\Classes\SystemFileAssociations\.${EXT}\shell\AccessOffice" "Icon" "$INSTDIR\AccessWord.exe,0"
    WriteRegStr HKLM "Software\Classes\SystemFileAssociations\.${EXT}\shell\AccessOffice\command" "" '"$INSTDIR\AccessWord.exe" "%1"'
!macroend
!macro ForgetType EXT KIND
    DeleteRegKey HKLM "Software\Classes\AccessOffice.${EXT}"
    DeleteRegValue HKLM "Software\Classes\.${EXT}\OpenWithProgids" "AccessOffice.${EXT}"
    DeleteRegKey HKLM "Software\Classes\SystemFileAssociations\.${EXT}\shell\AccessOffice"
!macroend

Section "Install"
    SetOutPath "$INSTDIR"
    File "build\AccessWord.exe"
    File "build\nvdaControllerClient64.dll"
    File "Instruction.txt"
    WriteUninstaller "$INSTDIR\Uninstall.exe"

    WriteRegStr HKLM "Software\${APP_NAME}" "InstallDir" "$INSTDIR"
    WriteRegStr HKLM "${UNINST_KEY}" "DisplayName" "${APP_TITLE}"
    WriteRegStr HKLM "${UNINST_KEY}" "DisplayVersion" "${APP_VERSION}"
    WriteRegStr HKLM "${UNINST_KEY}" "Publisher" "Computer Access group"
    WriteRegStr HKLM "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\AccessWord.exe"
    WriteRegStr HKLM "${UNINST_KEY}" "UninstallString" "$\"$INSTDIR\Uninstall.exe$\""

    ; shortcuts of versions before the new name
    Delete "$SMPROGRAMS\${APP_NAME}\${APP_NAME}.lnk"
    Delete "$SMPROGRAMS\${APP_NAME}\Instruction.lnk"
    Delete "$SMPROGRAMS\${APP_NAME}\Uninstall ${APP_NAME}.lnk"
    RMDir "$SMPROGRAMS\${APP_NAME}"

    CreateDirectory "$SMPROGRAMS\${APP_TITLE}"
    CreateShortcut "$SMPROGRAMS\${APP_TITLE}\${APP_TITLE}.lnk" "$INSTDIR\AccessWord.exe"
    CreateShortcut "$SMPROGRAMS\${APP_TITLE}\Instruction.lnk" "$INSTDIR\Instruction.txt"
    CreateShortcut "$SMPROGRAMS\${APP_TITLE}\Uninstall ${APP_TITLE}.lnk" "$INSTDIR\Uninstall.exe"

    SetRegView 64  ; the installer is a 32-bit program, and Windows looks for these among the 64-bit ones
    WriteRegStr HKLM "Software\Classes\Applications\AccessWord.exe" "FriendlyAppName" "${APP_TITLE}"
    WriteRegStr HKLM "Software\Classes\Applications\AccessWord.exe\shell\open\command" "" '"$INSTDIR\AccessWord.exe" "%1"'
    WriteRegStr HKLM "Software\AccessWord\Capabilities" "ApplicationName" "${APP_TITLE}"
    WriteRegStr HKLM "Software\AccessWord\Capabilities" "ApplicationDescription" "Word, Excel, PowerPoint and PDF files for screen reader users"
    WriteRegStr HKLM "Software\RegisteredApplications" "${APP_TITLE}" "Software\AccessWord\Capabilities"
    !insertmacro ForEachType OfferType
    SetRegView 32
    System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd

Section "Uninstall"
    Delete "$INSTDIR\AccessWord.exe"
    Delete "$INSTDIR\nvdaControllerClient64.dll"
    Delete "$INSTDIR\Instruction.txt"
    Delete "$INSTDIR\Uninstall.exe"
    Delete "$SMPROGRAMS\${APP_TITLE}\${APP_TITLE}.lnk"
    Delete "$SMPROGRAMS\${APP_TITLE}\Instruction.lnk"
    Delete "$SMPROGRAMS\${APP_TITLE}\Uninstall ${APP_TITLE}.lnk"
    RMDir "$SMPROGRAMS\${APP_TITLE}"
    RMDir "$INSTDIR"
    SetRegView 64
    !insertmacro ForEachType ForgetType
    DeleteRegKey HKLM "Software\Classes\Applications\AccessWord.exe"
    DeleteRegValue HKLM "Software\RegisteredApplications" "${APP_TITLE}"
    DeleteRegKey HKLM "Software\AccessWord\Capabilities"
    DeleteRegKey /ifempty HKLM "Software\AccessWord"
    SetRegView 32
    System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
    DeleteRegKey HKLM "${UNINST_KEY}"
    DeleteRegKey HKLM "Software\${APP_NAME}"
SectionEnd
