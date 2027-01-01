Unicode true
RequestExecutionLevel user
SetCompressor /SOLID lzma
CRCCheck force
!include "LogicLib.nsh"
!include "WordFunc.nsh"
!include "x64.nsh"

!define APP "Syncthia"
!define PUBLISHER "Ruminant Audio Works"
!define HOME "$LOCALAPPDATA\Audacity\Audacity4"
!define TARGET "${HOME}\extensions\Syncthia"
!define STAGED "${HOME}\Syncthia.pending"
!define OLD "${HOME}\Syncthia.previous"
!define REGKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\RuminantAudioWorks.Syncthia"
!define DLL "SyncthiaNative\syncthia.dll"

!if "${ARCH}" == "arm64"
    !define HOST "ARM64"
!else if "${ARCH}" == "x64"
    !define HOST "x64"
!else
    !error "Set ARCH to the staged DLL architecture (x64 or arm64)."
!endif

Name "${APP} ${VERSION} for ${HOST} Audacity"
OutFile "Syncthia-${VERSION}-Windows-${ARCH}.exe"
VIProductVersion "${VERSION}.0"
VIAddVersionKey "CompanyName" "${PUBLISHER}"
VIAddVersionKey "ProductName" "${APP}"
VIAddVersionKey "FileDescription" "${APP} installer for ${HOST} Audacity 4"
VIAddVersionKey "LegalCopyright" "Copyright ${PUBLISHER}"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
ShowInstDetails show
ShowUninstDetails show
Page instfiles
UninstPage instfiles

!macro fail message
    MessageBox MB_ICONSTOP|MB_OK "${message}" /SD IDOK
    SetErrorLevel 1
    Abort
!macroend

!macro init
    SetShellVarContext current
    SetRegView 64
    ${If} $LOCALAPPDATA == ""
        !insertmacro fail "Could not locate the current Windows user profile."
    ${EndIf}
    StrCpy $INSTDIR "${TARGET}"
!macroend

Function .onInit
    ; Check the extension's requirements on install. Keep removal available.
!if "${ARCH}" == "arm64"
    ${IfNot} ${IsNativeARM64}
        !insertmacro fail "Syncthia for ARM64 Audacity requires Windows on Arm."
    ${EndIf}
!else
    ${IfNot} ${IsNativeAMD64}
        StrCpy $0 0
        StrCpy $1 -1
        ${If} ${IsNativeARM64}
            ; Windows 11 build 22000+. Require S_OK and the UserEnabled bit
            ; for IMAGE_FILE_MACHINE_AMD64. A missing API fails closed.
            System::Call 'kernel32::GetMachineTypeAttributes(i 0x8664, *i.r0) i.r1'
            IntOp $0 $0 & 1
        ${EndIf}
        ${If} $1 != 0
        ${OrIf} $0 != 1
            !insertmacro fail "Syncthia needs x64 Audacity on x64 Windows or Windows 11 on Arm with x64 emulation."
        ${EndIf}
    ${EndIf}
!endif
    !insertmacro init
    MessageBox MB_OKCANCEL|MB_ICONINFORMATION "This installer requires the ${HOST} version of Audacity 4. Close Audacity before continuing.$\r$\n$\r$\nInstall Syncthia ${VERSION} for this account in the standard Audacity 4 extensions directory?" /SD IDOK IDOK +2
    Abort
FunctionEnd

Function un.onInit
    !insertmacro init
    MessageBox MB_OKCANCEL|MB_ICONINFORMATION "Close Audacity before continuing.$\r$\n$\r$\nRemove Syncthia ${VERSION} for this account? Your settings will be kept." /SD IDOK IDOK +2
    Abort
FunctionEnd

!macro guardPath dir
    System::Call 'kernel32::GetFileAttributesW(w "${dir}") i.r0'
    ${If} $0 != -1
        IntOp $0 $0 & 0x400
        ${If} $0 != 0
            !insertmacro fail "Cannot update through a junction or symbolic link at ${dir}."
        ${EndIf}
    ${EndIf}
!macroend

; Never trust a caller-supplied /D or _?= directory. The marker also keeps
; this installer from taking ownership of a manual installation.
Var oldVersion
!macro begin
    System::Call 'kernel32::CreateMutexW(p 0, i 0, w "Local\RuminantAudioWorks.Syncthia.Setup") p.r0 ?e'
    Pop $1
    ${If} $0 == 0
    ${OrIf} $1 == 183
        !insertmacro fail "Another Syncthia setup may be running."
    ${EndIf}
    !insertmacro guardPath "$LOCALAPPDATA\Audacity"
    !insertmacro guardPath "${HOME}"
    !insertmacro guardPath "${HOME}\extensions"
    !insertmacro guardPath "${TARGET}"
    !insertmacro guardPath "${TARGET}\SyncthiaNative"
    !insertmacro guardPath "${TARGET}\${DLL}"
    !insertmacro guardPath "${TARGET}\installer.ini"
    !insertmacro guardPath "${STAGED}"
    !insertmacro guardPath "${OLD}"
    ReadRegStr $oldVersion HKCU "${REGKEY}" "DisplayVersion"
    IfFileExists "${TARGET}" existing absent
  existing:
    ReadINIStr $0 "${TARGET}\installer.ini" "Syncthia" "Version"
    ReadRegStr $1 HKCU "${REGKEY}" "InstallLocation"
    ${If} $0 == ""
    ${OrIf} $0 != $oldVersion
    ${OrIf} $1 != "${TARGET}"
        !insertmacro fail "The Syncthia directory is unmanaged or has changed. Back it up and move it aside before continuing."
    ${EndIf}
    ; Ask for exclusive delete access before changing any files.
    IfFileExists "${TARGET}\${DLL}" 0 done
    System::Call 'kernel32::CreateFileW(w "${TARGET}\${DLL}", i 0x10000, i 0, p 0, i 3, i 0, p 0) p.r0'
    ${If} $0 P= -1
        !insertmacro fail "Cannot replace the MIDI plug-in. Close Audacity and try again."
    ${EndIf}
    System::Call 'kernel32::CloseHandle(p r0)'
    Goto done
  absent:
    StrCpy $oldVersion ""
  done:
!macroend

; Never remove the surrounding extension tree or settings. Extra files
; keep the directories alive and are left for the user to review.
!macro removeFiles dir mode
    Delete "${dir}\${DLL}"
    Delete "${dir}\SyncthiaNative\Daemon.qml"
    Delete "${dir}\SyncthiaNative\qmldir"
    Delete "${dir}\Configure.qml"
    Delete "${dir}\Panel.qml"
    Delete "${dir}\Properties.qml"
    Delete "${dir}\Start.qml"
    Delete "${dir}\Stop.qml"
    Delete "${dir}\manifest.json"
    !if "${mode}" == "uninstall"
        ; Keep the marker and uninstaller for another attempt after a failed delete.
        IfErrors failed
    !endif
    Delete "${dir}\Uninstall.exe"
    Delete "${dir}\installer.ini"
    !if "${mode}" == "uninstall"
        IfErrors failed
    !endif
    RMDir "${dir}\SyncthiaNative"
    RMDir "${dir}"
!macroend

!macro register version
    WriteRegStr HKCU "${REGKEY}" "DisplayName" "Syncthia for Audacity 4"
    WriteRegStr HKCU "${REGKEY}" "Publisher" "${PUBLISHER}"
    WriteRegStr HKCU "${REGKEY}" "InstallLocation" "${TARGET}"
    WriteRegStr HKCU "${REGKEY}" "UninstallString" '$\"${TARGET}\Uninstall.exe$\"'
    WriteRegDWORD HKCU "${REGKEY}" "NoModify" 1
    WriteRegDWORD HKCU "${REGKEY}" "NoRepair" 1
    WriteRegStr HKCU "${REGKEY}" "DisplayVersion" "${version}"
!macroend

Section "Syncthia"
    !insertmacro begin
    ${If} $oldVersion != ""
        ${VersionCompare} $oldVersion "${VERSION}" $0
        ${If} $0 == 1
            !insertmacro fail "A newer version is installed. Uninstall it before downgrading."
        ${EndIf}
    ${EndIf}
    IfFileExists "${STAGED}" occupied
    IfFileExists "${OLD}" occupied
    ClearErrors
    CreateDirectory "${HOME}\extensions"
    IfErrors occupied
    ; CreateDirectoryW fails if the name already exists, even for an empty directory.
    System::Call 'kernel32::CreateDirectoryW(w "${STAGED}", p 0) i.r0'
    IntCmp $0 0 occupied
    SetOutPath "${STAGED}"
    IfErrors failed
    SetOverwrite off
    File /r "Syncthia\*"
    IfErrors failed
    WriteUninstaller "${STAGED}\Uninstall.exe"
    IfErrors failed
    WriteINIStr "${STAGED}\installer.ini" "Syncthia" "Version" "${VERSION}"
    IfErrors failed
    SetOutPath "$TEMP"
    IfErrors failed
    ${If} $oldVersion != ""
        Rename "${TARGET}" "${OLD}"
        IfErrors failed
    ${EndIf}
    Rename "${STAGED}" "${TARGET}"
    IfErrors restore
    !insertmacro register "${VERSION}"
    IfErrors registryError
    ${If} $oldVersion != ""
        !insertmacro removeFiles "${OLD}" "cleanup"
        IfFileExists "${OLD}" 0 +2
        MessageBox MB_OK "Syncthia was upgraded. Review remaining files in ${OLD} before the next upgrade." /SD IDOK
    ${EndIf}
    Goto finished

  registryError:
    Rename "${TARGET}" "${STAGED}"
    IfErrors recovery
    ${If} $oldVersion == ""
        DeleteRegKey HKCU "${REGKEY}"
    ${Else}
        !insertmacro register "$oldVersion"
    ${EndIf}
    ; Always try to restore the previous extension even if registration failed.
    IfErrors restoreRegistry
    Goto restore
  restoreRegistry:
    ${If} $oldVersion != ""
        Rename "${OLD}" "${TARGET}"
    ${EndIf}
    Goto recovery
  restore:
    ${If} $oldVersion != ""
        Rename "${OLD}" "${TARGET}"
        IfErrors recovery
    ${EndIf}
  failed:
    SetOutPath "$TEMP"
    !insertmacro removeFiles "${STAGED}" "cleanup"
    !insertmacro fail "Installation failed. Close Audacity and check disk space and folder permissions."
  recovery:
    !insertmacro fail "Setup could not roll back. Inspect ${OLD} and ${STAGED} before retrying."
  occupied:
    !insertmacro fail "Cannot stage Syncthia. Check permissions and inspect ${STAGED} and ${OLD} for previous files."
  finished:
SectionEnd

Section "Uninstall"
    !insertmacro begin
    ${If} $oldVersion != "${VERSION}"
        !insertmacro fail "Use the uninstaller for the currently installed version of Syncthia."
    ${EndIf}
    SetOutPath "$TEMP"
    ClearErrors
    !insertmacro removeFiles "${TARGET}" "uninstall"
    ; Non-empty directories can contain files owned by the user.
    ClearErrors
    DeleteRegKey HKCU "${REGKEY}"
    IfErrors failed
    Goto finished
  failed:
    !insertmacro fail "Removal was incomplete. Check permissions and close Audacity before retrying."
  finished:
SectionEnd

