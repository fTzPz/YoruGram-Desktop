; Ordinary per-user proxy client only. Build through build_nsis_installer.py.
Unicode true
RequestExecutionLevel user
ManifestSupportedOS all
SetCompressor /SOLID lzma
CRCCheck force
!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "FileFunc.nsh"
!include "WinVer.nsh"
!include "x64.nsh"
!include "build-defines.nsh"

Name "AriVPN ${APP_VERSION} (proxy)"
OutFile "${SETUP_FILE}"
InstallDir "$LOCALAPPDATA\Programs\AriGram\AriVPN"
BrandingText "AriGram / AriVPN"
VIProductVersion "${NUMERIC_VERSION}.0"
VIAddVersionKey /LANG=1049 "ProductName" "AriVPN proxy installer"
VIAddVersionKey /LANG=1049 "ProductVersion" "${APP_VERSION}"
VIAddVersionKey /LANG=1049 "FileVersion" "${APP_VERSION}"
VIAddVersionKey /LANG=1049 "FileDescription" "AriVPN per-user proxy installer"
VIAddVersionKey /LANG=1049 "LegalCopyright" "AriGram contributors"
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\AriVPN-Proxy-NSIS"
!define OWNER_FILE ".arivpn-nsis-owner"
!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TEXT "Установка AriVPN для текущей учётной записи Windows.$\r$\n$\r$\nЭто alpha-клиент локального SOCKS5-прокси. В приложениях нужно отдельно указать прокси и удалённый DNS.$\r$\n$\r$\nУстановщик и клиент ещё требуют проверки на Windows 10/11."
!define MUI_FINISHPAGE_TEXT "Файлы AriVPN установлены. Клиент доступен в меню «Пуск».$\r$\n$\r$\nИмпортируйте свою действующую подписку, выберите сервер и подключитесь. Подключение включается вручную."
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${PAYLOAD_ROOT}/LICENSE.txt"
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "Russian"

; Check every component of a path. Missing components are allowed; access
; errors and junctions/symlinks abort. Both install and uninstall use this.
!macro PathFunction PREFIX
Function ${PREFIX}CheckPath
  Exch $0
  Push $1
  Push $2
  path_loop:
    StrCmp $0 "" path_done
    System::Call 'kernel32::GetFileAttributesW(w r0) i .r1'
    ${If} $1 == -1
      System::Call 'kernel32::GetLastError() i .r2'
      ${If} $2 != 2
      ${AndIf} $2 != 3
        MessageBox MB_ICONSTOP "Нет безопасного доступа к пути: $0"
        Abort
      ${EndIf}
    ${Else}
      IntOp $2 $1 & 0x400
      ${If} $2 != 0
        MessageBox MB_ICONSTOP "Путь содержит ссылку или junction: $0"
        Abort
      ${EndIf}
    ${EndIf}
    ${GetParent} "$0" $1
    StrCmp $0 $1 path_done
    StrCpy $0 $1
    Goto path_loop
  path_done:
  Pop $2
  Pop $1
  Pop $0
FunctionEnd
!macroend
!insertmacro PathFunction ""
!insertmacro PathFunction "un."

Function RequireEmptyDirectory
  Exch $0
  Push $1
  Push $2
  Push $3
  System::Call 'kernel32::GetFileAttributesW(w r0) i .r1'
  StrCpy $3 $1
  ${If} $1 != -1
    IntOp $2 $1 & 0x10
    ${If} $2 == 0
      MessageBox MB_ICONSTOP "Вместо каталога найден файл: $0"
      Abort
    ${EndIf}
  ${EndIf}
  ClearErrors
  FindFirst $1 $2 "$0\*"
  ${If} ${Errors}
  ${AndIf} $3 != -1
    MessageBox MB_ICONSTOP "Не удалось проверить содержимое каталога: $0"
    Abort
  ${EndIf}
  empty_loop:
    StrCmp $2 "" empty_done
    StrCmp $2 "." empty_next
    StrCmp $2 ".." empty_next
    FindClose $1
    MessageBox MB_ICONSTOP "Каталог уже содержит файлы: $0$\r$\nСначала закройте и удалите предыдущую установку AriVPN её установщиком. Пользовательские данные сохраняются."
    Abort
  empty_next:
    FindNext $1 $2
    Goto empty_loop
  empty_done:
  FindClose $1
  Pop $3
  Pop $2
  Pop $1
  Pop $0
FunctionEnd

Function CheckInstallDestination
  ; /D= cannot redirect this installer to an arbitrary directory.
  StrCpy $INSTDIR "$LOCALAPPDATA\Programs\AriGram\AriVPN"
  Push $INSTDIR
  Call CheckPath
  Push $INSTDIR
  Call RequireEmptyDirectory
  Push "$SMPROGRAMS\AriVPN Proxy"
  Call CheckPath
  Push "$SMPROGRAMS\AriVPN Proxy"
  Call RequireEmptyDirectory
  ReadRegStr $0 HKCU "${UNINSTALL_KEY}" "InstallLocation"
  ${If} $0 != ""
    MessageBox MB_ICONSTOP "Сначала удалите существующую установку AriVPN Proxy в параметрах Windows."
    Abort
  ${EndIf}
FunctionEnd

Function .onInit
  SetShellVarContext current
  SetRegView 64
  ${IfNot} ${AtLeastWin10}
    MessageBox MB_ICONSTOP "Требуется Windows 10 или Windows 11."
    Abort
  ${EndIf}
  ${IfNot} ${IsNativeAMD64}
    MessageBox MB_ICONSTOP "Эта сборка предназначена для Windows x64 на процессоре Intel или AMD."
    Abort
  ${EndIf}
  Call CheckInstallDestination
FunctionEnd

Section "AriVPN"
  ; Recheck after the welcome/license pages, before the first write.
  Call CheckInstallDestination
  ClearErrors
  SetOutPath "$INSTDIR"
  FileOpen $0 "$INSTDIR\${OWNER_FILE}" w
  IfErrors install_failed
  FileWrite $0 "${OWNER_TOKEN}"
  FileClose $0
  IfErrors install_failed
  WriteUninstaller "$INSTDIR\Uninstall-AriVPN.exe"
  IfErrors install_failed
  ; Register cleanup before copying payload, including interrupted installs.
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayName" "AriVPN ${APP_VERSION} (proxy)"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayVersion" "${APP_VERSION}"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "Publisher" "AriGram"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "UninstallString" '$\"$INSTDIR\Uninstall-AriVPN.exe$\"'
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\AriVPN.exe"
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoRepair" 1
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "EstimatedSize" ${PAYLOAD_KIB}
  IfErrors install_failed
  !include "install-files.nsh"
  CreateDirectory "$SMPROGRAMS\AriVPN Proxy"
  CreateShortcut "$SMPROGRAMS\AriVPN Proxy\AriVPN.lnk" "$INSTDIR\AriVPN.exe"
  IfErrors install_failed
  Goto install_done
  install_failed:
    MessageBox MB_ICONSTOP "Установка не завершена. Закройте AriVPN. Если файлы уже созданы, запустите Uninstall-AriVPN.exe из каталога установки, затем повторите установку."
    Abort
  install_done:
SectionEnd

Function un.onInit
  SetShellVarContext current
  SetRegView 64
  StrCpy $0 "$LOCALAPPDATA\Programs\AriGram\AriVPN"
  StrCmp $INSTDIR $0 +3
    MessageBox MB_ICONSTOP "Удаление разрешено только из исходного каталога установки AriVPN."
    Abort
  Push "$INSTDIR\${OWNER_FILE}"
  Call un.CheckPath
  ClearErrors
  FileOpen $0 "$INSTDIR\${OWNER_FILE}" r
  IfErrors un_invalid
  FileRead $0 $1
  FileClose $0
  StrCmp $1 "${OWNER_TOKEN}" un_valid
  un_invalid:
    MessageBox MB_ICONSTOP "Не удалось подтвердить принадлежность файлов этой установке AriVPN."
    Abort
  un_valid:
  !include "validate-uninstall.nsh"
FunctionEnd

!macro DeleteOwned PATH
  IfFileExists "${PATH}" 0 +4
    ClearErrors
    Delete "${PATH}"
    IfErrors un_failed
!macroend

Section "Uninstall"
  !include "delete-files.nsh"
  !insertmacro DeleteOwned "$SMPROGRAMS\AriVPN Proxy\AriVPN.lnk"
  ; Remove only the startup command pointing at this exact installation.
  ReadRegStr $0 HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "AriVPN"
  StrCmp $0 '$\"$INSTDIR\AriVPN.exe$\" --background' 0 +2
    DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "AriVPN"
  ReadRegStr $0 HKCU "${UNINSTALL_KEY}" "InstallLocation"
  StrCmp $0 $INSTDIR 0 +2
    DeleteRegKey HKCU "${UNINSTALL_KEY}"
  !insertmacro DeleteOwned "$INSTDIR\${OWNER_FILE}"
  !insertmacro DeleteOwned "$INSTDIR\Uninstall-AriVPN.exe"
  !include "delete-directories.nsh"
  RMDir "$SMPROGRAMS\AriVPN Proxy"
  RMDir "$INSTDIR"
  Goto un_done
  un_failed:
    MessageBox MB_ICONSTOP "Некоторые файлы заняты или недоступны. Закройте AriVPN и запустите удаление снова. Данные профиля в каталоге пользователя сохраняются."
    Abort
  un_done:
SectionEnd
