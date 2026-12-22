@echo off
REM Copies the engine's Vehicle template resources (SportsCar) into Content\Vehicles. NOT VERIFIED ON WINDOWS.
REM The assets are Epic content and are not in the repository; every PC gets them with this script.
REM WD-004 (CR-04): a failed or partial copy ends with a non-zero exit code. robocopy returns 8 or more on failure
REM (0-7 are success variants), and after the copy every asset the vehicle loads by name must exist
REM (see WorldDriveVehiclePawn.cpp: SKM_SportsCar, ABP_SportsCar, SM_SportsCar, SM_SportsCar_Glass, SM_SportsCar_Wheel).
REM Messages are ASCII on purpose (see win-test.bat).
setlocal
if "%UE_ROOT%"=="" set "UE_ROOT=C:\Program Files\Epic Games\UE_5.8"
set "SRC=%UE_ROOT%\Templates\TemplateResources\Standard\Vehicles\Content"
set "DST=%~dp0..\Content\Vehicles"
if not exist "%SRC%\SportsCar" goto :no_source
if not exist "%SRC%\PhysicsMaterials" goto :no_source

robocopy "%SRC%\SportsCar" "%DST%\SportsCar" /E /XF *.FBX *.fbx >nul
if errorlevel 8 goto :copy_failed
robocopy "%SRC%\PhysicsMaterials" "%DST%\PhysicsMaterials" /E >nul
if errorlevel 8 goto :copy_failed

set "MISSING="
if not exist "%DST%\SportsCar\SKM_SportsCar.uasset" set "MISSING=SKM_SportsCar.uasset"
if not exist "%DST%\SportsCar\ABP_SportsCar.uasset" set "MISSING=ABP_SportsCar.uasset"
if not exist "%DST%\SportsCar\SM_SportsCar.uasset" set "MISSING=SM_SportsCar.uasset"
if not exist "%DST%\SportsCar\SM_SportsCar_Glass.uasset" set "MISSING=SM_SportsCar_Glass.uasset"
if not exist "%DST%\SportsCar\SM_SportsCar_Wheel.uasset" set "MISSING=SM_SportsCar_Wheel.uasset"
if defined MISSING goto :missing
set "PM_COUNT=0"
for /r "%DST%\PhysicsMaterials" %%F in (*.uasset) do set /a PM_COUNT+=1
if "%PM_COUNT%"=="0" goto :no_physmat
echo Copy complete: %DST%
exit /b 0

:no_source
echo FAILED: engine template resources not found: %SRC% (set UE_ROOT)
exit /b 1

:copy_failed
echo FAILED: robocopy reported an error (exit code 8 or more). Check that %DST% is writable.
exit /b 1

:missing
echo FAILED: required vehicle asset is missing after the copy: %DST%\SportsCar\%MISSING%
exit /b 1

:no_physmat
echo FAILED: no physical material assets in %DST%\PhysicsMaterials
exit /b 1
