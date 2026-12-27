Unicode true

; Four programs of their own: Doc, Sheet, Slide and PDF. The file of Doc, the folder and the registry keys stay AccessWord,
; so that a new version the place of an old one and keeps its settings. Builds before the release were called TRIAL_TITLE.
!define APP_TITLE "Accessible Office"
!define TRIAL_TITLE "Access Office"
!define APP_NAME "AccessWord"
!define APP_VERSION "3.1.0"
!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APP_NAME}"

Name "${APP_TITLE} ${APP_VERSION}"
OutFile "build\AccessibleOffice-Setup-${APP_VERSION}.exe"
InstallDir "$PROGRAMFILES64\${APP_NAME}"
InstallDirRegKey HKLM "Software\${APP_NAME}" "InstallDir"
RequestExecutionLevel admin
ShowInstDetails show

Page directory
Page instfiles
UninstPage uninstConfirm
UninstPage instfiles

; "Open with" and the menu of the Applications key offer for each file the program that is made for it. Which program
; opens them with Enter stays as the user has it; Windows lets them choose that in Settings, Default apps.
!macro ForEachType M
    !insertmacro ${M} "docx" "Word" "Doc" "AccessWord.exe"
    !insertmacro ${M} "doc" "Word" "Doc" "AccessWord.exe"
    !insertmacro ${M} "xlsx" "Excel" "Sheet" "AccessibleSheet.exe"
    !insertmacro ${M} "xls" "Excel" "Sheet" "AccessibleSheet.exe"
    !insertmacro ${M} "csv" "Excel" "Sheet" "AccessibleSheet.exe"
    !insertmacro ${M} "pptx" "PowerPoint" "Slide" "AccessibleSlide.exe"
    !insertmacro ${M} "ppt" "PowerPoint" "Slide" "AccessibleSlide.exe"
    !insertmacro ${M} "pdf" "PDF" "PDF" "AccessiblePDF.exe"
!macroend
!macro ForEachApp M
    !insertmacro ${M} "Doc" "AccessWord.exe" "Word documents for screen reader users"
    !insertmacro ${M} "Sheet" "AccessibleSheet.exe" "Excel workbooks for screen reader users"
    !insertmacro ${M} "Slide" "AccessibleSlide.exe" "PowerPoint presentations for screen reader users"
    !insertmacro ${M} "PDF" "AccessiblePDF.exe" "PDF files as text for screen reader users"
!macroend

; The names of the types (AccessOffice.xlsx ...) are those of version 3.0.0, so that a choice made in Windows stays.
!macro OfferType EXT KIND APP EXE
    WriteRegStr HKLM "Software\Classes\Applications\${EXE}\SupportedTypes" ".${EXT}" ""
    WriteRegStr HKLM "Software\Classes\AccessOffice.${EXT}" "" "${KIND} file (.${EXT})"
    WriteRegStr HKLM "Software\Classes\AccessOffice.${EXT}\DefaultIcon" "" "$INSTDIR\${EXE},0"
    WriteRegStr HKLM "Software\Classes\AccessOffice.${EXT}\shell\open\command" "" '"$INSTDIR\${EXE}" "%1"'
    WriteRegStr HKLM "Software\Classes\.${EXT}\OpenWithProgids" "AccessOffice.${EXT}" ""
    WriteRegStr HKLM "Software\AccessWord\${APP}\Capabilities\FileAssociations" ".${EXT}" "AccessOffice.${EXT}"
    WriteRegStr HKLM "Software\Classes\SystemFileAssociations\.${EXT}\shell\AccessOffice" "" "Open in Accessible &Office ${APP}"
    WriteRegStr HKLM "Software\Classes\SystemFileAssociations\.${EXT}\shell\AccessOffice" "Icon" "$INSTDIR\${EXE},0"
    WriteRegStr HKLM "Software\Classes\SystemFileAssociations\.${EXT}\shell\AccessOffice\command" "" '"$INSTDIR\${EXE}" "%1"'
!macroend
!macro OfferApp APP EXE WHAT
    DeleteRegKey HKLM "Software\Classes\Applications\${EXE}"  ; in 3.0.0 AccessWord.exe was offered for all types
    WriteRegStr HKLM "Software\Classes\Applications\${EXE}" "FriendlyAppName" "${APP_TITLE} ${APP}"
    WriteRegStr HKLM "Software\Classes\Applications\${EXE}\shell\open\command" "" '"$INSTDIR\${EXE}" "%1"'
    WriteRegStr HKLM "Software\AccessWord\${APP}\Capabilities" "ApplicationName" "${APP_TITLE} ${APP}"
    WriteRegStr HKLM "Software\AccessWord\${APP}\Capabilities" "ApplicationDescription" "${WHAT}"
    WriteRegStr HKLM "Software\RegisteredApplications" "${APP_TITLE} ${APP}" "Software\AccessWord\${APP}\Capabilities"
!macroend
!macro ForgetApp APP EXE WHAT
    DeleteRegKey HKLM "Software\Classes\Applications\${EXE}"
    DeleteRegValue HKLM "Software\RegisteredApplications" "${APP_TITLE} ${APP}"
    DeleteRegKey HKLM "Software\AccessWord\${APP}"
!macroend
!macro ForgetOneApp  ; the one program for everything, up to 3.0.0
    DeleteRegValue HKLM "Software\RegisteredApplications" "${TRIAL_TITLE}"
    DeleteRegValue HKLM "Software\RegisteredApplications" "${APP_TITLE}"
    DeleteRegKey HKLM "Software\AccessWord\Capabilities"
!macroend
!macro AddShortcut APP EXE WHAT
    CreateShortcut "$SMPROGRAMS\${APP_TITLE}\${APP_TITLE} ${APP}.lnk" "$INSTDIR\${EXE}" "" "" "" SW_SHOWNORMAL "" "${WHAT}"
!macroend
!macro ForgetShortcut APP EXE WHAT
    Delete "$SMPROGRAMS\${APP_TITLE}\${APP_TITLE} ${APP}.lnk"
!macroend
!macro ForgetFile APP EXE WHAT
    Delete "$INSTDIR\${EXE}"
!macroend
!macro ForgetType EXT KIND APP EXE
    DeleteRegKey HKLM "Software\Classes\AccessOffice.${EXT}"
    DeleteRegValue HKLM "Software\Classes\.${EXT}\OpenWithProgids" "AccessOffice.${EXT}"
    DeleteRegKey HKLM "Software\Classes\SystemFileAssociations\.${EXT}\shell\AccessOffice"
!macroend

!macro ForgetShortcuts TITLE
    Delete "$SMPROGRAMS\${TITLE}\${TITLE}.lnk"
    Delete "$SMPROGRAMS\${TITLE}\Instruction.lnk"
    Delete "$SMPROGRAMS\${TITLE}\Uninstall ${TITLE}.lnk"
    RMDir "$SMPROGRAMS\${TITLE}"
!macroend

Section "Install"
    SetOutPath "$INSTDIR"
    File "build\AccessWord.exe"
    File "build\AccessibleSheet.exe"
    File "build\AccessibleSlide.exe"
    File "build\AccessiblePDF.exe"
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
    !insertmacro ForgetShortcuts "${APP_NAME}"
    !insertmacro ForgetShortcuts "${TRIAL_TITLE}"

    CreateDirectory "$SMPROGRAMS\${APP_TITLE}"
    Delete "$SMPROGRAMS\${APP_TITLE}\${APP_TITLE}.lnk"  ; of version 3.0.0, one for everything
    !insertmacro ForEachApp AddShortcut
    CreateShortcut "$SMPROGRAMS\${APP_TITLE}\Instruction.lnk" "$INSTDIR\Instruction.txt"
    CreateShortcut "$SMPROGRAMS\${APP_TITLE}\Uninstall ${APP_TITLE}.lnk" "$INSTDIR\Uninstall.exe"

    SetRegView 64  ; the installer is a 32-bit program, and Windows looks for these among the 64-bit ones
    !insertmacro ForgetOneApp
    !insertmacro ForEachApp OfferApp
    !insertmacro ForEachType OfferType
    SetRegView 32
    System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
SectionEnd

Section "Uninstall"
    !insertmacro ForEachApp ForgetFile
    Delete "$INSTDIR\nvdaControllerClient64.dll"
    Delete "$INSTDIR\Instruction.txt"
    Delete "$INSTDIR\Uninstall.exe"
    !insertmacro ForEachApp ForgetShortcut
    !insertmacro ForgetShortcuts "${APP_TITLE}"
    RMDir "$INSTDIR"
    SetRegView 64
    !insertmacro ForEachType ForgetType
    !insertmacro ForEachApp ForgetApp
    !insertmacro ForgetOneApp
    DeleteRegKey /ifempty HKLM "Software\AccessWord"
    SetRegView 32
    System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
    DeleteRegKey HKLM "${UNINST_KEY}"
    DeleteRegKey HKLM "Software\${APP_NAME}"
SectionEnd
