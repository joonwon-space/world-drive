@echo off
REM Test track map (re)generation via Python script. NOT VERIFIED ON WINDOWS (the map is in the repository, so this is rarely needed).
REM WD-002: never deletes the existing map first. Python replaces the file only at the final save;
REM this script keeps a copy in Saved\Backup\Maps and restores it (content and read-only flag) on failure.
REM Messages are ASCII on purpose: UTF-8 Korean inside a batch file can break parsing on a CP949 console.
setlocal
if "%UE_ROOT%"=="" set "UE_ROOT=C:\Program Files\Epic Games\UE_5.8"
set "ROOT=%~dp0.."
set "MAP=%ROOT%\Content\Maps\TestTrack.umap"
set "EDITOR=%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
set "STAMP=%DATE:/=%-%TIME::=%-%RANDOM%"
set "STAMP=%STAMP: =0%"
set "STAMP=%STAMP:.=%"
set "STAMP=%STAMP:,=%"
set "LOG=%ROOT%\Saved\Logs\create-map-%STAMP%.log"
set "BACKUP=%ROOT%\Saved\Backup\Maps\TestTrack-%STAMP%.umap"
set "HAVE_BACKUP=0"
set "ENGINE_EXIT=not-run"

if not exist "%EDITOR%" goto :no_engine
if not exist "%ROOT%\Saved\Logs" mkdir "%ROOT%\Saved\Logs"
if not exist "%ROOT%\Saved\Backup\Maps" mkdir "%ROOT%\Saved\Backup\Maps"
if not exist "%MAP%" goto :run
if exist "%BACKUP%" goto :backup_exists
copy "%MAP%" "%BACKUP%" >nul
if errorlevel 1 goto :backup_failed
set "HAVE_BACKUP=1"
REM Git LFS lockable files are read-only until locked, and the editor cannot save over them. Open for writing only after the copy exists.
attrib -R "%MAP%"

:run
"%EDITOR%" "%ROOT%\WorldDrive.uproject" -ExecutePythonScript="%ROOT%\Scripts\Editor\create_test_track_map.py" -ExecCmds="Quit" -unattended -nullrhi -nosplash -nosound -NoP4 -stdout -WDIsolatedAutomation > "%LOG%" 2>&1
set "ENGINE_EXIT=%ERRORLEVEL%"
findstr /C:"WORLDDRIVE_MAP_FAILED" "%LOG%" >nul
if not errorlevel 1 goto :failed
findstr /C:"WORLDDRIVE_MAP_CREATED" "%LOG%" >nul
if errorlevel 1 goto :failed
if not "%ENGINE_EXIT%"=="0" goto :failed
if not exist "%MAP%" goto :failed
for %%F in ("%MAP%") do if %%~zF==0 goto :failed
if "%HAVE_BACKUP%"=="0" goto :done
fc /b "%BACKUP%" "%MAP%" >nul
if not errorlevel 1 goto :failed

:done
echo Map created: "%MAP%"
if "%HAVE_BACKUP%"=="1" echo Previous map copy: "%BACKUP%"
exit /b 0

:no_engine
echo Map creation FAILED: editor not found: "%EDITOR%". Nothing was changed.
exit /b 1

:backup_exists
echo Map creation FAILED: backup file already exists: "%BACKUP%". Nothing was changed.
exit /b 1

:backup_failed
echo Map creation FAILED: could not back up the existing map. Nothing was changed.
exit /b 1

:failed
echo Map creation FAILED (engine exit code %ENGINE_EXIT%). Log: "%LOG%"
if "%HAVE_BACKUP%"=="0" exit /b 1
copy /y "%BACKUP%" "%MAP%" >nul
if errorlevel 1 goto :restore_failed
attrib +R "%MAP%"
echo The existing map was restored.
exit /b 1

:restore_failed
echo Could NOT restore the existing map. Copy: "%BACKUP%"
exit /b 1
