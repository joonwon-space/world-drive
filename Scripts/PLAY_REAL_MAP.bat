@echo off
REM NOT VERIFIED ON WINDOWS (WD-070): double-clicking has to be checked by a person at the monitor of that PC.
REM For a person: double-click this file to drive on the REAL MAP. It asks Y/N first (one session of the free map quota),
REM starts the newest packaged game, and keeps the window open at the end with one last line:
REM   "==> what happened. NEXT: what to do" (after a normal drive: the "share" folder to send)
REM It only calls win-play-map.bat map, which does all the work and explains everything. Same exit codes.
REM For the test track, double-click WorldDrive.exe in the package folder. Scripts should call win-play-map.bat --no-pause.
setlocal EnableExtensions DisableDelayedExpansion
set "ERRORLEVEL="
if not defined WD_PLAY_MAP_PAUSE if not defined SSH_CONNECTION set "WD_PLAY_MAP_PAUSE=1"
call "%~dp0win-play-map.bat" map %*
exit /b %ERRORLEVEL%
