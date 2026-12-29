; n1/win-installer: the per-user Windows installer for the native desktop shell (NSIS 3, Unicode). No administrator rights: everything goes under the user's profile and HKCU.
; Build (CI does this in .github/workflows/native-desktop.yml, windows job; makensis also runs on Linux for a syntax check):
;   makensis -DSRC=<folder with Thunder Plus.exe, WebView2Loader.dll, nuked_opl3.dll, nuked_opn2.dll, nuked_opm.dll, web\...> -DVERSION=<text> -DOUTFILE=<setup.exe> thunder-plus.nsi
; The .thunder association is NOT written here: the installed exe does it (`Thunder Plus.exe --register-file-type`, win/main_win.cpp + shared/file_assoc.h), so there is one source of truth for the keys.
; Uninstall removes the files, the Start menu shortcut and (through `--unregister-file-type`) the association; the user's data (AppData: audio.json, settings, projects) is never touched.
; The Microsoft Edge WebView2 Evergreen runtime is assumed present (it ships with Windows 11 and current Windows 10); only WebView2Loader.dll travels in the folder, as in the zip. The shell shows a message if the runtime is missing.
Unicode true
!ifndef SRC
  !error "pass -DSRC=<folder holding Thunder Plus.exe>"
!endif
!ifndef VERSION
  !define VERSION "0.0.0-native"
!endif
!ifndef OUTFILE
  !define OUTFILE "thunder-plus-windows-x64-setup.exe"
!endif

!define APPNAME "Thunder Plus (native)"
!define EXENAME "Thunder Plus.exe"
!define UNINSTKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\ThunderPlusNative"
!define APPMUTEX "Local\ThunderPlusNative.SingleInstance"   ; = kMutexName in win/main_win.cpp: held while the app runs

Name "${APPNAME}"
OutFile "${OUTFILE}"
RequestExecutionLevel user
InstallDir "$LOCALAPPDATA\Programs\Thunder Plus Native"
InstallDirRegKey HKCU "Software\Thunder Plus Native" "InstallDir"
SetCompressor /SOLID lzma
ShowInstDetails nevershow
ShowUninstDetails nevershow
BrandingText "Thunder Plus native desktop ${VERSION} (unsigned)"

!include "MUI2.nsh"
!include "LogicLib.nsh"
!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN "$INSTDIR\${EXENAME}"
!define MUI_FINISHPAGE_RUN_TEXT "Open Thunder Plus"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

; A running app holds its exe and DLLs open: an upgrade would leave a mix of old and new files, an uninstall would leave them behind with the Settings > Apps entry already gone.
; Asked before any file is touched. A silent run (/S) cannot ask: it stops with exit code 2.
!macro CheckAppClosed
  ${Do}
    System::Call 'kernel32::OpenMutexW(i 0x100000, i 0, w "${APPMUTEX}") p .r0'
    ${If} $0 P= 0
      ${ExitDo}
    ${EndIf}
    System::Call 'kernel32::CloseHandle(p r0)'
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Thunder Plus is running. Close it, then press Retry." /SD IDCANCEL IDRETRY +3
    SetErrorLevel 2
    Abort "Thunder Plus is running."
  ${Loop}
!macroend

Section "Install"
  !insertmacro CheckAppClosed
  SetOutPath "$INSTDIR"
  ; only the app (the build folder also holds the test programs and .lib files, which are not shipped); keep in step with the Uninstall section and the zip step in native-desktop.yml
  File "${SRC}\${EXENAME}"
  File "${SRC}\WebView2Loader.dll"
  File "${SRC}\nuked_opl3.dll"   ; the chip layers' LGPL cores, shared libraries beside the exe (replaceable)
  File "${SRC}\nuked_opn2.dll"
  File "${SRC}\nuked_opm.dll"
  File /r "${SRC}\web"
  WriteUninstaller "$INSTDIR\Uninstall.exe"

  CreateShortcut "$SMPROGRAMS\${APPNAME}.lnk" "$INSTDIR\${EXENAME}" "" "$INSTDIR\${EXENAME}" 0

  ; the .thunder association: the shell writes its own per-user keys and exits (no window). A failure is not fatal: the app still works, and the flag can be run by hand.
  ExecWait '"$INSTDIR\${EXENAME}" --register-file-type' $0
  ${If} $0 != 0
    DetailPrint "File type registration returned $0"
    ${IfNot} ${Silent}
      MessageBox MB_OK|MB_ICONINFORMATION "Thunder Plus is installed, but the .thunder file type could not be registered. You can run: $\"$INSTDIR\${EXENAME}$\" --register-file-type"
    ${EndIf}
  ${EndIf}

  WriteRegStr HKCU "Software\Thunder Plus Native" "InstallDir" "$INSTDIR"
  WriteRegStr HKCU "${UNINSTKEY}" "DisplayName" "${APPNAME}"
  WriteRegStr HKCU "${UNINSTKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINSTKEY}" "Publisher" "Thunder Plus"
  WriteRegStr HKCU "${UNINSTKEY}" "DisplayIcon" "$INSTDIR\${EXENAME}"
  WriteRegStr HKCU "${UNINSTKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINSTKEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKCU "${UNINSTKEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegDWORD HKCU "${UNINSTKEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINSTKEY}" "NoRepair" 1
SectionEnd

Section "Uninstall"
  !insertmacro CheckAppClosed
  ; take the association out first (the installed exe still exists); only OUR keys go, another app's .thunder entries stay
  IfFileExists "$INSTDIR\${EXENAME}" 0 +2
    ExecWait '"$INSTDIR\${EXENAME}" --unregister-file-type' $0
  Delete "$SMPROGRAMS\${APPNAME}.lnk"
  ; only what the install section lays down (the exe, the loader, web\ and the uninstaller), never a recursive wipe of $INSTDIR: a custom install folder may hold the user's other files.
  ; The user's data lives in AppData and stays. Keep this list in step with the install section (the zip's contents: exe, WebView2Loader.dll, web\).
  Delete "$INSTDIR\${EXENAME}"
  Delete "$INSTDIR\WebView2Loader.dll"
  Delete "$INSTDIR\nuked_opl3.dll"
  Delete "$INSTDIR\nuked_opn2.dll"
  Delete "$INSTDIR\nuked_opm.dll"
  RMDir /r "$INSTDIR\web"
  Delete "$INSTDIR\Uninstall.exe"
  ; non-recursive: removed only if now empty
  RMDir "$INSTDIR"
  DeleteRegKey HKCU "${UNINSTKEY}"
  DeleteRegKey HKCU "Software\Thunder Plus Native"
SectionEnd
