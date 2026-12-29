Unicode true

; Four programs of their own: Doc, Sheet, Slide and PDF. Up to 3.0.0 the program, its folder and its registry keys were called
; OLD_NAME; builds before that release had the title TRIAL_TITLE. An installed old version is taken away, and the programs
; themselves give the settings of each user the new folder name (TakeOverFolder in src/apps.cpp).
!define APP_TITLE "Accessible Office"
!define TRIAL_TITLE "Access Office"
!define OLD_NAME "AccessWord"
!define APP_VERSION "3.5.0"
!define UNINST_KEYS "Software\Microsoft\Windows\CurrentVersion\Uninstall"
!define UNINST_KEY "${UNINST_KEYS}\${APP_TITLE}"

Name "${APP_TITLE} ${APP_VERSION}"
OutFile "build\AccessibleOffice-Setup-${APP_VERSION}.exe"
InstallDir "$PROGRAMFILES64\${APP_TITLE}"
InstallDirRegKey HKLM "Software\${APP_TITLE}" "InstallDir"
RequestExecutionLevel admin
ShowInstDetails show

; what Windows shows of the setup program itself
VIProductVersion "${APP_VERSION}.0"
VIAddVersionKey /LANG=0 "ProductName" "${APP_TITLE}"
VIAddVersionKey /LANG=0 "FileDescription" "${APP_TITLE} Setup"
VIAddVersionKey /LANG=0 "CompanyName" "Computer Access group"
VIAddVersionKey /LANG=0 "LegalCopyright" "Computer Access group, GNU GPL 3.0"
VIAddVersionKey /LANG=0 "FileVersion" "${APP_VERSION}"
VIAddVersionKey /LANG=0 "ProductVersion" "${APP_VERSION}"

Page directory
Page instfiles
UninstPage uninstConfirm
UninstPage instfiles

; "Open with" and the menu of the Applications key offer for each file the program that is made for it. Which program
; opens them with Enter stays as the user has it; Windows lets them choose that in Settings, Default apps.
!macro ForEachType M
    !insertmacro ${M} "docx" "Word" "Doc" "AccessibleDoc.exe"
    !insertmacro ${M} "doc" "Word" "Doc" "AccessibleDoc.exe"
    !insertmacro ${M} "xlsx" "Excel" "Sheet" "AccessibleSheet.exe"
    !insertmacro ${M} "xls" "Excel" "Sheet" "AccessibleSheet.exe"
    !insertmacro ${M} "csv" "Excel" "Sheet" "AccessibleSheet.exe"
    !insertmacro ${M} "pptx" "PowerPoint" "Slide" "AccessibleSlide.exe"
    !insertmacro ${M} "ppt" "PowerPoint" "Slide" "AccessibleSlide.exe"
    !insertmacro ${M} "pdf" "PDF" "PDF" "AccessiblePDF.exe"
!macroend
!macro ForEachApp M
    !insertmacro ${M} "Doc" "AccessibleDoc.exe" "Word documents for screen reader users"
    !insertmacro ${M} "Sheet" "AccessibleSheet.exe" "Excel workbooks for screen reader users"
    !insertmacro ${M} "Slide" "AccessibleSlide.exe" "PowerPoint presentations for screen reader users"
    !insertmacro ${M} "PDF" "AccessiblePDF.exe" "PDF files as text for screen reader users"
!macroend

; The names of the types (AccessOffice.xlsx ...) are those of version 3.0.0, so that a choice made in Windows stays. Windows shows
; the name of the program, not these.
!macro OfferType EXT KIND APP EXE
    WriteRegStr HKLM "Software\Classes\Applications\${EXE}\SupportedTypes" ".${EXT}" ""
    WriteRegStr HKLM "Software\Classes\AccessOffice.${EXT}" "" "${KIND} file (.${EXT})"
    WriteRegStr HKLM "Software\Classes\AccessOffice.${EXT}\DefaultIcon" "" "$INSTDIR\${EXE},0"
    WriteRegStr HKLM "Software\Classes\AccessOffice.${EXT}\shell\open\command" "" '"$INSTDIR\${EXE}" "%1"'
    WriteRegStr HKLM "Software\Classes\.${EXT}\OpenWithProgids" "AccessOffice.${EXT}" ""
    WriteRegStr HKLM "Software\${APP_TITLE}\${APP}\Capabilities\FileAssociations" ".${EXT}" "AccessOffice.${EXT}"
    WriteRegStr HKLM "Software\Classes\SystemFileAssociations\.${EXT}\shell\AccessOffice" "" "Open in Accessible &Office ${APP}"
    WriteRegStr HKLM "Software\Classes\SystemFileAssociations\.${EXT}\shell\AccessOffice" "Icon" "$INSTDIR\${EXE},0"
    WriteRegStr HKLM "Software\Classes\SystemFileAssociations\.${EXT}\shell\AccessOffice\command" "" '"$INSTDIR\${EXE}" "%1"'
!macroend
!macro OfferApp APP EXE WHAT
    DeleteRegKey HKLM "Software\Classes\Applications\${EXE}"
    WriteRegStr HKLM "Software\Classes\Applications\${EXE}" "FriendlyAppName" "${APP_TITLE} ${APP}"
    WriteRegStr HKLM "Software\Classes\Applications\${EXE}\shell\open\command" "" '"$INSTDIR\${EXE}" "%1"'
    WriteRegStr HKLM "Software\${APP_TITLE}\${APP}\Capabilities" "ApplicationName" "${APP_TITLE} ${APP}"
    WriteRegStr HKLM "Software\${APP_TITLE}\${APP}\Capabilities" "ApplicationDescription" "${WHAT}"
    WriteRegStr HKLM "Software\RegisteredApplications" "${APP_TITLE} ${APP}" "Software\${APP_TITLE}\${APP}\Capabilities"
!macroend
!macro ForgetApp APP EXE WHAT
    DeleteRegKey HKLM "Software\Classes\Applications\${EXE}"
    DeleteRegValue HKLM "Software\RegisteredApplications" "${APP_TITLE} ${APP}"
    DeleteRegKey HKLM "Software\${APP_TITLE}\${APP}"
!macroend
!macro ForgetOneApp  ; the one program for everything, up to 3.0.0
    DeleteRegValue HKLM "Software\RegisteredApplications" "${TRIAL_TITLE}"
    DeleteRegValue HKLM "Software\RegisteredApplications" "${APP_TITLE}"
    DeleteRegKey HKLM "Software\${OLD_NAME}"
    DeleteRegKey HKLM "Software\Classes\Applications\${OLD_NAME}.exe"
!macroend
; Somebody may have chosen the old program file itself for a type, with "Choose an app on your PC". The choice stays with that
; name in Windows, so the name leads to Doc, which hands files of other kinds on. It is not offered in "Open with".
!macro OldFileLeadsToDoc
    WriteRegStr HKLM "Software\Classes\Applications\${OLD_NAME}.exe" "FriendlyAppName" "${APP_TITLE} Doc"
    WriteRegStr HKLM "Software\Classes\Applications\${OLD_NAME}.exe" "NoOpenWith" ""
    WriteRegStr HKLM "Software\Classes\Applications\${OLD_NAME}.exe\shell\open\command" "" '"$INSTDIR\AccessibleDoc.exe" "%1"'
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

Var OldDir  ; where OLD_NAME is installed, or ""

Function .onInit
    ReadRegStr $OldDir HKLM "Software\${OLD_NAME}" "InstallDir"
    ; a folder that somebody chose stays; only the usual one gets the new name
    StrCmp $OldDir "" done
    StrCmp $OldDir "$PROGRAMFILES64\${OLD_NAME}" done
    StrCmp $INSTDIR "$PROGRAMFILES64\${APP_TITLE}" 0 done
        StrCpy $INSTDIR $OldDir
    done:
FunctionEnd

; The files of versions up to 3.0.0. One that is in use goes at the next start of Windows.
Function RemoveOld
    StrCmp $OldDir "" done
    Delete /REBOOTOK "$OldDir\${OLD_NAME}.exe"
    StrCmp $OldDir $INSTDIR same
        Delete /REBOOTOK "$OldDir\AccessibleSheet.exe"  ; test builds of 3.1.0 had these in the old folder
        Delete /REBOOTOK "$OldDir\AccessibleSlide.exe"
        Delete /REBOOTOK "$OldDir\AccessiblePDF.exe"
        Delete /REBOOTOK "$OldDir\nvdaControllerClient64.dll"
        Delete /REBOOTOK "$OldDir\Instruction.txt"
        Delete /REBOOTOK "$OldDir\Uninstall.exe"
        RMDir /REBOOTOK "$OldDir"
    same:
    DeleteRegKey HKLM "${UNINST_KEYS}\${OLD_NAME}"
    DeleteRegKey HKLM "Software\${OLD_NAME}"
    done:
    !insertmacro ForgetShortcuts "${OLD_NAME}"
    !insertmacro ForgetShortcuts "${TRIAL_TITLE}"
FunctionEnd

Section "Install"
    SetOutPath "$INSTDIR"
    File "build\AccessibleDoc.exe"
    File "build\AccessibleSheet.exe"
    File "build\AccessibleSlide.exe"
    File "build\AccessiblePDF.exe"
    File "build\nvdaControllerClient64.dll"
    File "Instruction.txt"
    WriteUninstaller "$INSTDIR\Uninstall.exe"

    Call RemoveOld
    WriteRegStr HKLM "Software\${APP_TITLE}" "InstallDir" "$INSTDIR"
    WriteRegStr HKLM "${UNINST_KEY}" "DisplayName" "${APP_TITLE}"
    WriteRegStr HKLM "${UNINST_KEY}" "DisplayVersion" "${APP_VERSION}"
    WriteRegStr HKLM "${UNINST_KEY}" "Publisher" "Computer Access group"
    WriteRegStr HKLM "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\AccessibleDoc.exe"
    WriteRegStr HKLM "${UNINST_KEY}" "UninstallString" "$\"$INSTDIR\Uninstall.exe$\""

    CreateDirectory "$SMPROGRAMS\${APP_TITLE}"
    Delete "$SMPROGRAMS\${APP_TITLE}\${APP_TITLE}.lnk"  ; of version 3.0.0, one for everything
    !insertmacro ForEachApp AddShortcut
    CreateShortcut "$SMPROGRAMS\${APP_TITLE}\Instruction.lnk" "$INSTDIR\Instruction.txt"
    CreateShortcut "$SMPROGRAMS\${APP_TITLE}\Uninstall ${APP_TITLE}.lnk" "$INSTDIR\Uninstall.exe"

    SetRegView 64  ; the installer is a 32-bit program, and Windows looks for these among the 64-bit ones
    !insertmacro ForgetOneApp
    !insertmacro OldFileLeadsToDoc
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
    DeleteRegKey /ifempty HKLM "Software\${APP_TITLE}"
    SetRegView 32
    System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
    DeleteRegKey HKLM "${UNINST_KEY}"
    DeleteRegKey HKLM "Software\${APP_TITLE}"
SectionEnd
