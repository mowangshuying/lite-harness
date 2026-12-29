#  CPack NSIS pre-install hook (included via CPACK_NSIS_EXTRA_PREINSTALL_COMMANDS).
#  Reason this lives in a file: CPack writes CPackConfig.cmake raw and cpack re-parses
#  it, so backslashes inside EXTRA strings get eaten as CMake escapes (`\c`) and break
#  the whole value. An !include line only needs the (proven) quote double-escape.
#  Keep this file ASCII-only: NSIS reads BOM-less files in the system codepage.
;
; Self-update handover: wait for the old instance to exit and release the exe lock.
; runInstaller() launches this installer, then the app goes through close()/exit(932);
; process teardown and handle release lag the installer's first File instruction.
; A manual install has no process running, so the extra 2.5s is imperceptible.
Sleep 2500
