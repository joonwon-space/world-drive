@echo off
REM Collects what the developer needs to look at a drive: the newest drive logs, the game log, the best-time file and the
REM build label. Writes feedback-<time>.zip next to this file. Nothing is sent anywhere - you send the zip yourself.
REM Run it after closing the game. Messages are ASCII on purpose (a Korean console code page can break batch parsing).
REM The game log is left out when it is from a real-map run (it can contain the map token, KI-40). Runs started with
REM Scripts\win-play-map.bat keep their logs in the checkout instead - send only that run's "share" folder.
setlocal
set "ERRORLEVEL="
set "HERE=%~dp0"
set "SAVED=%HERE%WorldDrive\Saved"
if not exist "%SAVED%\" goto :no_saved
set "STAMP="
for /f %%T in ('powershell -NoProfile -Command "Get-Date -Format yyyyMMdd-HHmmss"') do set "STAMP=%%T"
if "%STAMP%"=="" goto :no_stamp
set "ZIP=%HERE%feedback-%STAMP%.zip"
if exist "%ZIP%" goto :zip_exists
set "WD_SAVED=%SAVED%"
set "WD_ZIP=%ZIP%"
REM The best-time file lives in the user folder so that it survives a new package (WD-073). The one next to the game is
REM used only when there is none there. The path itself is not written into the zip.
set "WD_USER_RECORDS="
if defined LOCALAPPDATA set "WD_USER_RECORDS=%LOCALAPPDATA%\WorldDrive\Records\drill-best-v2.tsv"
set "WD_LABEL=%HERE%WorldDrive\Content\WorldData\BuildInfo\build.txt"
powershell -NoProfile -Command "$ErrorActionPreference='Stop'; try { $items=@(); $d=Join-Path $env:WD_SAVED 'DriveLogs'; if (Test-Path $d) { $items += @(Get-ChildItem $d -Directory | Sort-Object LastWriteTime -Descending | Select-Object -First 5 | ForEach-Object { $_.FullName }) }; $log=Join-Path $env:WD_SAVED 'Logs\WorldDrive.log'; if (Test-Path $log) { if (Select-String -Path $log -Pattern 'CesiumIonGoogleTiles','access_token' -SimpleMatch -Quiet) { Write-Output 'NOTE: the game log was left out - it is from a real-map run and can contain the map token (KI-40).' } else { $items += $log } }; $rec=Join-Path $env:WD_SAVED 'Records\drill-best-v2.tsv'; if ($env:WD_USER_RECORDS -and (Test-Path $env:WD_USER_RECORDS)) { $rec=$env:WD_USER_RECORDS }; foreach ($p in @($rec, (Join-Path $env:WD_SAVED 'Records\route-best.tsv'), $env:WD_LABEL)) { if (Test-Path $p) { $items += $p } }; if ($items.Count -eq 0) { Write-Output 'NOTHING'; exit 2 }; Compress-Archive -Path $items -DestinationPath $env:WD_ZIP; Write-Output ('items: ' + $items.Count); exit 0 } catch { Write-Output $_.Exception.Message; exit 1 }"
set "RC=%ERRORLEVEL%"
if "%RC%"=="2" goto :nothing
if not "%RC%"=="0" goto :failed
if not exist "%ZIP%" goto :failed
echo.
echo Created: "%ZIP%"
echo Please send this file together with your three lines (best / most annoying / what happened when you pressed M).
exit /b 0

:nothing
echo Nothing to collect yet: play once first (the drive log is written while you drive).
exit /b 1

:no_saved
echo FAILED: "%SAVED%" does not exist. Run this file from the folder that holds WorldDrive.exe, after playing once.
exit /b 1

:no_stamp
echo FAILED: could not read the current time.
exit /b 1

:zip_exists
echo FAILED: "%ZIP%" already exists. Run again in a second.
exit /b 1

:failed
echo FAILED: could not create "%ZIP%" (see the message above).
exit /b 1
