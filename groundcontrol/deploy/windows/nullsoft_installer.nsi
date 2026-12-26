!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "Win\COM.nsh"
!include "Win\Propkey.nsh"
!include "FileFunc.nsh"

RequestExecutionLevel admin

!macro DemoteShortCut target
    !insertmacro ComHlpr_CreateInProcInstance ${CLSID_ShellLink} ${IID_IShellLink} r0 ""
    ${If} $0 <> 0
        ${IUnknown::QueryInterface} $0 '("${IID_IPersistFile}",.r1)'
        ${If} $1 P<> 0
            ${IPersistFile::Load} $1 '("${target}",1)'
            ${IUnknown::Release} $1 ""
        ${EndIf}
        ${IUnknown::QueryInterface} $0 '("${IID_IPropertyStore}",.r1)'
        ${If} $1 P<> 0
            System::Call '*${SYSSTRUCT_PROPERTYKEY}(${PKEY_AppUserModel_StartPinOption})p.r2'
            System::Call '*${SYSSTRUCT_PROPVARIANT}(${VT_UI4},,&i4 ${APPUSERMODEL_STARTPINOPTION_NOPINONINSTALL})p.r3'
            ${IPropertyStore::SetValue} $1 '($2,$3)'

            System::Call '*$2${SYSSTRUCT_PROPERTYKEY}(${PKEY_AppUserModel_ExcludeFromShowInNewInstall})'
            System::Call '*$3${SYSSTRUCT_PROPVARIANT}(${VT_BOOL},,&i2 ${VARIANT_TRUE})'
            ${IPropertyStore::SetValue} $1 '($2,$3)'

            System::Free $2
            System::Free $3
            ${IPropertyStore::Commit} $1 ""
            ${IUnknown::Release} $1 ""
        ${EndIf}
        ${IUnknown::QueryInterface} $0 '("${IID_IPersistFile}",.r1)'
        ${If} $1 P<> 0
            ${IPersistFile::Save} $1 '("${target}",1)'
            ${IUnknown::Release} $1 ""
        ${EndIf}
        ${IUnknown::Release} $0 ""
    ${EndIf}
!macroend

Name "${APPNAME}"
Var StartMenuFolder
Var HfConnectivityChecked
Var HfConnectivityOk

InstallDir "$PROGRAMFILES64\${APPNAME}"
SetCompressor /SOLID /FINAL lzma

!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_BITMAP "${HEADER_BITMAP}"
!define MUI_ICON "${INSTALLER_ICON}"
!define MUI_UNICON "${INSTALLER_ICON}"

!define MUI_COMPONENTSPAGE_SMALLDESC
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_STARTMENU Application $StartMenuFolder
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

!macro EnsureHuggingFaceConnectivity
    ${If} $HfConnectivityChecked == ""
        StrCpy $HfConnectivityChecked "1"
        DetailPrint "Checking internet connection to huggingface.co..."
        nsExec::ExecToLog '"$SYSDIR\curl.exe" -fsI --connect-timeout 8 --max-time 15 "https://huggingface.co"'
        Pop $0
        ${If} $0 == 0
            StrCpy $HfConnectivityOk "1"
        ${Else}
            StrCpy $HfConnectivityOk "0"
            DetailPrint "Warning: Unable to reach huggingface.co (curl exit $0). Skipping STT model downloads."
            IfSilent +2
            MessageBox MB_OK|MB_ICONEXCLAMATION "No internet connection to huggingface.co was detected.$\n$\nQGroundControl has been installed, but selected Whisper STT models could not be downloaded.$\n$\nYou can re-run the installer later when online or copy GGML .bin models manually into:$\n$INSTDIR\bin\models\stt"
        ${EndIf}
    ${EndIf}
!macroend

!macro DownloadSttModel DISPLAY_NAME FILE_NAME DOWNLOAD_URL
    !insertmacro EnsureHuggingFaceConnectivity
    ${If} $HfConnectivityOk == "1"
        CreateDirectory "$INSTDIR\bin\models\stt"
        DetailPrint "Downloading ${DISPLAY_NAME} (${FILE_NAME}) from HuggingFace..."
        Delete "$INSTDIR\bin\models\stt\${FILE_NAME}.part"
        nsExec::ExecToLog '"$SYSDIR\curl.exe" -fL --retry 3 --retry-delay 2 --connect-timeout 15 -o "$INSTDIR\bin\models\stt\${FILE_NAME}.part" "${DOWNLOAD_URL}"'
        Pop $0
        ${If} $0 == 0
            Delete "$INSTDIR\bin\models\stt\${FILE_NAME}"
            Rename "$INSTDIR\bin\models\stt\${FILE_NAME}.part" "$INSTDIR\bin\models\stt\${FILE_NAME}"
            DetailPrint "Installed ${FILE_NAME}."
        ${Else}
            Delete "$INSTDIR\bin\models\stt\${FILE_NAME}.part"
            DetailPrint "Warning: Failed to download ${FILE_NAME} (curl exit $0)."
            IfSilent +2
            MessageBox MB_OK|MB_ICONEXCLAMATION "Failed to download ${DISPLAY_NAME} (${FILE_NAME}) from HuggingFace.$\n$\nInstallation will continue. You can retry later or copy the model manually into:$\n$INSTDIR\bin\models\stt"
        ${EndIf}
    ${EndIf}
!macroend

Section "QGroundControl (Core)" SecMain
    SectionIn RO
    DetailPrint "Checking for 64 bit uninstaller"
    SetRegView 64
    ReadRegStr $R0 HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "UninstallString"
    StrCmp $R0 "" doInstall checkUninstaller

checkUninstaller:
    ; Remove quotes from uninstaller path to check if file exists
    StrCpy $R1 $R0 "" 1  ; Skip first quote
    StrLen $R2 $R1
    IntOp $R2 $R2 - 1    ; Remove last quote
    StrCpy $R1 $R1 $R2

    DetailPrint "Checking if uninstaller exists: $R1"
    IfFileExists "$R1" doUninstall cleanupOrphanedRegistry

cleanupOrphanedRegistry:
    DetailPrint "Previous uninstaller not found, cleaning up orphaned registry keys..."
    SetRegView 64
    DeleteRegKey HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}"
    DeleteRegKey HKLM "SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps\${EXENAME}.exe"
    Goto doInstall

doUninstall:
    DetailPrint "Uninstalling previous version..."
    ClearErrors
    ExecWait "$R0 /S -LEAVE_DATA=1 _?=$INSTDIR"
    ${If} ${Errors}
        MessageBox MB_OK|MB_ICONEXCLAMATION "Failed to start previous uninstaller."
        Abort
    ${EndIf}
    IntCmp $0 0 doInstall
    MessageBox MB_OK|MB_ICONEXCLAMATION "Could not remove a previously installed ${APPNAME} version.$\n$\nPlease remove it before continuing."
    Abort

doInstall:
    SetRegView 64
    SetOutPath $INSTDIR
    ; Install payload
    File /r /x ${EXENAME}.pdb /x ${EXENAME}.lib /x ${EXENAME}.exp ${DESTDIR}\*.*

    ; Create uninstaller and ARP data
    WriteUninstaller "$INSTDIR\${EXENAME}-Uninstall.exe"
    WriteRegStr   HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "DisplayName"    "${APPNAME}"
    WriteRegStr   HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "UninstallString" "$\"$INSTDIR\${EXENAME}-Uninstall.exe$\""
    WriteRegStr   HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "DisplayIcon"     "$INSTDIR\bin\${EXENAME}.exe"
    WriteRegStr   HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "InstallLocation" "$INSTDIR"
    WriteRegDWORD HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "NoModify" 1
    WriteRegDWORD HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "NoRepair" 1
    !ifdef ORGNAME
        WriteRegStr HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "Publisher" "${ORGNAME}"
    !endif
    !ifdef APPVERSION
        WriteRegStr HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}" "DisplayVersion" "${APPVERSION}"
    !endif

    ; WER dumps for crash triage
    WriteRegDWORD    HKLM "SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps\${EXENAME}.exe" "DumpCount" 5
    WriteRegDWORD    HKLM "SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps\${EXENAME}.exe" "DumpType" 1
    WriteRegExpandStr HKLM "SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps\${EXENAME}.exe" "DumpFolder" "%LOCALAPPDATA%\QGCCrashDumps"

done:
    SetRegView lastused
SectionEnd

Section "Uninstall"
    SetRegView 64
    ${GetParameters} $R0
    ${GetOptions} $R0 "-LEAVE_DATA=" $R1
    !insertmacro MUI_STARTMENU_GETFOLDER Application $StartMenuFolder

    ; Remove files and shortcuts
    SetShellVarContext all
    RMDir /r /REBOOTOK "$INSTDIR"
    RMDir /r /REBOOTOK "$SMPROGRAMS\$StartMenuFolder\"
    SetShellVarContext current

    ${If} $R1 != 1
        RMDir /r /REBOOTOK "$APPDATA\${ORGNAME}\"
    ${EndIf}

    ; Remove ARP + WER
    DeleteRegKey HKLM "SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\${APPNAME}"
    DeleteRegKey HKLM "SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps\${EXENAME}.exe"
SectionEnd

Section "Create Start Menu Shortcuts" SecShortcuts
    SetRegView 64
    SetShellVarContext all
    CreateDirectory "$SMPROGRAMS\$StartMenuFolder"

    !insertmacro MUI_STARTMENU_WRITE_BEGIN Application
        CreateShortCut "$SMPROGRAMS\$StartMenuFolder\${APPNAME}.lnk" "$INSTDIR\bin\${EXENAME}.exe" "" "$INSTDIR\bin\${EXENAME}.exe" 0
        CreateShortCut "$SMPROGRAMS\$StartMenuFolder\${APPNAME} (GPU Safe Mode).lnk" "$INSTDIR\bin\${EXENAME}.exe" "-swrast" "$INSTDIR\bin\${EXENAME}.exe" 0
        !insertmacro DemoteShortCut "$SMPROGRAMS\$StartMenuFolder\${APPNAME} (GPU Safe Mode).lnk"
    !insertmacro MUI_STARTMENU_WRITE_END
SectionEnd

SectionGroup "Whisper STT Models (HuggingFace Download)" SecGroupSttModels
    Section /o "Small - Quantized Q5_1 (~190 MB, Multilingual EN/TR, Recommended)" SecModelSmallQ5
        !insertmacro DownloadSttModel "Whisper Small Q5_1" "ggml-small-q5_1.bin" "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-small-q5_1.bin"
    SectionEnd

    Section /o "Small - Full FP16 (~488 MB, Multilingual EN/TR)" SecModelSmallFull
        !insertmacro DownloadSttModel "Whisper Small FP16" "ggml-small.bin" "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-small.bin"
    SectionEnd

    Section /o "Medium - Quantized Q5_0 (~539 MB, Multilingual EN/TR)" SecModelMediumQ5
        !insertmacro DownloadSttModel "Whisper Medium Q5_0" "ggml-medium-q5_0.bin" "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-medium-q5_0.bin"
    SectionEnd

    Section /o "Medium - Full FP16 (~1.53 GB, Multilingual EN/TR)" SecModelMediumFull
        !insertmacro DownloadSttModel "Whisper Medium FP16" "ggml-medium.bin" "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-medium.bin"
    SectionEnd

    Section /o "Large v3 Turbo - Quantized Q5_0 (~574 MB, Multilingual EN/TR)" SecModelLargeTurboQ5
        !insertmacro DownloadSttModel "Whisper Large v3 Turbo Q5_0" "ggml-large-v3-turbo-q5_0.bin" "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-large-v3-turbo-q5_0.bin"
    SectionEnd

    Section /o "Large v3 Turbo - Full FP16 (~1.62 GB, Multilingual EN/TR)" SecModelLargeTurboFull
        !insertmacro DownloadSttModel "Whisper Large v3 Turbo FP16" "ggml-large-v3-turbo.bin" "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-large-v3-turbo.bin"
    SectionEnd

    Section /o "Large v3 - Quantized Q5_0 (~1.08 GB, Multilingual EN/TR)" SecModelLargeV3Q5
        !insertmacro DownloadSttModel "Whisper Large v3 Q5_0" "ggml-large-v3-q5_0.bin" "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-large-v3-q5_0.bin"
    SectionEnd

    Section /o "Large v3 - Full FP16 (~3.10 GB, Multilingual EN/TR)" SecModelLargeV3Full
        !insertmacro DownloadSttModel "Whisper Large v3 FP16" "ggml-large-v3.bin" "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-large-v3.bin"
    SectionEnd

    Section /o "Large v3 Turkish - Quantized Q5_0 (~1.08 GB, TR Fine-Tuned)" SecModelLargeTrQ5
        !insertmacro DownloadSttModel "Whisper Large v3 Turkish Q5_0" "ggml-whisper-large-v3-turkish-general-q5_0.bin" "https://huggingface.co/JoaoZaokk/whisper-large-v3-turkish-general-ggml/resolve/main/ggml-whisper-large-v3-turkish-general-q5_0.bin"
    SectionEnd

    Section /o "Large v3 Turkish - Quantized Q8_0 (~1.66 GB, TR Fine-Tuned)" SecModelLargeTrQ8
        !insertmacro DownloadSttModel "Whisper Large v3 Turkish Q8_0" "ggml-whisper-large-v3-turkish-general-q8_0.bin" "https://huggingface.co/JoaoZaokk/whisper-large-v3-turkish-general-ggml/resolve/main/ggml-whisper-large-v3-turkish-general-q8_0.bin"
    SectionEnd
SectionGroupEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
    !insertmacro MUI_DESCRIPTION_TEXT ${SecMain} "Core QGroundControl application and runtime dependencies (required)."
    !insertmacro MUI_DESCRIPTION_TEXT ${SecShortcuts} "Create Start Menu shortcuts for QGroundControl."
    !insertmacro MUI_DESCRIPTION_TEXT ${SecGroupSttModels} "Optional offline Whisper speech-to-text models downloaded from HuggingFace during installation. Requires an active internet connection."
    !insertmacro MUI_DESCRIPTION_TEXT ${SecModelSmallQ5} "Fast, lightweight quantized Whisper Small model (~190 MB). Recommended for CPU-only systems (EN/TR)."
    !insertmacro MUI_DESCRIPTION_TEXT ${SecModelSmallFull} "Full-precision FP16 Whisper Small model (~488 MB, multilingual EN/TR)."
    !insertmacro MUI_DESCRIPTION_TEXT ${SecModelMediumQ5} "Quantized Q5_0 Whisper Medium model (~539 MB, balanced accuracy and speed, EN/TR)."
    !insertmacro MUI_DESCRIPTION_TEXT ${SecModelMediumFull} "Full-precision FP16 Whisper Medium model (~1.53 GB, multilingual EN/TR)."
    !insertmacro MUI_DESCRIPTION_TEXT ${SecModelLargeTurboQ5} "Quantized Q5_0 Whisper Large v3 Turbo (~574 MB, fast high-accuracy multilingual EN/TR)."
    !insertmacro MUI_DESCRIPTION_TEXT ${SecModelLargeTurboFull} "Full-precision FP16 Whisper Large v3 Turbo (~1.62 GB, multilingual EN/TR)."
    !insertmacro MUI_DESCRIPTION_TEXT ${SecModelLargeV3Q5} "Quantized Q5_0 Whisper Large v3 (~1.08 GB, highest multilingual EN/TR accuracy)."
    !insertmacro MUI_DESCRIPTION_TEXT ${SecModelLargeV3Full} "Full-precision FP16 Whisper Large v3 (~3.10 GB, requires ample RAM/VRAM, EN/TR)."
    !insertmacro MUI_DESCRIPTION_TEXT ${SecModelLargeTrQ5} "Turkish fine-tuned Whisper Large v3 Q5_0 (~1.08 GB, optimized for Turkish speech)."
    !insertmacro MUI_DESCRIPTION_TEXT ${SecModelLargeTrQ8} "Turkish fine-tuned Whisper Large v3 Q8_0 (~1.66 GB, higher-precision Turkish speech)."
!insertmacro MUI_FUNCTION_DESCRIPTION_END
