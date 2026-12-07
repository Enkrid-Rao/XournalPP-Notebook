; Personal Xournal++ Notebook fork installer.
; Installs side-by-side with upstream Xournal++ under its own product name/path.

Unicode true

!include "MUI2.nsh"
!include "x64.nsh"

!ifndef APP_VERSION
  !define APP_VERSION "1.3.8-notebook.6"
!endif
!ifndef SETUP_DIR
  !define SETUP_DIR "dist"
!endif
!ifndef OUTPUT_INSTALLER_FILE
  !define OUTPUT_INSTALLER_FILE "Xournal++Notebook-setup.exe"
!endif
!ifndef REPO_DIR
  !define REPO_DIR "."
!endif

!define APP_NAME "Xournal++ Notebook"
!define APP_EXE "$INSTDIR\bin\xournalpp-wrapper.exe"
!define APP_REG "Software\Xournal++ Notebook"
!define APP_PROGID "Xournal++Notebook.File"

Name "${APP_NAME} ${APP_VERSION}"
OutFile "${OUTPUT_INSTALLER_FILE}"
InstallDir "$PROGRAMFILES64\Xournal++ Notebook"
InstallDirRegKey HKLM "${APP_REG}" "InstallDir"
RequestExecutionLevel admin
SetCompressor /SOLID lzma

Function .onInit
    SetShellVarContext all
FunctionEnd

!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN "${APP_EXE}"
!define MUI_FINISHPAGE_RUN_TEXT "Launch Xournal++ Notebook"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${REPO_DIR}\LICENSE"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "SimpChinese"

Section "Xournal++ Notebook" SecMain
    SectionIn RO
    SetOutPath "$INSTDIR"
    File /r "${SETUP_DIR}\*"

    WriteUninstaller "$INSTDIR\Uninstall.exe"
    WriteRegStr HKLM "${APP_REG}" "InstallDir" "$INSTDIR"

    ; Start Menu (all users)
    CreateDirectory "$SMPROGRAMS\Xournal++ Notebook"
    CreateShortcut "$SMPROGRAMS\Xournal++ Notebook\Xournal++ Notebook.lnk" "${APP_EXE}"
    CreateShortcut "$SMPROGRAMS\Xournal++ Notebook\Uninstall Xournal++ Notebook.lnk" "$INSTDIR\Uninstall.exe"

    ; Add/Remove Programs
    WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Xournal++ Notebook" "DisplayName" "${APP_NAME}"
    WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Xournal++ Notebook" "DisplayVersion" "${APP_VERSION}"
    WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Xournal++ Notebook" "Publisher" "Enkrid-Rao (personal fork)"
    WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Xournal++ Notebook" "URLInfoAbout" "https://github.com/Enkrid-Rao/XournalPP-Notebook"
    WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Xournal++ Notebook" "InstallLocation" "$INSTDIR"
    WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Xournal++ Notebook" "DisplayIcon" "${APP_EXE}"
    WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Xournal++ Notebook" "UninstallString" '"$INSTDIR\Uninstall.exe"'
    WriteRegDWORD HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Xournal++ Notebook" "NoModify" 1
    WriteRegDWORD HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Xournal++ Notebook" "NoRepair" 1

    ; .xopp association (our own ProgID; does not reuse upstream Xournal++.File)
    WriteRegStr HKLM "Software\Classes\.xopp" "" "${APP_PROGID}"
    WriteRegStr HKLM "Software\Classes\${APP_PROGID}" "" "${APP_NAME} document"
    WriteRegStr HKLM "Software\Classes\${APP_PROGID}\DefaultIcon" "" "${APP_EXE},0"
    WriteRegStr HKLM "Software\Classes\${APP_PROGID}\shell\open\command" "" '"${APP_EXE}" "%1"'
    System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0x1000, i 0, i 0)'
SectionEnd

Section "Uninstall"
    SetShellVarContext all

    Delete "$SMPROGRAMS\Xournal++ Notebook\Xournal++ Notebook.lnk"
    Delete "$SMPROGRAMS\Xournal++ Notebook\Uninstall Xournal++ Notebook.lnk"
    RMDir "$SMPROGRAMS\Xournal++ Notebook"

    DeleteRegKey HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Xournal++ Notebook"
    DeleteRegKey HKLM "${APP_REG}"
    DeleteRegKey HKLM "Software\Classes\${APP_PROGID}"

    ; Remove .xopp only if it still points at us.
    ReadRegStr $0 HKLM "Software\Classes\.xopp" ""
    ${If} $0 == "${APP_PROGID}"
        DeleteRegKey HKLM "Software\Classes\.xopp"
    ${EndIf}

    RMDir /r "$INSTDIR\bin"
    RMDir /r "$INSTDIR\lib"
    RMDir /r "$INSTDIR\share"
    Delete "$INSTDIR\Uninstall.exe"
    RMDir "$INSTDIR"
SectionEnd


