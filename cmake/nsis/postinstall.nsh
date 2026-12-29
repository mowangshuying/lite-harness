#  CPack NSIS post-install hook (included via CPACK_NSIS_EXTRA_INSTALL_COMMANDS).
#  See preinstall.nsh for why this is a file rather than an inline CPack string.
#  Path separators MUST be backslashes: NSIS drops a `/` in CreateDirectory and would
#  create "<INSTDIR>config" (verified: first installed build littered Program Files).
#  Keep this file ASCII-only: NSIS reads BOM-less files in the system codepage.
;
; Data root and log dir live under the install dir (<exe>/../config single source) and
; Program Files is read-only for non-elevated processes. Without this grant the installed
; app cannot write settings/sessions/logs/updater staging. Pre-create both dirs, then
; apply an inheritable Users:(OI)(CI)M grant recursively (/T, continue on error /C).
CreateDirectory "$INSTDIR\config"
CreateDirectory "$INSTDIR\log"
nsExec::ExecToLog '"$SYSDIR\icacls.exe" "$INSTDIR" /grant "*S-1-5-32-545:(OI)(CI)M" /T /C'
;
; MUI_FINISHPAGE_RUN does not fire in silent mode; the self-update chain relies on
; these two lines to relaunch the new instance. Interactive installs skip them
; (IfSilent 0 +2: silent -> next line, otherwise skip the Exec).
IfSilent 0 +2
Exec "$INSTDIR\bin\lite-harness.exe"
