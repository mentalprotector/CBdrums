Unicode true
!include "MUI2.nsh"
!include "x64.nsh"
!define KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\CBdrums"
!define FACTORY "$PROGRAMFILES64\CBdrums\Factory"
!define SAMPLES "Library\Instruments\GC CR CR CN 1 Samples"
Name "CBdrums"
OutFile "${OUTPUT}"
RequestExecutionLevel admin
InstallDir "$COMMONFILES64\VST3\CBdrums.vst3"
SetCompressor /SOLID lzma
!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TEXT "$(Welcome)"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_TEXT "$(Finished)"
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "Russian"

LangString Welcome ${LANG_ENGLISH} "Close your DAW. Setup will install CBdrums VST3, drum samples and reverb files. Allow 4.1 GB of free space on the system drive."
LangString Welcome ${LANG_RUSSIAN} "Закройте музыкальную программу. Установщик скопирует плагин CBdrums VST3, сэмплы барабанов и файлы реверберации. На системном диске нужно 4,1 ГБ свободного места."
LangString Finished ${LANG_ENGLISH} "Add CBdrums as a VST3 instrument in your DAW. The library loads automatically. You can now delete the downloaded ZIP and its extracted copy."
LangString Finished ${LANG_RUSSIAN} "Добавьте CBdrums на дорожку как VST3-инструмент. Библиотека загрузится автоматически. Скачанный ZIP и распакованную копию теперь можно удалить."
LangString Missing ${LANG_ENGLISH} "Missing or incomplete file: $1. Extract the entire ZIP, keep its folders together and run setup from Windows-x64."
LangString Missing ${LANG_RUSSIAN} "Отсутствует или повреждён файл $1. Распакуйте весь ZIP, сохраните структуру папок и запустите установщик из Windows-x64."
LangString Failed ${LANG_ENGLISH} "Could not install $1. Check free disk space, close your DAW and run setup again."
LangString Failed ${LANG_RUSSIAN} "Не удалось установить $1. Проверьте свободное место на диске, закройте музыкальную программу и повторите установку."
LangString Locked ${LANG_ENGLISH} "Close your DAW and run the uninstaller again."
LangString Locked ${LANG_RUSSIAN} "Закройте музыкальную программу и повторите удаление."
LangString Checking ${LANG_ENGLISH} "Checking samples and reverb files"
LangString Checking ${LANG_RUSSIAN} "Проверка сэмплов и файлов реверберации"
LangString Copying ${LANG_ENGLISH} "Installing samples and reverb files"
LangString Copying ${LANG_RUSSIAN} "Установка сэмплов и файлов реверберации"
LangString Removing ${LANG_ENGLISH} "Removing installed samples and reverb files"
LangString Removing ${LANG_RUSSIAN} "Удаление установленных сэмплов и файлов реверберации"

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "Windows x64 is required."
    Abort
  ${EndIf}
  IfFileExists "$COMMONFILES64\VST3\Ballou Drums.vst3\*.*" 0 +3
    MessageBox MB_ICONSTOP "CBdrums replaces Ballou Drums. Uninstall the previous plug-in first to avoid duplicate VST3 entries. Keep your sample library and settings."
    Abort
  SetRegView 64
  StrCpy $INSTDIR "$COMMONFILES64\VST3\CBdrums.vst3"
FunctionEnd

; Each pair of LF-terminated lines holds a relative path and its byte count.
; Both installers use their own embedded copy, never a list from the user.
!macro FactoryFiles action
  ClearErrors
  FileOpen $0 "$PLUGINSDIR\factory.txt" r
  IfErrors failed
  StrCpy $6 0
  SetDetailsPrint textonly
  ${While} $6 < 18773
    FileRead $0 $1
    FileRead $0 $2
    IfErrors failed
    StrCpy $1 $1 -1
    StrCpy $2 $2 -1
    IntOp $7 $6 % 250
    ${If} $7 == 0
      DetailPrint "$(${action})  $6 / 18773"
    ${EndIf}
    !if "${action}" == "Checking"
      FileOpen $3 "$EXEDIR\..\$1" r
      IfErrors missing
      FileSeek $3 0 END $4
      FileClose $3
      StrCmp $4 $2 +2
      Goto missing
    !else if "${action}" == "Copying"
      StrCpy $3 "$EXEDIR\..\$1"
      StrCpy $4 "${FACTORY}\$1"
      System::Call /NOUNLOAD 'kernel32::CopyFileW(w r3, w r4, i 0) i.r5'
      StrCmp $5 0 failed
    !else
      IfFileExists "${FACTORY}\$1" 0 +3
      Delete "${FACTORY}\$1"
      IfErrors failed
    !endif
    IntOp $6 $6 + 1
  ${EndWhile}
  FileClose $0
  SetDetailsPrint both
!macroend

Section "CBdrums"
  InitPluginsDir
  File "/oname=$PLUGINSDIR\factory.txt" "${MANIFEST}"
  !insertmacro FactoryFiles Checking
  SetOutPath "$INSTDIR\Contents\x86_64-win"
  File "${BUNDLE}/Contents/x86_64-win/CBdrums.vst3"
  SetOutPath "$INSTDIR\Contents\Resources"
  File "${BUNDLE}/Contents/Resources/moduleinfo.json"
  File "${SOURCE}"
  SetOutPath "$PROGRAMFILES64\CBdrums"
  WriteUninstaller "$OUTDIR\Uninstall.exe"
  WriteRegStr HKLM "${KEY}" "DisplayName" "CBdrums VST3"
  WriteRegStr HKLM "${KEY}" "DisplayVersion" "0.1.10"
  WriteRegStr HKLM "${KEY}" "UninstallString" '"$OUTDIR\Uninstall.exe"'
  WriteRegDWORD HKLM "${KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${KEY}" "NoRepair" 1
  CreateDirectory "${FACTORY}\${SAMPLES}"
  CreateDirectory "${FACTORY}\Impulse Responses"
  IfErrors failed
  !insertmacro FactoryFiles Copying
  Goto done
missing:
  MessageBox MB_ICONSTOP "$(Missing)"
  Abort
failed:
  MessageBox MB_ICONSTOP "$(Failed)"
  Abort
done:
SectionEnd

Section "Uninstall"
  SetRegView 64
  StrCpy $INSTDIR "$COMMONFILES64\VST3\CBdrums.vst3"
  InitPluginsDir
  File "/oname=$PLUGINSDIR\factory.txt" "${MANIFEST}"
  ClearErrors
  Delete "$INSTDIR\Contents\x86_64-win\CBdrums.vst3"
  Delete "$INSTDIR\Contents\Resources\moduleinfo.json"
  Delete "$INSTDIR\Contents\Resources\Source.tar.gz"
  IfErrors failed
  RMDir "$INSTDIR\Contents\x86_64-win"
  RMDir "$INSTDIR\Contents\Resources"
  RMDir "$INSTDIR\Contents"
  RMDir "$INSTDIR"
  !insertmacro FactoryFiles Removing
  RMDir "${FACTORY}\${SAMPLES}"
  RMDir "${FACTORY}\Library\Instruments"
  RMDir "${FACTORY}\Library"
  RMDir "${FACTORY}\Impulse Responses"
  RMDir "${FACTORY}"
  DeleteRegKey HKLM "${KEY}"
  Delete "$PROGRAMFILES64\CBdrums\Uninstall.exe"
  RMDir "$PROGRAMFILES64\CBdrums"
  Goto done
failed:
  MessageBox MB_ICONSTOP "$(Locked)"
  Abort
done:
SectionEnd
