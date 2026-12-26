@echo off
REM NOT VERIFIED ON WINDOWS (WD-076): double-clicking has to be checked by a person at the monitor of that PC.
REM For a person: double-click this file to drive on the SAMPLE STREET we built ourselves (Ocean Ave, Broadway to Santa Monica
REM Blvd, about 200 m in detail) with the minimap. Tab opens the full map. It asks nothing, reads no token and uses no map service.
REM It starts the newest packaged game in a window and keeps this window open at the end with one last line:
REM   "==> what happened. NEXT: what to do" (after a normal drive: the "share" folder to send)
REM It only calls win-play-map.bat street, which does all the work and explains everything. Same exit codes.
REM A package made before WD-076 is refused - run win-package.bat first. Scripts should call win-play-map.bat street --no-pause.
setlocal EnableExtensions DisableDelayedExpansion
set "ERRORLEVEL="
if not defined WD_PLAY_MAP_PAUSE if not defined SSH_CONNECTION set "WD_PLAY_MAP_PAUSE=1"
call "%~dp0win-play-map.bat" street %*
exit /b %ERRORLEVEL%
