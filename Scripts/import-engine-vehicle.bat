@echo off
REM Copies the engine's Vehicle template resources (SportsCar) into Content\Vehicles. First run on a real Windows PC: 2026-12-22 (WD-020).
REM The assets are Epic content and are not in the repository; every PC gets them with this script.
REM WD-004 (CR-04): a failed or partial copy ends with a non-zero exit code.
REM   - robocopy returns 8 or more on failure (0-7 are success variants)
REM   - every asset the vehicle loads by name (WorldDriveVehiclePawn.cpp) and both physical materials must exist in the
REM     ENGINE folder, and the copy must have the same size - a leftover file from an older run does not count
REM Messages are ASCII on purpose (see win-test.bat).
setlocal
REM A variable named ERRORLEVEL in the caller's environment would hide the real exit codes.
set "ERRORLEVEL="
if "%UE_ROOT%"=="" set "UE_ROOT=C:\Program Files\Epic Games\UE_5.8"
set "SRC=%UE_ROOT%\Templates\TemplateResources\Standard\Vehicles\Content"
set "DST=%~dp0..\Content\Vehicles"
if not exist "%SRC%\SportsCar" goto :no_source
if not exist "%SRC%\PhysicsMaterials" goto :no_source

robocopy "%SRC%\SportsCar" "%DST%\SportsCar" /E /XF *.FBX *.fbx >nul
if errorlevel 8 goto :copy_failed
robocopy "%SRC%\PhysicsMaterials" "%DST%\PhysicsMaterials" /E >nul
if errorlevel 8 goto :copy_failed

set "BAD="
call :check "SportsCar\SKM_SportsCar.uasset"
call :check "SportsCar\ABP_SportsCar.uasset"
call :check "SportsCar\SM_SportsCar.uasset"
call :check "SportsCar\SM_SportsCar_Glass.uasset"
call :check "SportsCar\SM_SportsCar_Wheel.uasset"
call :check "PhysicsMaterials\NonSlippery.uasset"
call :check "PhysicsMaterials\Slippery.uasset"
if defined BAD goto :bad
echo Copy complete: "%DST%"

REM --- Track scenery trees (WD-036): HillTree_02 from the ArchVis template (about 29 MB). Epic content, not in the repository.
REM The assets refer to /Game/ArchVis/SampleScene/Tree/..., so they must be copied to the same relative path.
REM Optional, unlike the vehicle: without it the game runs with no trees and says so in the start-up log.
REM Missing in the engine folder = warning and success. Present but the copy fails = failure.
set "TREE_SRC=%UE_ROOT%\Templates\TemplateResources\Standard\ArchVis\Content\SampleScene\Tree"
set "TREE_DST=%~dp0..\Content\ArchVis\SampleScene\Tree"
if not exist "%TREE_SRC%\HillTree_02.uasset" goto :no_trees
robocopy "%TREE_SRC%" "%TREE_DST%" /E >nul
if errorlevel 8 goto :tree_copy_failed
set "SA=0"
set "SB=0"
for %%X in ("%TREE_SRC%\HillTree_02.uasset") do set "SA=%%~zX"
if exist "%TREE_DST%\HillTree_02.uasset" for %%X in ("%TREE_DST%\HillTree_02.uasset") do set "SB=%%~zX"
if "%SA%"=="0" goto :tree_copy_failed
if not "%SA%"=="%SB%" goto :tree_copy_failed
echo Tree assets copied: "%TREE_DST%"
exit /b 0

:no_trees
echo WARNING: tree asset not found in the engine folder: "%TREE_SRC%\HillTree_02.uasset" - the practice course will have no trees (everything else is normal).
exit /b 0

:tree_copy_failed
echo FAILED: tree asset copy problem (robocopy error or size mismatch): "%TREE_DST%"
exit /b 1

REM :check <relative path>  - the file must exist in the engine folder, be non-empty, and have the same size in the copy.
:check
set "A=%SRC%\%~1"
set "B=%DST%\%~1"
if not exist "%A%" set "BAD=%~1 (missing in the engine folder)"
if not exist "%A%" exit /b 0
if not exist "%B%" set "BAD=%~1 (missing after the copy)"
if not exist "%B%" exit /b 0
set "SA=0"
set "SB=0"
for %%X in ("%A%") do set "SA=%%~zX"
for %%X in ("%B%") do set "SB=%%~zX"
if "%SA%"=="0" set "BAD=%~1 (empty in the engine folder)"
if not "%SA%"=="%SB%" set "BAD=%~1 (size differs: engine %SA%, copy %SB%)"
exit /b 0

:no_source
echo FAILED: engine template resources not found: "%SRC%" (set UE_ROOT)
exit /b 1

:copy_failed
echo FAILED: robocopy reported an error (exit code 8 or more). Check that "%DST%" is writable.
exit /b 1

:bad
echo FAILED: required vehicle asset problem: %BAD%
exit /b 1
